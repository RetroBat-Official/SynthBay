// General MIDI, the queue and the search of the data. ctest runs these tests with a small SoundFont
// that they write themselves. They create no MIDI port and open no audio output.
//
// With a real SoundFont, by hand:  midi_tests --soundfont <file> <WAV file to write>

#include "Expect.h"
#include "Recorder.h"
#include "audio/Player.h"
#include "core/Log.h"
#include "synth/DataSearch.h"
#include "synth/MessageQueue.h"
#include "synth/SoundFontSynth.h"

#include <Windows.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <new>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using midisynth::Settings;
using midisynth::synth::FindMt32;
using midisynth::synth::FindSoundFont;
using midisynth::synth::MessageQueue;
using midisynth::synth::SoundFontSynth;
using midisynth::synth::Synth;

namespace
{
    // Memory allocated by the thread that sets t_counting: by our code, through operator new,
    // and by FluidSynth, through the Windows functions that its DLL imports.
    thread_local bool t_counting = false;
    std::atomic<int> g_allocations = 0;

    void Count() noexcept
    {
        if (t_counting)
            ++g_allocations;
    }

    LPVOID WINAPI CountedHeapAlloc(HANDLE heap, DWORD flags, SIZE_T size)
    {
        Count();
        return HeapAlloc(heap, flags, size);
    }

    LPVOID WINAPI CountedHeapReAlloc(HANDLE heap, DWORD flags, LPVOID memory, SIZE_T size)
    {
        Count();
        return HeapReAlloc(heap, flags, memory, size);
    }

    // Replaces a function imported by name in a loaded DLL.
    bool ReplaceImport(HMODULE module, const char* name, void* replacement)
    {
        auto* const base = reinterpret_cast<BYTE*>(module);
        const auto* const dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        const auto* const nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
        const auto& directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        for (auto* dll = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + directory.VirtualAddress); dll->Name != 0; ++dll)
        {
            auto* names = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + dll->OriginalFirstThunk);
            auto* functions = reinterpret_cast<IMAGE_THUNK_DATA*>(base + dll->FirstThunk);
            for (; names->u1.AddressOfData != 0; ++names, ++functions)
            {
                if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal))
                    continue;
                const auto* const import = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData);
                if (std::strcmp(import->Name, name) != 0)
                    continue;
                DWORD protection = 0;
                if (!VirtualProtect(functions, sizeof(*functions), PAGE_READWRITE, &protection))
                    return false;
                functions->u1.Function = reinterpret_cast<ULONGLONG>(replacement);
                return VirtualProtect(functions, sizeof(*functions), protection, &protection) != 0;
            }
        }
        return false;
    }

    // The smallest useful SoundFont: one looped sine wave, as instrument 0 of bank 0.
    std::string MakeSoundFont()
    {
        const auto number = [](auto value) { return std::string(reinterpret_cast<const char*>(&value), sizeof(value)); };
        const auto u16 = [&](int value) { return number(static_cast<uint16_t>(value)); };
        const auto u32 = [&](size_t value) { return number(static_cast<uint32_t>(value)); };
        const auto name = [](std::string text) { text.resize(20); return text; };
        const auto chunk = [&](const char* id, const std::string& data) { return id + u32(data.size()) + data; };
        const auto list = [&](const char* type, const std::string& data) { return chunk("LIST", type + data); };

        std::string samples;
        for (int i = 0; i < 4800; ++i)
            samples += u16(static_cast<int>(std::lround(20000 * std::sin(i * 2 * 3.14159265358979 / 100))));
        samples += std::string(46 * 2, '\0');

        const std::string info = chunk("ifil", u16(2) + u16(1)) + chunk("isng", std::string("EMU8000\0", 8))
            + chunk("INAM", std::string("Test\0\0", 6));
        const std::string presets = chunk("phdr", name("Sine") + u16(0) + u16(0) + u16(0) + std::string(12, '\0')
                + name("EOP") + u16(0) + u16(0) + u16(1) + std::string(12, '\0'))
            + chunk("pbag", u16(0) + u16(0) + u16(1) + u16(0))
            + chunk("pmod", std::string(10, '\0'))
            + chunk("pgen", u16(41) + u16(0) + std::string(4, '\0'))
            + chunk("inst", name("Sine") + u16(0) + name("EOI") + u16(1))
            + chunk("ibag", u16(0) + u16(0) + u16(2) + u16(0))
            + chunk("imod", std::string(10, '\0'))
            + chunk("igen", u16(54) + u16(1) + u16(53) + u16(0) + std::string(4, '\0'))
            + chunk("shdr", name("Sine") + u32(0) + u32(4800) + u32(100) + u32(4700) + u32(48000) + '\x47' + '\0' + u16(0) + u16(1)
                + name("EOS") + std::string(26, '\0'));
        return chunk("RIFF", "sfbk" + list("INFO", info) + list("sdta", chunk("smpl", samples)) + list("pdta", presets));
    }

    void Write(const fs::path& path, const std::string& data)
    {
        std::ofstream(path, std::ios::binary) << data;
    }
}

void* operator new(size_t size)
{
    Count();
    if (void* const memory = std::malloc(size == 0 ? 1 : size))
        return memory;
    throw std::bad_alloc();
}
void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, size_t) noexcept { std::free(memory); }

void TestMessageQueue()
{
    MessageQueue queue;
    MessageQueue::Message message;
    EXPECT(!queue.Peek(message));
    const uint8_t sysex[] = { 0xF0, 1, 2, 0xF7 };
    EXPECT(queue.PushShort(0x903C64) && queue.PushSysex(sysex, 4) && queue.PushShort(7));
    EXPECT(queue.Peek(message) && message.sysex == nullptr && message.shortMessage == 0x903C64);
    queue.Pop();
    EXPECT(queue.Peek(message) && message.size == 4 && std::memcmp(message.sysex, sysex, 4) == 0);
    queue.Pop();
    EXPECT(queue.Peek(message) && message.sysex == nullptr && message.shortMessage == 7);
    queue.Pop();
    EXPECT(!queue.Peek(message));

    // Full, then usable again.
    for (size_t i = 0; i < MessageQueue::MaxMessages; ++i)
        EXPECT(queue.PushShort(static_cast<uint32_t>(i)));
    EXPECT(!queue.PushShort(1) && !queue.PushSysex(sysex, 4));
    queue.Pop();
    EXPECT(queue.PushShort(1) && !queue.PushShort(1));
    while (queue.Peek(message))
        queue.Pop();

    const std::vector<uint8_t> large(MessageQueue::SysexStorage + 1, 0x11);
    EXPECT(!queue.PushSysex(large.data(), large.size()) && !queue.PushSysex(large.data(), 0));
    EXPECT(queue.PushSysex(large.data(), 200000) && !queue.PushSysex(large.data(), 200000));
    queue.Pop();
    EXPECT(queue.PushSysex(large.data(), 50000));
    queue.Pop();

    // Two threads, with messages of every size: the order and the content must not change.
    constexpr uint32_t count = 200000;
    std::thread sender([&queue]
    {
        std::vector<uint8_t> data(1000);
        for (uint32_t i = 0; i < count; ++i)
        {
            const size_t size = 1 + i % 997;
            std::memset(data.data(), static_cast<int>(i % 251), size);
            while (!(i % 3 == 0 ? queue.PushSysex(data.data(), size) : queue.PushShort(i)))
                std::this_thread::yield();
        }
    });
    bool same = true;
    for (uint32_t i = 0; i < count; ++i)
    {
        while (!queue.Peek(message))
            std::this_thread::yield();
        if (i % 3 == 0)
            same &= message.sysex != nullptr && message.size == 1 + i % 997
                && message.sysex[0] == i % 251 && message.sysex[message.size - 1] == i % 251;
        else
            same &= message.sysex == nullptr && message.shortMessage == i;
        queue.Pop();
    }
    sender.join();
    EXPECT(same && !queue.Peek(message));
}

void TestVolume()
{
    const std::vector<float> sound{ 0.25f, -0.5f, 0.9f, -1.5f };
    std::vector<float> samples = sound;
    midisynth::audio::ApplyVolume(samples.data(), samples.size(), 1.0f);
    EXPECT(samples == sound); // the sound of today, not even limited
    midisynth::audio::ApplyVolume(samples.data(), samples.size(), 2.0f);
    EXPECT((samples == std::vector<float>{ 0.5f, -1.0f, 1.0f, -1.0f }));
    midisynth::audio::ApplyVolume(samples.data(), samples.size(), 0.0f);
    EXPECT(samples[0] == 0 && samples[1] == 0);
}

void TestSoundFont(const fs::path& parent)
{
    const fs::path folder = parent / L"soundfont é 音";
    fs::create_directories(folder);
    const std::string data = MakeSoundFont();
    Write(folder / L"good é.sf2", data);

    std::unique_ptr<SoundFontSynth> synth;
    const auto load = [&](const fs::path& file) { return SoundFontSynth::Load(file.native(), Recorder::Rate, synth).code; };
    EXPECT(load(folder / L"missing.sf2") == SYNTH_SOUNDFONT_INVALID);
    Write(folder / L"empty.sf2", "");
    EXPECT(load(folder / L"empty.sf2") == SYNTH_SOUNDFONT_INVALID);
    Write(folder / L"cut.sf2", data.substr(0, data.size() / 2));
    EXPECT(load(folder / L"cut.sf2") == SYNTH_SOUNDFONT_INVALID);
    Write(folder / L"text.sf2", std::string(5000, 'x'));
    EXPECT(load(folder / L"text.sf2") == SYNTH_SOUNDFONT_INVALID && !synth);

    EXPECT(load(folder / L"good é.sf2") == SYNTH_OK && synth);
    if (!synth)
        return;
    EXPECT(synth->Open(44100).code == SYNTH_INTERNAL);
    EXPECT(synth->Open(Recorder::Rate).Ok());

    Recorder recorder(*synth);
    EXPECT(recorder.Wait(0.2) < 0.001f);
    recorder.Send(0x90, 60, 100);
    EXPECT(recorder.Wait(0.3) > 0.01f);
    recorder.Send(0x80, 60);
    recorder.Wait(3.0);
    EXPECT(recorder.Wait(0.2) < 0.001f);
    recorder.Send(0x90, 60, 100);
    recorder.Wait(0.1);
    recorder.Send(0x90, 60, 0); // also ends the note
    recorder.Wait(3.0);
    EXPECT(recorder.Wait(0.2) < 0.001f);

    // Channel volume, then its return to normal by the GS and GM resets.
    const std::vector<uint8_t> gmReset{ 0xF0, 0x7E, 0x7F, 0x09, 0x01, 0xF7 };
    for (const bool gs : { true, false })
    {
        recorder.Send(0xB0, 7, 0);
        recorder.Send(0x90, 60, 100);
        EXPECT(recorder.Wait(0.3) < 0.001f);
        if (gs)
            recorder.SendRoland(0x42, { 0x40, 0x00, 0x7F, 0x00 });
        else
            recorder.SendSysex(gmReset);
        recorder.Send(0x90, 60, 100);
        EXPECT(recorder.Wait(0.3) > 0.01f);
        recorder.Send(0x80, 60);
        recorder.Wait(3.0);
    }

    // Messages that mean nothing here must do no harm.
    recorder.SendSysex({ 0xF0, 0xF7 });
    recorder.SendRoland(0x16, { 0x20, 0x00, 0x00, 'T', 'E', 'S', 'T' });
    for (int status = 0x80; status <= 0xFF; ++status)
        recorder.Send(status, 0x7F, 0x7F);
    EXPECT(!recorder.Lost());

    // The audio thread must not allocate memory, whatever arrives. One exception: at a GM or GS reset,
    // FluidSynth makes its default tuning again, with two small allocations.
    const HMODULE library = GetModuleHandleW(L"libfluidsynth-3.dll");
    EXPECT(library != nullptr && ReplaceImport(library, "HeapAlloc", reinterpret_cast<void*>(CountedHeapAlloc)));
    ReplaceImport(library, "HeapReAlloc", reinterpret_cast<void*>(CountedHeapReAlloc)); // absent if unused
    {
        t_counting = true;
        std::unique_ptr<SoundFontSynth> other;
        SoundFontSynth::Load((folder / L"good é.sf2").native(), Recorder::Rate, other);
        t_counting = false;
        EXPECT(g_allocations > 100); // the counters work
    }
    std::vector<float> samples(480 * 2);
    int allocations = 0;
    for (int i = 0; i < 1000; ++i)
    {
        const uint32_t channel = i % 16;
        synth->PlayShort(0xC0 | channel | (i % 128) << 8);
        synth->PlayShort(0xB0 | channel | (i % 128) << 8 | (i * 7 % 128) << 16);
        for (int note = 0; note < 4; ++note)
            synth->PlayShort(0x90 | channel | ((i * 5 + note * 9) % 128) << 8 | 100 << 16);
        synth->PlayShort(0xE0 | channel | (i % 128) << 16);
        if (i % 100 == 50)
            synth->PlaySysex(gmReset.data(), gmReset.size());
        if (i % 100 == 99)
        {
            const uint8_t gsReset[] = { 0xF0, 0x41, 0x10, 0x42, 0x12, 0x40, 0x00, 0x7F, 0x00, 0x41, 0xF7 };
            const uint8_t gsDrums[] = { 0xF0, 0x41, 0x10, 0x42, 0x12, 0x40, 0x11, 0x15, 0x01, 0x19, 0xF7 };
            synth->PlaySysex(gsReset, sizeof(gsReset));
            synth->PlaySysex(gsDrums, sizeof(gsDrums));
        }
        g_allocations = 0;
        t_counting = true;
        synth->Render(samples.data(), 480);
        t_counting = false;
        const bool reset = i % 100 == 50 || i % 100 == 99;
        if (g_allocations > (reset ? 2 : 0))
            allocations += g_allocations;
    }
    if (allocations != 0)
        std::printf("Unexpected allocations while rendering: %d\n", allocations);
    EXPECT(allocations == 0);
}

void TestDataSearch(const fs::path& parent)
{
    const fs::path first = parent / L"search é" / L"first";
    const fs::path second = parent / L"search é" / L"second";
    const fs::path empty = parent / L"search é" / L"empty";
    for (const fs::path& folder : { first, second, empty })
        fs::create_directories(folder);
    const std::string data = MakeSoundFont();
    const std::vector<std::wstring> places{ empty.native(), first.native(), second.native() };

    Settings settings;
    std::unique_ptr<Synth> synth;
    midisynth::Result result;
    const auto find = [&]
    {
        synth.reset();
        result = FindSoundFont(settings, places, Recorder::Rate, synth);
        return result.code;
    };
    // The last line of the log says which file is used.
    const auto finds = [&](const fs::path& expected)
    {
        midisynth::log::Open((parent / L"search.log").c_str(), SYNTH_LOG_INFO);
        const int code = find();
        midisynth::log::Open(nullptr, SYNTH_LOG_INFO);
        std::ifstream file(parent / L"search.log", std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        const std::u8string path = expected.u8string();
        return code == SYNTH_OK && synth
            && text.ends_with("SoundFont: " + std::string(path.begin(), path.end()) + "\r\n");
    };

    EXPECT(find() == SYNTH_SOUNDFONT_MISSING && !synth);
    EXPECT(result.message.find(first.native()) != std::wstring::npos && result.message.find(second.native()) != std::wstring::npos);
    EXPECT(FindSoundFont(settings, {}, Recorder::Rate, synth).code == SYNTH_SOUNDFONT_MISSING);

    // Folders in order, then names in alphabetical order.
    fs::create_directories(first / L"subfolder");
    Write(first / L"subfolder" / L"a.sf2", data);
    Write(first / L"a.sf3", data);
    Write(second / L"z.sf2", data);
    EXPECT(finds(second / L"z.sf2"));
    Write(first / L"c.SF2", data);
    EXPECT(finds(first / L"c.SF2"));
    Write(first / L"D.sf2", data);
    Write(first / L"B é.sf2", data);
    EXPECT(finds(first / L"B é.sf2"));

    // A file that cannot be used is skipped.
    Write(first / L"a.sf2", "not a SoundFont");
    EXPECT(finds(first / L"B é.sf2"));

    // The choice of the settings: a name, a missing name, a path, a damaged file.
    settings.soundFont = L"Z.sf2";
    EXPECT(finds(second / L"Z.sf2"));
    settings.soundFont = L"missing.sf2";
    EXPECT(finds(first / L"B é.sf2"));
    settings.soundFont = (first / L"subfolder" / L"a.sf2").native();
    EXPECT(finds(settings.soundFont));
    settings.soundFont = L"a.sf2";
    EXPECT(finds(first / L"B é.sf2"));
    settings.soundFont.clear();

    // A file given by the host.
    EXPECT(FindSoundFont(settings, { (second / L"z.sf2").native() }, Recorder::Rate, synth).Ok());
    for (const wchar_t* name : { L"B é.sf2", L"c.SF2", L"D.sf2" })
        fs::remove(first / name);
    fs::remove(second / L"z.sf2");
    EXPECT(find() == SYNTH_SOUNDFONT_INVALID);

    // MT-32: a file with the name and size of a ROM is not enough. Real ROMs are tested by hand.
    settings.romFolder = second.native();
    EXPECT(FindMt32(settings, places, synth).code == SYNTH_ROMS_MISSING);
    Write(second / L"MT32_CONTROL.ROM", std::string(65536, 'x'));
    result = FindMt32(settings, places, synth);
    EXPECT(result.code == SYNTH_ROMS_MISSING && !synth);
    EXPECT(result.message.find(empty.native()) != std::wstring::npos && result.message.find(first.native()) != std::wstring::npos);
}

int RunSoundFontTests(const wchar_t* file, const wchar_t* wavPath)
{
    std::unique_ptr<SoundFontSynth> synth;
    const midisynth::Result result = SoundFontSynth::Load(file, Recorder::Rate, synth);
    if (!result.Ok())
    {
        std::printf("FAILED: code %d: %ls\n", result.code, result.message.c_str());
        return 1;
    }
    Recorder recorder(*synth);
    recorder.SendRoland(0x42, { 0x40, 0x00, 0x7F, 0x00 });
    const float peak = recorder.PlayMusic();
    std::printf("Peak: %.3f, loudness: %.4f\n", peak, recorder.Loudness());
    recorder.WriteWav(wavPath);
    const bool passed = peak > 0.05f && !recorder.Lost();
    std::printf(passed ? "SoundFont test passed\n" : "SoundFont test FAILED\n");
    return passed ? 0 : 1;
}

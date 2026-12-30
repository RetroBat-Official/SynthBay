// Checks that need the ROMs of the user, so ctest does not run them.
//
//   midi_tests --roms <ROM folder> <WAV file to write>
//
// Nothing is written except the WAV file. Creates no MIDI port and plays no sound.

#include "synth/Mt32Synth.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <vector>

namespace fs = std::filesystem;
using midisynth::synth::Mt32Synth;
using midisynth::synth::RomFile;

namespace
{
    constexpr uint32_t Rate = 48000;

    class Recorder
    {
    public:
        explicit Recorder(Mt32Synth& synth) : m_synth(synth) {}

        void Send(int status, int data1, int data2 = 0)
        {
            m_lost |= !m_synth.PlayShort(static_cast<uint32_t>(status | data1 << 8 | data2 << 16));
        }

        // Roland message for the MT-32: address, data, checksum.
        void SendSysex(std::vector<uint8_t> addressAndData)
        {
            int sum = 0;
            for (const uint8_t value : addressAndData)
                sum += value;
            std::vector<uint8_t> message{ 0xF0, 0x41, 0x10, 0x16, 0x12 };
            message.insert(message.end(), addressAndData.begin(), addressAndData.end());
            message.push_back(static_cast<uint8_t>((128 - sum % 128) % 128));
            message.push_back(0xF7);
            m_lost |= !m_synth.PlaySysex(message.data(), message.size());
        }

        // Returns the loudest value.
        float Wait(double seconds)
        {
            const uint32_t frames = static_cast<uint32_t>(seconds * Rate);
            const size_t start = samples.size();
            samples.resize(start + frames * 2);
            for (uint32_t done = 0; done < frames; done += 480)
                m_synth.Render(samples.data() + start + done * 2, std::min(480u, frames - done));
            float peak = 0;
            for (size_t i = start; i < samples.size(); ++i)
                peak = std::max(peak, std::abs(samples[i]));
            return peak;
        }

        bool Lost() const { return m_lost; }

        std::vector<float> samples;

    private:
        Mt32Synth& m_synth;
        bool m_lost = false;
    };

    void WriteWav(const fs::path& path, const std::vector<float>& samples)
    {
        std::ofstream file(path, std::ios::binary);
        const auto write = [&](auto value) { file.write(reinterpret_cast<const char*>(&value), sizeof(value)); };
        const uint32_t bytes = static_cast<uint32_t>(samples.size() * sizeof(int16_t));
        file << "RIFF"; write(uint32_t{ 36 + bytes });
        file << "WAVEfmt "; write(uint32_t{ 16 }); write(uint16_t{ 1 }); write(uint16_t{ 2 });
        write(Rate); write(uint32_t{ Rate * 4 }); write(uint16_t{ 4 }); write(uint16_t{ 16 });
        file << "data"; write(bytes);
        for (const float sample : samples)
            write(static_cast<int16_t>(std::lround(std::clamp(sample, -1.0f, 1.0f) * 32767.0f)));
    }

    // Splits a ROM like the dumps of two separate chips.
    std::vector<RomFile> Split(const RomFile& rom, bool interleaved)
    {
        std::vector<RomFile> halves(2);
        for (size_t i = 0; i < rom.size(); ++i)
            halves[interleaved ? i % 2 : i * 2 / rom.size()].push_back(rom[i]);
        return halves;
    }
}

int RunRomTests(const wchar_t* folder, const wchar_t* wavPath)
{
    int failures = 0;
    const auto expect = [&](bool condition, const char* text)
    {
        std::printf("%s: %s\n", condition ? "ok" : "FAILED", text);
        failures += condition ? 0 : 1;
    };

    std::unique_ptr<Mt32Synth> synth;
    const midisynth::Result loaded = Mt32Synth::Load(folder, synth);
    if (!loaded.Ok())
    {
        std::printf("FAILED: ROMs, code %d\n", loaded.code);
        return 1;
    }
    std::printf("Chosen set: %s\n", synth->Machine().c_str());

    // Every whole ROM, then other combinations in memory.
    std::vector<RomFile> control;
    std::vector<RomFile> pcm;
    for (const auto& entry : fs::directory_iterator(folder))
    {
        const auto size = entry.is_regular_file() ? entry.file_size() : 0;
        if (size != 65536 && size != 524288)
            continue;
        std::ifstream file(entry.path(), std::ios::binary);
        RomFile data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        (size == 65536 ? control : pcm).push_back(std::move(data));
    }
    std::unique_ptr<Mt32Synth> other;
    expect(Mt32Synth::Load(control, other).code == SYNTH_ROMS_INVALID, "control ROMs alone are refused");
    expect(Mt32Synth::Load(pcm, other).code == SYNTH_ROMS_INVALID, "PCM ROMs alone are refused");
    std::vector<RomFile> halves;
    for (const RomFile& rom : control)
        for (RomFile& half : Split(rom, true))
            halves.push_back(std::move(half));
    for (const RomFile& rom : pcm)
        for (RomFile& half : Split(rom, false))
            halves.push_back(std::move(half));
    if (Mt32Synth::Load(halves, other).Ok())
        std::printf("Chosen set from halves: %s\n", other->Machine().c_str());
    else
        expect(false, "ROMs in two halves are accepted");

    expect(synth->Open(Rate).Ok(), "the synthesizer opens");
    Recorder recorder(*synth);
    expect(recorder.Wait(0.5) < 0.001f, "silent before the first note");

    // Text on the display: must not appear on the standard output.
    recorder.SendSysex({ 0x20, 0x00, 0x00, 'T', 'E', 'S', 'T', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ' });
    // By default, the MT-32 listens on channels 2 to 9, and 10 for the rhythm part.
    constexpr int piano = 1, strings = 2, bass = 3, drums = 9;
    recorder.Send(0xC0 | piano, 0);
    recorder.Send(0xC0 | strings, 48);
    recorder.Send(0xC0 | bass, 64);
    recorder.Wait(0.2);

    constexpr int chords[4][3] = { { 60, 64, 67 }, { 57, 60, 64 }, { 53, 57, 60 }, { 55, 59, 62 } };
    float peak = 0;
    for (const auto& chord : chords)
    {
        for (const int note : chord)
            recorder.Send(0x90 | strings, note, 70);
        recorder.Send(0x90 | bass, chord[0] - 24, 100);
        for (int step = 0; step < 8; ++step)
        {
            const int note = chord[step % 3] + 12;
            recorder.Send(0x90 | piano, note, 100);
            recorder.Send(0x90 | drums, step % 4 == 0 ? 36 : step % 4 == 2 ? 38 : 42, 100);
            peak = std::max(peak, recorder.Wait(0.25));
            recorder.Send(0x80 | piano, note);
        }
        for (const int note : chord)
            recorder.Send(0x80 | strings, note);
        recorder.Send(0x80 | bass, chord[0] - 24);
    }
    std::printf("Peak: %.3f\n", peak);
    expect(peak > 0.05f, "notes are heard");
    recorder.Wait(3.0);
    expect(recorder.Wait(0.5) < 0.005f, "silent again after the last note");
    WriteWav(wavPath, recorder.samples);

    // A SysEx message sets the master volume to 0.
    recorder.SendSysex({ 0x10, 0x00, 0x16, 0 });
    recorder.Wait(0.2);
    recorder.Send(0x90 | piano, 72, 100);
    expect(recorder.Wait(0.5) < 0.005f, "SysEx changes the master volume");
    expect(!recorder.Lost(), "no message was lost");

    std::printf(failures == 0 ? "All ROM tests passed\n" : "%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}

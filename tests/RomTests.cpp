// Checks that need the ROMs of the user, so ctest does not run them.
//
//   midi_tests --roms <ROM folder> <WAV file to write>
//
// Nothing is written except the WAV file. Creates no MIDI port and plays no sound.

#include "Recorder.h"
#include "synth/Mt32Synth.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <vector>

namespace fs = std::filesystem;
using midisynth::synth::Mt32Synth;
using midisynth::synth::RomFile;

namespace
{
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

    expect(synth->Open(Recorder::Rate).Ok(), "the synthesizer opens");
    Recorder recorder(*synth);
    expect(recorder.Wait(0.5) < 0.001f, "silent before the first note");
    recorder.samples.clear();

    // Text on the display: must not appear on the standard output.
    recorder.SendRoland(0x16, { 0x20, 0x00, 0x00, 'T', 'E', 'S', 'T', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ' });
    const float peak = recorder.PlayMusic();
    std::printf("Peak: %.3f, loudness: %.4f\n", peak, recorder.Loudness());
    expect(peak > 0.05f, "notes are heard");
    recorder.Wait(3.0);
    expect(recorder.Wait(0.5) < 0.005f, "silent again after the last note");
    recorder.WriteWav(wavPath);

    // A SysEx message sets the master volume to 0.
    recorder.SendRoland(0x16, { 0x10, 0x00, 0x16, 0 });
    recorder.Wait(0.2);
    recorder.Send(0x91, 72, 100);
    expect(recorder.Wait(0.5) < 0.005f, "SysEx changes the master volume");
    expect(!recorder.Lost(), "no message was lost");

    std::printf(failures == 0 ? "All ROM tests passed\n" : "%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}

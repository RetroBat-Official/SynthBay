#pragma once

#include "synth/Synth.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>

// Plays messages on a synthesizer and keeps the sound in memory. Uses no audio output.
class Recorder
{
public:
    static constexpr uint32_t Rate = 48000;

    explicit Recorder(midisynth::synth::Synth& synth) : m_synth(synth) {}

    void Send(int status, int data1, int data2 = 0)
    {
        m_lost |= !m_synth.PlayShort(static_cast<uint32_t>(status | data1 << 8 | data2 << 16));
    }

    void SendSysex(const std::vector<uint8_t>& message)
    {
        m_lost |= !m_synth.PlaySysex(message.data(), message.size());
    }

    // Roland message: model, address and data. Adds the checksum.
    void SendRoland(uint8_t model, const std::vector<uint8_t>& addressAndData)
    {
        int sum = 0;
        for (const uint8_t value : addressAndData)
            sum += value;
        std::vector<uint8_t> message{ 0xF0, 0x41, 0x10, model, 0x12 };
        message.insert(message.end(), addressAndData.begin(), addressAndData.end());
        message.push_back(static_cast<uint8_t>((128 - sum % 128) % 128));
        message.push_back(0xF7);
        SendSysex(message);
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

    // Strings, bass, piano and drums, on the parts that the MT-32 listens to by default. Returns the loudest value.
    float PlayMusic()
    {
        constexpr int piano = 1, strings = 2, bass = 3, drums = 9;
        Send(0xC0 | piano, 0);
        Send(0xC0 | strings, 48);
        Send(0xC0 | bass, 64);
        Wait(0.2);

        constexpr int chords[4][3] = { { 60, 64, 67 }, { 57, 60, 64 }, { 53, 57, 60 }, { 55, 59, 62 } };
        float peak = 0;
        for (const auto& chord : chords)
        {
            for (const int note : chord)
                Send(0x90 | strings, note, 70);
            Send(0x90 | bass, chord[0] - 24, 100);
            for (int step = 0; step < 8; ++step)
            {
                const int note = chord[step % 3] + 12;
                Send(0x90 | piano, note, 100);
                Send(0x90 | drums, step % 4 == 0 ? 36 : step % 4 == 2 ? 38 : 42, 100);
                peak = std::max(peak, Wait(0.25));
                Send(0x80 | piano, note);
            }
            for (const int note : chord)
                Send(0x80 | strings, note);
            Send(0x80 | bass, chord[0] - 24);
        }
        return peak;
    }

    // Average level of everything played so far, to compare two synthesizers.
    double Loudness() const
    {
        double sum = 0;
        for (const float sample : samples)
            sum += static_cast<double>(sample) * sample;
        return samples.empty() ? 0 : std::sqrt(sum / static_cast<double>(samples.size()));
    }

    void WriteWav(const std::filesystem::path& path) const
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

    bool Lost() const { return m_lost; }

    std::vector<float> samples;

private:
    midisynth::synth::Synth& m_synth;
    bool m_lost = false;
};

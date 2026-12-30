// WARNING: opens the default audio output. ctest does not run it.
//
//   midi_tests --sound <ROM folder or .sf2 file> <seconds> <volume from 0 to 1> [port]
//
// Volume 0 plays silence, but exercises everything else. With "port", also creates the
// port and plays on it like an old app; otherwise the messages go directly to the player.
// Writes sound-test.log in the current folder.

#include "audio/Player.h"
#include "core/Identity.h"
#include "core/Log.h"
#include "midi/LoopbackPorts.h"
#include "midi/PortSession.h"
#include "synth/DataSearch.h"

#include <Windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <memory>
#include <thread>
#include <utility>

namespace
{
    using Clock = std::chrono::steady_clock;

    // Lowers the volume of another synthesizer, and remembers its loudest value.
    class Quiet final : public midisynth::synth::Synth
    {
    public:
        Quiet(std::unique_ptr<Synth> synth, float volume, std::shared_ptr<std::atomic<float>> peak)
            : m_synth(std::move(synth)), m_volume(volume), m_peak(std::move(peak))
        {
        }

        midisynth::Result Open(uint32_t sampleRate) override { return m_synth->Open(sampleRate); }
        bool PlayShort(uint32_t message) noexcept override { return m_synth->PlayShort(message); }
        bool PlaySysex(const uint8_t* data, size_t size) noexcept override { return m_synth->PlaySysex(data, size); }
        void Render(float* samples, uint32_t frames) noexcept override
        {
            m_synth->Render(samples, frames);
            float peak = m_peak->load();
            for (uint32_t i = 0; i < frames * 2; ++i)
            {
                peak = std::max(peak, std::abs(samples[i]));
                samples[i] *= m_volume;
            }
            *m_peak = peak;
        }

    private:
        std::unique_ptr<Synth> m_synth;
        float m_volume;
        std::shared_ptr<std::atomic<float>> m_peak;
    };

    void PlayMusic(const std::function<void(uint32_t)>& send, std::chrono::seconds duration)
    {
        const auto message = [&](int status, int data1, int data2) { send(static_cast<uint32_t>(status | data1 << 8 | data2 << 16)); };
        // Strings, bass and piano on the parts that the MT-32 listens to by default.
        message(0xC2, 48, 0);
        message(0xC3, 64, 0);
        message(0xC1, 0, 0);
        std::this_thread::sleep_for(std::chrono::milliseconds(200));

        constexpr int chords[4][3] = { { 60, 64, 67 }, { 57, 60, 64 }, { 53, 57, 60 }, { 55, 59, 62 } };
        const auto start = Clock::now();
        auto next = start;
        for (int step = 0; Clock::now() - start < duration; ++step)
        {
            const auto& chord = chords[step / 16 % 4];
            const int position = step % 16;
            if (position == 0)
            {
                for (const int note : chord)
                    message(0x92, note, 70);
                message(0x93, chord[0] - 24, 100);
            }
            const int note = chord[step % 3] + 12;
            message(0x91, note, 100);
            message(0x99, step % 4 == 0 ? 36 : step % 4 == 2 ? 38 : 42, 90);
            next += std::chrono::milliseconds(125);
            std::this_thread::sleep_until(next);
            message(0x81, note, 0);
            if (position == 15)
            {
                for (const int held : chord)
                    message(0x82, held, 0);
                message(0x83, chord[0] - 24, 0);
            }
        }
        for (const int status : { 0xB1, 0xB2, 0xB3 })
            message(status, 123, 0);
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
}

int RunSoundTests(const wchar_t* data, int seconds, float volume, bool withPort)
{
    if (seconds <= 0 || !(volume >= 0 && volume <= 1))
    {
        std::printf("Wrong duration or volume\n");
        return 1;
    }

    midisynth::log::Open(L"sound-test.log", SYNTH_LOG_DEBUG); // in the current folder

    const auto peak = std::make_shared<std::atomic<float>>(0.0f);
    const auto player = std::make_shared<midisynth::audio::Player>();
    const auto open = [&](midisynth::TimedCall&) -> midisynth::Result
    {
        std::unique_ptr<midisynth::synth::Synth> synth;
        midisynth::Result found = std::filesystem::is_directory(data)
            ? midisynth::synth::FindMt32({}, { data }, synth)
            : midisynth::synth::FindSoundFont({}, { data }, midisynth::audio::SampleRate, synth);
        if (!found.Ok())
            return found;
        return player->Open(std::make_unique<Quiet>(std::move(synth), volume, peak));
    };

    midisynth::Result result;
    bool sent = true;
    if (withPort)
    {
        midisynth::midi::PortSession session(std::make_shared<midisynth::midi::LoopbackPorts>(),
            { midisynth::identity::Game, midisynth::identity::Synth, midisynth::identity::Mutex },
            std::chrono::seconds(5));
        result = session.Start(L"Test MT-32", open, player);
        std::wstring name;
        int number = -1;
        HMIDIOUT output = nullptr;
        if (result.Ok())
        {
            sent = session.GetPort(name, number).Ok()
                && midiOutOpen(&output, static_cast<UINT>(number), 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR;
            if (sent)
            {
                PlayMusic([&](uint32_t message) { sent &= midiOutShortMsg(output, message) == MMSYSERR_NOERROR; },
                    std::chrono::seconds(seconds));
                midiOutClose(output);
            }
            result = session.Stop();
        }
    }
    else
    {
        midisynth::TimedCalls calls;
        result = calls.Run(std::chrono::seconds(5), open);
        if (result.Ok())
            PlayMusic([&](uint32_t message) { player->OnShort(message); }, std::chrono::seconds(seconds));
        player->Close();
    }

    if (!result.Ok())
    {
        std::printf("FAILED: code %d: %ls\n", result.code, result.message.c_str());
        return 1;
    }
    const auto stats = player->Stats();
    const double played = static_cast<double>(stats.output.frames) / midisynth::audio::SampleRate;
    std::printf("Played %.1f s, peak before volume %.3f, underruns %u, lost messages %llu, reopened %u\n",
        played, peak->load(), stats.output.underruns, stats.lostMessages, stats.output.reopened);
    std::printf("Message to rendering: average %.1f, maximum %.1f ms. Rendering to device: average %.1f, maximum %.1f ms\n",
        stats.averageWait, stats.longestWait, stats.output.averageDelay, stats.output.longestDelay);
    // A device that wakes up can cause underruns.
    const bool passed = sent && *peak > 0.05f && stats.output.underruns <= 2 * stats.output.reopened && stats.lostMessages == 0
        && (played >= seconds * 0.98 || stats.output.reopened > 0);
    midisynth::log::Open(nullptr, SYNTH_LOG_DEBUG);
    std::printf(passed ? "Sound test passed\n" : "Sound test FAILED\n");
    return passed ? 0 : 1;
}

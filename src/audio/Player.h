#pragma once

#include "audio/AudioOutput.h"
#include "midi/MessageParser.h"
#include "synth/Synth.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace midisynth::audio
{
    struct PlayerStats
    {
        OutputStats output;
        uint64_t lostMessages = 0; // refused by the synthesizer
        double averageWait = 0;    // from reception to rendering, in ms
        double longestWait = 0;
    };

    // Volume 1 changes nothing. With another one, the result is limited to the range of the output.
    void ApplyVolume(float* samples, size_t count, float volume) noexcept;

    // Plays the messages it receives with a synthesizer.
    // Always owned by a shared_ptr.
    class Player final : public midi::MessageSink, public AudioSource, public std::enable_shared_from_this<Player>
    {
    public:
        // Starts the sound. With volume 1, the sound of the synthesizer is not changed.
        // After a failure, call Close.
        Result Open(std::unique_ptr<synth::Synth> synth, const OutputOptions& options = {}, float volume = 1.0f);

        void OnShort(uint32_t message) noexcept override;
        void OnSysex(const uint8_t* data, size_t size) noexcept override;
        void Close() override;

        void Render(float* samples, uint32_t frames) noexcept override;

        PlayerStats Stats() const;

    private:
        void Received(bool accepted) noexcept;

        std::unique_ptr<synth::Synth> m_synth; // set before the other threads start, and kept until the end
        float m_volume = 1.0f;                 // the same
        AudioOutput m_output;
        bool m_open = false;

        std::atomic<uint64_t> m_lost = 0;
        std::atomic<uint64_t> m_mt32Sysex = 0;
        std::atomic<uint64_t> m_gsSysex = 0;
        std::atomic<uint64_t> m_otherSysex = 0;
        std::atomic<int64_t> m_firstWaiting = 0; // time of the oldest message not rendered yet
        std::atomic<uint64_t> m_waitCount = 0;
        std::atomic<int64_t> m_waitSum = 0;
        std::atomic<int64_t> m_waitMax = 0;
    };
}

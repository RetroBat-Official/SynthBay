#pragma once

#include "core/Result.h"

#include <cstdint>
#include <memory>

namespace midisynth::audio
{
    // Samples per second asked from the source. Windows converts for the device.
    constexpr uint32_t SampleRate = 48000;

    class AudioSource
    {
    public:
        virtual ~AudioSource() = default;

        // Interleaved stereo. Called on the audio thread: never block, allocate or log here.
        virtual void Render(float* samples, uint32_t frames) noexcept = 0;
    };

    struct OutputStats
    {
        uint64_t frames = 0;     // sent to the device
        uint32_t underruns = 0;  // times the device had nothing left to play
        uint32_t reopened = 0;   // after a change or a loss of the device
        double averageDelay = 0; // from rendering to the device, in ms, as measured by Windows
        double longestDelay = 0;
    };

    // Plays a source on the default output of Windows, and follows its changes. Without any
    // output, the source still advances in real time, so that the music stays in time.
    class AudioOutput
    {
    public:
        // Opens the default output without playing.
        static Result Probe();

        AudioOutput();
        ~AudioOutput();

        // Returns when the output plays, or SYNTH_AUDIO_FAILED. May block.
        Result Start(std::shared_ptr<AudioSource> source);

        // After it returns, the source is no longer called, unless Windows blocks the audio
        // thread. That thread then keeps the source alive. Can be called again.
        void Stop();

        OutputStats Stats() const;

    private:
        struct Control;
        std::shared_ptr<Control> m_control;
    };
}

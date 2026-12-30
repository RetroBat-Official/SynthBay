#pragma once

#include "synth/MessageQueue.h"
#include "synth/Synth.h"

#include <memory>
#include <string>

struct _fluid_hashtable_t;
struct _fluid_synth_t;

namespace midisynth::synth
{
    // General MIDI and GS played by FluidSynth, with a SoundFont. Only a GM or GS reset allocates
    // memory, twice and very little: FluidSynth makes its default tuning again.
    class SoundFontSynth final : public Synth
    {
    public:
        // SYNTH_SOUNDFONT_INVALID if the file is not a usable .sf2.
        static Result Load(const std::wstring& file, uint32_t sampleRate, std::unique_ptr<SoundFontSynth>& synth);

        // Only accepts the rate given to Load.
        Result Open(uint32_t sampleRate) override;
        bool PlayShort(uint32_t message) noexcept override;
        bool PlaySysex(const uint8_t* data, size_t size) noexcept override;
        void Render(float* samples, uint32_t frames) noexcept override;

    private:
        struct Deleter
        {
            void operator()(_fluid_hashtable_t* settings) const noexcept;
            void operator()(_fluid_synth_t* synth) const noexcept;
        };

        SoundFontSynth() = default;
        void Play(const MessageQueue::Message& message) noexcept;

        // FluidSynth would need a lock to be used by two threads. The messages wait here instead,
        // and only the audio thread calls it.
        MessageQueue m_queue;
        std::unique_ptr<_fluid_hashtable_t, Deleter> m_settings; // used by m_synth until its end
        std::unique_ptr<_fluid_synth_t, Deleter> m_synth;
        uint32_t m_sampleRate = 0;
    };
}

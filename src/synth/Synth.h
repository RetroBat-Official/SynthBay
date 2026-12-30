#pragma once

#include "core/Result.h"

#include <cstddef>
#include <cstdint>

namespace midisynth::synth
{
    // Turns MIDI messages into sound. After Open, one thread may send messages while another
    // one renders: these functions take no lock and allocate nothing.
    class Synth
    {
    public:
        virtual ~Synth() = default;

        virtual Result Open(uint32_t sampleRate) = 0;

        // status | data1 << 8 | data2 << 16. False if the message was lost.
        virtual bool PlayShort(uint32_t message) noexcept = 0;

        // Whole message, from F0 to F7. False if it was lost.
        virtual bool PlaySysex(const uint8_t* data, size_t size) noexcept = 0;

        // Interleaved stereo.
        virtual void Render(float* samples, uint32_t frames) noexcept = 0;
    };
}

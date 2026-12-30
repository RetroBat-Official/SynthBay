#pragma once

#include "core/Result.h"

#include <string>

namespace midisynth::synth
{
    // Loads the FluidSynth DLL from the folder of this module. Call it before any fluid function.
    // A missing DLL must give an error code instead of stopping the host.
    Result LoadFluid();

    // Keeps the errors that FluidSynth reports on this thread. Outside of it, they are dropped:
    // by default FluidSynth prints them on the console of the host, even from the audio thread.
    class FluidErrors
    {
    public:
        FluidErrors();
        ~FluidErrors();
        FluidErrors(const FluidErrors&) = delete;
        FluidErrors& operator=(const FluidErrors&) = delete;

        const std::wstring& Text() const { return m_text; }

    private:
        std::wstring m_text;
    };
}

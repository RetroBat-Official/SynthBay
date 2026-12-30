#pragma once

#include "core/Result.h"

namespace midisynth::synth
{
    // Loads the Munt DLL from the folder of this module. Call it before any mt32emu function.
    // The host can be in another folder, where Windows would not find the DLL by itself, and
    // a missing DLL must give an error code instead of stopping the host.
    Result LoadMunt();
}

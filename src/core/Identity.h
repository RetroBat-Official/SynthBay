#pragma once

#include "Product.h"

// Identity of the port, the same for every mode and every port name. It comes from the name of
// the product: after a change of that name, a pair left by the older program is not recognized.
// Windows removes everything except letters, digits, '-' and '_' from the endpoint ids, and
// one check does not. Use letters and digits only, 32 characters or fewer, and
// no capital X, which one version of that filter also removes.
// cmake/ProductInfo.cmake checks the name of the product.
namespace midisynth::identity
{
    inline constexpr wchar_t Game[] = L"" PRODUCT_NAME L"Game";   // the emulator plays here
    inline constexpr wchar_t Synth[] = L"" PRODUCT_NAME L"Synth"; // the DLL listens here

    // Global: the MIDI service and its ports are shared by all Windows sessions.
    inline constexpr wchar_t Mutex[] = L"Global\\" PRODUCT_NAME;
    inline constexpr wchar_t StopEvent[] = L"Global\\" PRODUCT_NAME L"Stop";
}

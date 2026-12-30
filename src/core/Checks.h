#pragma once

#include "core/Result.h"

#include <cstdint>

// Checks that need neither Windows MIDI Services nor a port.
namespace midisynth
{
    // Windows 11 25H2, the first version that receives the MIDI API.
    inline constexpr uint32_t MinimumWindowsBuild = 26200;

    constexpr bool IsSupportedWindowsBuild(uint32_t build)
    {
        return build >= MinimumWindowsBuild;
    }

    // 0 if unknown.
    uint32_t GetWindowsBuild();

    Result CheckWindows(uint32_t build);

    // The name is shown by older apps, which cut it at 31 characters.
    Result CheckPortName(const wchar_t* name);
}

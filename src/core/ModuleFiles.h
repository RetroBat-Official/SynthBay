#pragma once

#include <Windows.h>

namespace midisynth
{
    // Loads a DLL from the folder of this module, where our files are installed together.
    // The host can be in another folder, and Windows would not look here by itself.
    // Null on failure, see GetLastError.
    HMODULE LoadFromModuleFolder(const wchar_t* fileName);
}

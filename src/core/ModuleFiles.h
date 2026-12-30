#pragma once

#include <Windows.h>

#include <filesystem>

namespace midisynth
{
    // Folder of this module, where our files are installed together. The host can be in
    // another folder. Empty on failure, see GetLastError.
    std::filesystem::path ModuleFolder();

    // Loads a DLL from the folder of this module, where Windows would not look by itself.
    // Null on failure, see GetLastError.
    HMODULE LoadFromModuleFolder(const wchar_t* fileName);
}

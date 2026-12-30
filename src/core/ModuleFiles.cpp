#include "core/ModuleFiles.h"

#include <filesystem>
#include <string>

namespace midisynth
{
    HMODULE LoadFromModuleFolder(const wchar_t* fileName)
    {
        HMODULE module = nullptr;
        if (!GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&LoadFromModuleFolder), &module))
        {
            return nullptr;
        }

        std::wstring path(MAX_PATH, L'\0');
        for (;;)
        {
            const DWORD length = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
            if (length == 0)
                return nullptr;
            if (length < path.size())
            {
                path.resize(length);
                break;
            }
            path.resize(path.size() * 2);
        }

        const std::filesystem::path file = std::filesystem::path(path).parent_path() / fileName;
        return LoadLibraryExW(file.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    }
}

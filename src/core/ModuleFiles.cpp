#include "core/ModuleFiles.h"

#include <string>

namespace midisynth
{
    std::filesystem::path ModuleFolder()
    {
        HMODULE module = nullptr;
        if (!GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&LoadFromModuleFolder), &module))
        {
            return {};
        }

        std::wstring path(MAX_PATH, L'\0');
        for (;;)
        {
            const DWORD length = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
            if (length == 0)
                return {};
            if (length < path.size())
            {
                path.resize(length);
                return std::filesystem::path(path).parent_path();
            }
            path.resize(path.size() * 2);
        }
    }

    HMODULE LoadFromModuleFolder(const wchar_t* fileName)
    {
        const std::filesystem::path folder = ModuleFolder();
        if (folder.empty())
            return nullptr;
        return LoadLibraryExW((folder / fileName).c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    }
}

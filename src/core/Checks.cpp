#include "core/Checks.h"

#include <Windows.h>

#include <format>
#include <string_view>

namespace midisynth
{
    uint32_t GetWindowsBuild()
    {
        // GetVersionEx depends on the manifest of the host program. RtlGetVersion does not.
        using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
        const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        const auto rtlGetVersion = ntdll == nullptr
            ? nullptr
            : reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"));

        OSVERSIONINFOW info{};
        info.dwOSVersionInfoSize = sizeof(info);
        if (rtlGetVersion == nullptr || rtlGetVersion(&info) != 0)
            return 0;
        return info.dwBuildNumber;
    }

    Result CheckWindows(uint32_t build)
    {
        if (IsSupportedWindowsBuild(build))
            return {};
        return Fail(SYNTH_UNSUPPORTED_WINDOWS, std::format(
            L"Windows build {} is not supported. Build {} (Windows 11 25H2) or later is needed.",
            build, MinimumWindowsBuild));
    }

    Result CheckPortName(const wchar_t* name)
    {
        const std::wstring_view text(name);
        if (text.empty() || text.size() > SYNTH_MAX_PORT_NAME)
            return Fail(SYNTH_BAD_ARGUMENT, std::format(
                L"The port name must have 1 to {} characters.", SYNTH_MAX_PORT_NAME));

        if (text.front() == L' ' || text.back() == L' ')
            return Fail(SYNTH_BAD_ARGUMENT, L"The port name cannot start or end with a space.");

        for (const wchar_t c : text)
        {
            if (c < 0x20 || c == 0x7F)
                return Fail(SYNTH_BAD_ARGUMENT, L"The port name cannot contain control characters.");
        }
        return {};
    }
}

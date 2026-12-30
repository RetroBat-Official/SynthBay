#include "synth/MuntLibrary.h"

#include "core/Log.h"
#include "core/ModuleFiles.h"

#include <mt32emu/mt32emu.h>

#include <format>
#include <string>

namespace
{
    using midisynth::Fail;
    using midisynth::Result;

    // 2.8.4 corrected a buffer overflow. Users can replace the DLL, so check it.
    constexpr mt32emu_bit32u MinimumVersion = 0x020804;

    Result Load()
    {
        if (midisynth::LoadFromModuleFolder(L"" MUNT_DLL_NAME) == nullptr)
            return Fail(SYNTH_INTERNAL, std::format(L"The synthesizer cannot be loaded, Windows error {}: {}",
                GetLastError(), L"" MUNT_DLL_NAME));

        const mt32emu_bit32u version = mt32emu_get_library_version_int();
        const std::wstring text = std::format(L"{}.{}.{}", version >> 16, (version >> 8) & 0xFF, version & 0xFF);
        if (version < MinimumVersion)
            return Fail(SYNTH_INTERNAL, std::format(L"The Munt library is too old: {}", text));

        midisynth::log::Write(SYNTH_LOG_INFO, L"synth", SYNTH_OK, std::format(L"Munt {}", text));
        return {};
    }
}

namespace midisynth::synth
{
    Result LoadMunt()
    {
        static const Result result = Load();
        return result;
    }
}

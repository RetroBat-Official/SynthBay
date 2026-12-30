#include "synth/FluidLibrary.h"

#include "core/Log.h"
#include "core/ModuleFiles.h"

#include <fluidsynth.h>

#include <format>
#include <string_view>
#include <tuple>

namespace
{
    using midisynth::Fail;
    using midisynth::Result;

    // 2.6.4 corrected several memory errors with damaged SoundFonts. Users can replace the DLL, so check it.
    constexpr std::tuple MinimumVersion{ 2, 6, 4 };

    thread_local std::wstring* t_errors = nullptr;

    // Can be called on the audio thread, where it does nothing.
    void OnMessage(int, const char* message, void*)
    {
        if (t_errors == nullptr)
            return;
        try
        {
            const std::string_view text(message);
            if (!t_errors->empty())
                *t_errors += L' ';
            t_errors->append(text.begin(), text.end());
        }
        catch (...)
        {
        }
    }

    void IgnoreMessage(int, const char*, void*) {}

    Result Load()
    {
        if (midisynth::LoadFromModuleFolder(L"" FLUID_DLL_NAME) == nullptr)
            return Fail(SYNTH_INTERNAL, std::format(L"The synthesizer cannot be loaded, Windows error {}: {}",
                GetLastError(), L"" FLUID_DLL_NAME));

        int major = 0;
        int minor = 0;
        int micro = 0;
        fluid_version(&major, &minor, &micro);
        const std::wstring text = std::format(L"{}.{}.{}", major, minor, micro);
        if (std::tuple(major, minor, micro) < MinimumVersion)
            return Fail(SYNTH_INTERNAL, std::format(L"The FluidSynth library is too old: {}", text));

        fluid_set_log_function(FLUID_PANIC, OnMessage, nullptr);
        fluid_set_log_function(FLUID_ERR, OnMessage, nullptr);
        for (const int level : { FLUID_WARN, FLUID_INFO, FLUID_DBG })
            fluid_set_log_function(level, IgnoreMessage, nullptr);

        midisynth::log::Write(SYNTH_LOG_INFO, L"synth", SYNTH_OK, std::format(L"FluidSynth {}", text));
        return {};
    }
}

namespace midisynth::synth
{
    Result LoadFluid()
    {
        static const Result result = Load();
        return result;
    }

    FluidErrors::FluidErrors()
    {
        t_errors = &m_text;
    }

    FluidErrors::~FluidErrors()
    {
        t_errors = nullptr;
    }
}

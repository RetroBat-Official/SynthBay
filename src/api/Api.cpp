#include "Api.h"

#include "Product.h"
#include "audio/Player.h"
#include "core/Checks.h"
#include "core/Identity.h"
#include "core/Log.h"
#include "core/ModuleFiles.h"
#include "core/Result.h"
#include "core/Settings.h"
#include "midi/LoopbackPorts.h"
#include "midi/PortSession.h"
#include "midi/WinmmPorts.h"
#include "synth/DataSearch.h"

#include <chrono>
#include <exception>
#include <filesystem>
#include <format>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
    using namespace midisynth;

    constexpr wchar_t Component[] = L"api";
    constexpr wchar_t DefaultPortName[] = L"" PRODUCT_NAME;
    static_assert(std::size(DefaultPortName) - 1 <= SYNTH_MAX_PORT_NAME);

    // Longest time a function waits for Windows. A game must start even if the MIDI service
    // never answers. Provisional value, to be reviewed in real use.
    constexpr std::chrono::milliseconds TimeLimit{ 5000 };

    // There is one port, whatever the mode, so only one mode can run at a time.
    struct State
    {
        std::mutex mutex; // protects every member
        midi::PortSession session{ std::make_shared<midi::LoopbackPorts>(),
            { identity::Game, identity::Synth, identity::Mutex }, TimeLimit };
        std::wstring lastError;
    };

    // Never destroyed: if the host ends without Synth_Stop, closing the MIDI connection while
    // Windows unloads the DLL could block the end of the process.
    State& g_state = *new State;

    std::mutex g_outputMutex; // protects the two below
    TimedCalls g_outputCalls;
    TimedCalls g_audioCalls;

    int CopyText(std::wstring_view text, wchar_t* buffer, int bufferChars)
    {
        if (buffer == nullptr || bufferChars <= 0)
            return SYNTH_BAD_ARGUMENT;
        buffer[0] = L'\0';
        if (text.size() >= static_cast<size_t>(bufferChars))
            return SYNTH_BAD_ARGUMENT;
        text.copy(buffer, text.size());
        buffer[text.size()] = L'\0';
        return SYNTH_OK;
    }

    // Common frame of the functions that work on the port: state lock, error message, log,
    // and no exception to the caller.
    template <typename Work>
    int Run(const wchar_t* name, Work work) noexcept
    {
        try
        {
            const std::lock_guard lock(g_state.mutex);
            Result result;
            try
            {
                result = work(g_state.session);
            }
            catch (const std::exception& error)
            {
                const std::string_view what(error.what());
                result = Fail(SYNTH_INTERNAL, L"Unexpected error: " + std::wstring(what.begin(), what.end()));
            }
            catch (...)
            {
                result = Fail(SYNTH_INTERNAL, L"Unexpected error.");
            }

            if (!result.Ok())
                log::Write(result.code == SYNTH_ALREADY_RUNNING ? SYNTH_LOG_WARNING : SYNTH_LOG_ERROR,
                    Component, result.code, std::format(L"{}: {}", name, result.message));
            const int code = result.code;
            g_state.lastError = std::move(result.message);
            return code;
        }
        catch (...)
        {
            return SYNTH_INTERNAL;
        }
    }

    Result CheckMode(int mode)
    {
        if (mode == SYNTH_MODE_MT32 || mode == SYNTH_MODE_GM)
            return {};
        return Fail(SYNTH_BAD_ARGUMENT, std::format(L"Unknown mode {}.", mode));
    }

    // Copies the paths of the caller.
    Result ReadPlaces(const wchar_t* const* paths, int count, std::vector<std::wstring>& places)
    {
        if (count < 0 || (count > 0 && paths == nullptr))
            return Fail(SYNTH_BAD_ARGUMENT, L"The list of data paths is not valid.");
        for (int i = 0; i < count; ++i)
        {
            if (paths[i] == nullptr || *paths[i] == L'\0')
                return Fail(SYNTH_BAD_ARGUMENT, L"A data path is empty.");
            places.emplace_back(paths[i]);
        }
        return {};
    }

    // The checks that need no other thread. The others are in PortSession.
    Result CheckHost(int mode)
    {
        const uint32_t build = GetWindowsBuild();
        log::Write(SYNTH_LOG_INFO, Component, SYNTH_OK, std::format(L"" PRODUCT_NAME L" {}, Windows build {}, mode {}",
            L"" PRODUCT_VERSION, build, mode == SYNTH_MODE_GM ? L"gm" : L"mt32"));

        if (Result result = CheckWindows(build); !result.Ok())
            return result;
        log::Write(SYNTH_LOG_INFO, Component, SYNTH_OK, L"Windows version: supported");
        return {};
    }

    // Without a player, checks the ROMs or the SoundFont and the audio output, and plays nothing.
    midi::PortSession::DataCheck Prepare(int mode, std::vector<std::wstring> hostPlaces, std::shared_ptr<audio::Player> player)
    {
        return [mode, hostPlaces = std::move(hostPlaces), player = std::move(player)](TimedCall& call) -> Result
        {
            // The files can be on a drive that does not answer.
            call.SetTimeoutResult(mode == SYNTH_MODE_GM
                ? Fail(SYNTH_SOUNDFONT_MISSING, L"The SoundFont could not be read in time.")
                : Fail(SYNTH_ROMS_MISSING, L"The MT-32 ROMs could not be read in time."));

            const std::filesystem::path folder = ModuleFolder();
            const Settings settings = ReadSettings(folder);
            std::vector<std::wstring> places;
            if (!folder.empty())
                places.push_back(folder.native());
            places.insert(places.end(), hostPlaces.begin(), hostPlaces.end());

            std::unique_ptr<synth::Synth> synth;
            Result result = mode == SYNTH_MODE_GM
                ? synth::FindSoundFont(settings, places, audio::SampleRate, synth)
                : synth::FindMt32(settings, places, synth);
            if (!result.Ok())
                return result;

            call.SetTimeoutResult(Fail(SYNTH_AUDIO_FAILED, L"The audio output did not open in time."));
            const audio::OutputOptions output{ settings.output, settings.latency };
            return player ? player->Open(std::move(synth), output, settings.volume) : audio::AudioOutput::Probe(output);
        };
    }

    // Common frame of the two functions that give a name from a list of Windows.
    // read gets the number and gives no name after the end of the list.
    int GetListedName(TimedCalls& calls, int number, wchar_t* name, int nameChars,
        Result (*read)(int number, std::optional<std::wstring>& name), std::optional<int> failureCode = {}) noexcept
    {
        try
        {
            if (CopyText(L"", name, nameChars) != SYNTH_OK)
                return SYNTH_BAD_ARGUMENT;

            const auto found = std::make_shared<std::optional<std::wstring>>();
            const std::lock_guard lock(g_outputMutex);
            const Result result = calls.Run(TimeLimit, [number, found, read](TimedCall&) { return read(number, *found); });
            if (!result.Ok())
                return failureCode.value_or(result.code);
            return *found ? CopyText(**found, name, nameChars) : SYNTH_BAD_ARGUMENT;
        }
        catch (...)
        {
            return SYNTH_INTERNAL;
        }
    }
}

int __cdecl Synth_SetLog(const wchar_t* path, int level)
{
    if (level < SYNTH_LOG_ERROR || level > SYNTH_LOG_DEBUG)
        return SYNTH_BAD_ARGUMENT;
    return log::Open(path, level) ? SYNTH_OK : SYNTH_BAD_ARGUMENT;
}

int __cdecl Synth_Log(int level, const wchar_t* message)
{
    if (level < SYNTH_LOG_ERROR || level > SYNTH_LOG_DEBUG || message == nullptr)
        return SYNTH_BAD_ARGUMENT;
    log::Write(level, L"host", SYNTH_OK, message);
    return SYNTH_OK;
}

int __cdecl Synth_Check(int mode, const wchar_t* const* dataPaths, int dataPathCount)
{
    return Run(L"Check", [&](midi::PortSession& session) -> Result
    {
        std::vector<std::wstring> places;
        if (Result result = CheckMode(mode); !result.Ok())
            return result;
        if (Result result = ReadPlaces(dataPaths, dataPathCount, places); !result.Ok())
            return result;
        if (Result result = CheckHost(mode); !result.Ok())
            return result;
        return session.Check(Prepare(mode, std::move(places), nullptr));
    });
}

int __cdecl Synth_Start(int mode, const wchar_t* const* dataPaths, int dataPathCount, const wchar_t* portName)
{
    return Run(L"Start", [&](midi::PortSession& session) -> Result
    {
        std::vector<std::wstring> places;
        if (Result result = CheckMode(mode); !result.Ok())
            return result;
        if (Result result = ReadPlaces(dataPaths, dataPathCount, places); !result.Ok())
            return result;
        const std::wstring name = portName == nullptr ? DefaultPortName : portName;
        if (Result result = CheckPortName(name.c_str()); !result.Ok())
            return result;
        if (Result result = CheckHost(mode); !result.Ok())
            return result;
        const auto player = std::make_shared<audio::Player>();
        if (Result result = session.Start(name, Prepare(mode, std::move(places), player), player); !result.Ok())
            return result;

        log::Write(SYNTH_LOG_INFO, Component, SYNTH_OK, std::format(L"Started, port name: {}", name));
        return {};
    });
}

int __cdecl Synth_GetPortInfo(wchar_t* name, int nameChars, int* winmmNumber)
{
    if (name != nullptr && nameChars > 0)
        name[0] = L'\0';
    if (winmmNumber != nullptr)
        *winmmNumber = -1;

    return Run(L"GetPortInfo", [&](midi::PortSession& session) -> Result
    {
        if (winmmNumber == nullptr)
            return Fail(SYNTH_BAD_ARGUMENT, L"No place was given for the port number.");

        std::wstring portName;
        int number = -1;
        if (Result result = session.GetPort(portName, number); !result.Ok())
            return result;
        if (CopyText(portName, name, nameChars) != SYNTH_OK)
            return Fail(SYNTH_BAD_ARGUMENT, L"The buffer for the port name is missing or too small.");

        *winmmNumber = number;
        log::Write(SYNTH_LOG_DEBUG, Component, SYNTH_OK, std::format(L"Port number: {}", number));
        return {};
    });
}

int __cdecl Synth_GetLastError(wchar_t* buffer, int bufferChars)
{
    try
    {
        const std::lock_guard lock(g_state.mutex);
        return CopyText(g_state.lastError, buffer, bufferChars);
    }
    catch (...)
    {
        return SYNTH_INTERNAL;
    }
}

int __cdecl Synth_Stop(void)
{
    return Run(L"Stop", [](midi::PortSession& session) { return session.Stop(); });
}

int __cdecl Synth_GetVersion(wchar_t* buffer, int bufferChars)
{
    return CopyText(L"" PRODUCT_VERSION, buffer, bufferChars);
}

int __cdecl Synth_GetOutputPort(int number, wchar_t* name, int nameChars)
{
    return GetListedName(g_outputCalls, number, name, nameChars, [](int index, std::optional<std::wstring>& found) -> Result
    {
        found = midi::GetOutputName(index);
        return {};
    });
}

int __cdecl Synth_GetAudioOutput(int number, wchar_t* name, int nameChars)
{
    // Every failure here, even a time-out, is about the sound.
    return GetListedName(g_audioCalls, number, name, nameChars, audio::AudioOutput::GetName, SYNTH_AUDIO_FAILED);
}

int __cdecl Synth_Cleanup(void)
{
    return Run(L"Cleanup", [](midi::PortSession& session) -> Result
    {
        if (Result result = CheckWindows(GetWindowsBuild()); !result.Ok())
            return result;
        return session.Cleanup();
    });
}

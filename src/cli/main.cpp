// Command line over the DLL. It only reads arguments, waits and prints:
// everything about MIDI is in the DLL.

#include "Api.h"

#include "Product.h"
#include "core/Identity.h"

#include <Windows.h>
#include <ShlObj.h>

#include <cstdio>
#include <format>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace
{
    struct Options
    {
        std::wstring command;
        int mode = SYNTH_MODE_MT32;
        std::vector<std::wstring> romDirs;
        std::vector<std::wstring> soundFonts;
        std::wstring portName;
        bool hasPortName = false;
        std::wstring log;
        int logLevel = SYNTH_LOG_INFO;
        DWORD parentPid = 0;
    };

    HANDLE g_consoleStop = nullptr; // set when the console asks to stop
    HANDLE g_finished = nullptr;    // set when run has removed its port

    std::string ToUtf8(std::wstring_view text)
    {
        const int length = static_cast<int>(text.size());
        const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), length, nullptr, 0, nullptr, nullptr);
        std::string result(static_cast<size_t>(size), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text.data(), length, result.data(), size, nullptr, nullptr);
        return result;
    }

    // UTF-8 in files and pipes, native text in a console, whose code page stays as it is.
    void Print(DWORD streamId, std::wstring_view text)
    {
        const std::wstring line = std::wstring(text) + L"\n";
        const HANDLE stream = GetStdHandle(streamId);
        DWORD mode = 0;
        DWORD written = 0;
        if (GetConsoleMode(stream, &mode))
        {
            WriteConsoleW(stream, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
            return;
        }
        const std::string bytes = ToUtf8(line);
        WriteFile(stream, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
    }

    void PrintLine(std::wstring_view text) { Print(STD_OUTPUT_HANDLE, text); }
    void PrintError(std::wstring_view text) { Print(STD_ERROR_HANDLE, text); }

    // Prints the reason of a failure and returns its code.
    int Report(int code)
    {
        if (code != SYNTH_OK)
        {
            wchar_t message[4096];
            if (Synth_GetLastError(message, static_cast<int>(std::size(message))) != SYNTH_OK)
                message[0] = L'\0';
            PrintError(std::format(L"Error {}: {}", code, message));
        }
        return code;
    }

    int Usage(std::wstring_view problem)
    {
        PrintError(problem);
        PrintError(
            L"\nUsage: " PRODUCT_NAME L" <command> [options]\n"
            L"\n"
            L"  run         create the port and keep it until told to stop\n"
            L"  stop        stop the instance started by run\n"
            L"  check       run the checks without creating a port\n"
            L"  list-ports  list the MIDI outputs seen by older apps\n"
            L"  list-audio  list the audio outputs, for the settings file\n"
            L"  cleanup     remove the port left by a killed instance\n"
            L"  version     show the version\n"
            L"\n"
            L"  --mode mt32|gm       default: mt32 (run, check)\n"
            L"  --rom-dir <path>     folder of the MT-32 ROMs, for mt32 (run, check)\n"
            L"  --soundfont <path>   .sf2 file, or a folder with such files, for gm (run, check)\n"
            L"  --port-name <name>   name shown to the emulator (run)\n"
            L"  --parent-pid <pid>   stop when this process ends (run)\n"
            L"  --log <path>         log file\n"
            L"  --log-level error|warning|info|debug\n"
            L"\n"
            L"--rom-dir and --soundfont are optional and can be repeated. The path of " PRODUCT_NAME L".ini\n"
            L"comes first, then the folder of this program, then these paths in order.");
        return SYNTH_BAD_ARGUMENT;
    }

    // Returns an empty string, or what is wrong.
    std::wstring Parse(int count, wchar_t** arguments, Options& options)
    {
        if (count < 2)
            return L"No command was given.";
        options.command = arguments[1];

        for (int i = 2; i < count; i += 2)
        {
            const std::wstring_view name = arguments[i];
            if (i + 1 >= count)
                return std::format(L"Unknown option, or option without a value: {}", name);
            const std::wstring value = arguments[i + 1];

            if (name == L"--mode" && (value == L"mt32" || value == L"gm"))
                options.mode = value == L"mt32" ? SYNTH_MODE_MT32 : SYNTH_MODE_GM;
            else if (name == L"--rom-dir")
                options.romDirs.push_back(value);
            else if (name == L"--soundfont")
                options.soundFonts.push_back(value);
            else if (name == L"--port-name")
            {
                options.portName = value;
                options.hasPortName = true;
            }
            else if (name == L"--log")
                options.log = value;
            else if (name == L"--log-level")
            {
                if (value == L"error") options.logLevel = SYNTH_LOG_ERROR;
                else if (value == L"warning") options.logLevel = SYNTH_LOG_WARNING;
                else if (value == L"info") options.logLevel = SYNTH_LOG_INFO;
                else if (value == L"debug") options.logLevel = SYNTH_LOG_DEBUG;
                else return std::format(L"Unknown log level: {}", value);
            }
            else if (name == L"--parent-pid")
            {
                wchar_t* end = nullptr;
                options.parentPid = wcstoul(value.c_str(), &end, 10);
                if (options.parentPid == 0 || *end != L'\0')
                    return std::format(L"Not a process id: {}", value);
            }
            else
                return std::format(L"Unknown option or value: {} {}", name, value);
        }
        return {};
    }

    void OpenLog(const Options& options)
    {
        std::wstring path = options.log;
        if (path.empty())
        {
            PWSTR folder = nullptr;
            if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &folder)))
            {
                path = std::wstring(folder) + L"\\" PRODUCT_NAME;
                CreateDirectoryW(path.c_str(), nullptr);
                path += L"\\" PRODUCT_NAME L".log";
            }
            CoTaskMemFree(folder);
        }
        if (path.empty() || Synth_SetLog(path.c_str(), options.logLevel) != SYNTH_OK)
            PrintError(std::format(L"Warning: the log cannot be written: {}", path));
    }

    BOOL WINAPI OnConsoleEvent(DWORD event)
    {
        SetEvent(g_consoleStop);
        // Windows ends the process as soon as this returns, except for Ctrl+C and Ctrl+Break.
        if (event != CTRL_C_EVENT && event != CTRL_BREAK_EVENT)
            WaitForSingleObject(g_finished, 4000);
        return TRUE;
    }

    std::wstring EscapeJson(std::wstring_view text)
    {
        std::wstring result;
        for (const wchar_t c : text)
        {
            if (c == L'"' || c == L'\\')
                result += L'\\';
            result += c; // the DLL refuses control characters in port names
        }
        return result;
    }

    // Valid as long as the options.
    std::vector<const wchar_t*> DataPaths(const Options& options)
    {
        std::vector<const wchar_t*> paths;
        for (const std::wstring& path : options.mode == SYNTH_MODE_GM ? options.soundFonts : options.romDirs)
            paths.push_back(path.c_str());
        return paths;
    }

    int RunUntilStopped(const Options& options, HANDLE parent)
    {
        const std::vector<const wchar_t*> paths = DataPaths(options);
        int code = Synth_Start(options.mode, paths.data(), static_cast<int>(paths.size()),
            options.hasPortName ? options.portName.c_str() : nullptr);
        if (code != SYNTH_OK)
            return Report(code);

        // Created after the start, so it exists only for the instance that owns the port.
        const HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, midisynth::identity::StopEvent);

        wchar_t name[SYNTH_MAX_PORT_NAME + 1];
        int number = -1;
        code = Synth_GetPortInfo(name, static_cast<int>(std::size(name)), &number);
        if (code == SYNTH_OK)
        {
            PrintLine(std::format(L"{{\"status\":\"ready\",\"mode\":\"{}\",\"port\":\"{}\",\"number\":{}}}",
                options.mode == SYNTH_MODE_GM ? L"gm" : L"mt32", EscapeJson(name), number));

            HANDLE handles[3] = { g_consoleStop };
            const wchar_t* reasons[3] = { L"Stopping: Ctrl+C, or the console was closed." };
            DWORD count = 1;
            if (stop != nullptr)
            {
                reasons[count] = L"Stopping: stop command.";
                handles[count++] = stop;
            }
            if (parent != nullptr)
            {
                reasons[count] = L"Stopping: the parent process ended.";
                handles[count++] = parent;
            }
            const DWORD ended = WaitForMultipleObjects(count, handles, FALSE, INFINITE);
            Synth_Log(SYNTH_LOG_INFO, ended < count ? reasons[ended] : L"Stopping: the wait failed.");
        }
        else
            Report(code);

        const int stopCode = Report(Synth_Stop());
        if (stop != nullptr)
            CloseHandle(stop);
        return code != SYNTH_OK ? code : stopCode;
    }

    int CommandRun(const Options& options)
    {
        HANDLE parent = nullptr;
        if (options.parentPid != 0)
        {
            parent = OpenProcess(SYNCHRONIZE, FALSE, options.parentPid);
            if (parent == nullptr)
            {
                PrintError(std::format(L"The parent process cannot be watched: {}", options.parentPid));
                return SYNTH_BAD_ARGUMENT;
            }
        }

        g_consoleStop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        g_finished = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (g_consoleStop == nullptr || g_finished == nullptr)
            return SYNTH_INTERNAL;
        // A parent can start us with Ctrl+C ignored, and that setting is inherited.
        SetConsoleCtrlHandler(nullptr, FALSE);
        SetConsoleCtrlHandler(OnConsoleEvent, TRUE);

        const int code = RunUntilStopped(options, parent);
        SetEvent(g_finished);
        return code;
    }

    // Waits until the other instance has removed its port.
    int CommandStop()
    {
        const ULONGLONG deadline = GetTickCount64() + 10000;
        bool found = false;
        for (;;)
        {
            const HANDLE stop = OpenEventW(EVENT_MODIFY_STATE, FALSE, midisynth::identity::StopEvent);
            if (stop == nullptr)
            {
                if (GetLastError() == ERROR_ACCESS_DENIED)
                {
                    PrintError(L"The instance belongs to another user, or runs as administrator.");
                    return SYNTH_INTERNAL;
                }
                if (!found)
                    PrintError(L"No instance started by run was found.");
                return SYNTH_OK;
            }
            found = true;
            SetEvent(stop);
            CloseHandle(stop);
            if (GetTickCount64() >= deadline)
            {
                PrintError(L"The other instance did not stop in time.");
                return SYNTH_INTERNAL;
            }
            Sleep(50);
        }
    }

    int CommandList(int (__cdecl* getName)(int number, wchar_t* name, int nameChars))
    {
        wchar_t name[256];
        for (int number = 0;; ++number)
        {
            const int code = getName(number, name, static_cast<int>(std::size(name)));
            if (code == SYNTH_BAD_ARGUMENT)
                return SYNTH_OK;
            if (code != SYNTH_OK)
            {
                PrintError(L"Windows did not give the list.");
                return code;
            }
            PrintLine(std::format(L"{}\t{}", number, name));
        }
    }

    int CommandVersion()
    {
        wchar_t version[64];
        const int code = Synth_GetVersion(version, static_cast<int>(std::size(version)));
        if (code == SYNTH_OK)
            PrintLine(std::format(L"" PRODUCT_NAME L" {}\n" PRODUCT_COPYRIGHT, version));
        return code;
    }

    int Execute(int count, wchar_t** arguments)
    {
        Options options;
        if (const std::wstring problem = Parse(count, arguments, options); !problem.empty())
            return Usage(problem);

        if (options.command == L"version")
            return CommandVersion();
        if (options.command == L"list-ports")
            return CommandList(Synth_GetOutputPort);
        if (options.command == L"list-audio")
            return CommandList(Synth_GetAudioOutput);
        if (options.command == L"stop")
            return CommandStop();

        if (options.command != L"run" && options.command != L"check" && options.command != L"cleanup")
            return Usage(std::format(L"Unknown command: {}", options.command));

        OpenLog(options);
        if (options.command == L"run")
            return CommandRun(options);
        if (options.command == L"cleanup")
            return Report(Synth_Cleanup());

        const std::vector<const wchar_t*> paths = DataPaths(options);
        return Report(Synth_Check(options.mode, paths.data(), static_cast<int>(paths.size())));
    }
}

int wmain(int count, wchar_t** arguments)
{
    try
    {
        return Execute(count, arguments);
    }
    catch (...)
    {
        return SYNTH_INTERNAL;
    }
}

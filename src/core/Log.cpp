#include "core/Log.h"

#include "Api.h"

#include <Windows.h>

#include <format>
#include <mutex>
#include <string>

namespace
{
    constexpr LONGLONG MaxFileSize = 1024 * 1024;

    std::mutex g_mutex;
    HANDLE g_file = INVALID_HANDLE_VALUE;
    std::wstring g_path;
    int g_level = SYNTH_LOG_INFO;

    void Close()
    {
        if (g_file != INVALID_HANDLE_VALUE)
            CloseHandle(g_file);
        g_file = INVALID_HANDLE_VALUE;
    }

    // Append mode and full sharing: two processes can use the same file.
    void OpenFile()
    {
        g_file = CreateFileW(g_path.c_str(), FILE_APPEND_DATA,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    }

    void RotateIfNeeded()
    {
        LARGE_INTEGER size{};
        if (!GetFileSizeEx(g_file, &size) || size.QuadPart < MaxFileSize)
            return;

        Close();
        MoveFileExW(g_path.c_str(), (g_path + L".old").c_str(), MOVEFILE_REPLACE_EXISTING);
        OpenFile();
    }

    const wchar_t* LevelName(int level)
    {
        switch (level)
        {
        case SYNTH_LOG_ERROR: return L"error";
        case SYNTH_LOG_WARNING: return L"warning";
        case SYNTH_LOG_INFO: return L"info";
        default: return L"debug";
        }
    }

    std::string ToUtf8(std::wstring_view text)
    {
        const int length = static_cast<int>(text.size());
        const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), length, nullptr, 0, nullptr, nullptr);
        std::string result(static_cast<size_t>(size), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text.data(), length, result.data(), size, nullptr, nullptr);
        return result;
    }
}

namespace midisynth::log
{
    bool Open(const wchar_t* path, int level) noexcept
    {
        try
        {
            const std::lock_guard lock(g_mutex);
            Close();
            g_level = level;
            if (path == nullptr)
                return true;

            g_path = path;
            OpenFile();
            return g_file != INVALID_HANDLE_VALUE;
        }
        catch (...)
        {
            return false;
        }
    }

    void Write(int level, const wchar_t* component, int code, std::wstring_view message) noexcept
    {
        try
        {
            const std::lock_guard lock(g_mutex);
            if (g_file == INVALID_HANDLE_VALUE || level > g_level)
                return;

            RotateIfNeeded();

            SYSTEMTIME t{};
            GetLocalTime(&t);
            std::wstring line = std::format(
                L"{:04}-{:02}-{:02} {:02}:{:02}:{:02}.{:03} {} {} {} {}",
                t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds,
                LevelName(level), component, code, message);

            // One event per line, even if Windows or the caller supplied line breaks.
            for (wchar_t& c : line)
            {
                if (c == L'\r' || c == L'\n')
                    c = L' ';
            }

            const std::string bytes = ToUtf8(line) + "\r\n";
            DWORD written = 0;
            WriteFile(g_file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
        }
        catch (...)
        {
        }
    }
}

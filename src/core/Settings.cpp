#include "core/Settings.h"

#include "Product.h"
#include "core/Log.h"
#include "core/Result.h"

#include <Windows.h>

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>

namespace
{
    namespace fs = std::filesystem;

    constexpr wchar_t Component[] = L"settings";
    constexpr uintmax_t MaxFileSize = 1024 * 1024;

    std::optional<std::wstring> FromUtf8(std::string_view text)
    {
        if (text.empty())
            return std::wstring();
        const int length = static_cast<int>(text.size());
        const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, nullptr, 0);
        if (size == 0)
            return std::nullopt;
        std::wstring result(static_cast<size_t>(size), L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, result.data(), size);
        return result;
    }

    std::wstring_view Trim(std::wstring_view text)
    {
        constexpr std::wstring_view blanks = L" \t\r";
        const size_t first = text.find_first_not_of(blanks);
        if (first == std::wstring_view::npos)
            return {};
        return text.substr(first, text.find_last_not_of(blanks) - first + 1);
    }

    bool SameName(std::wstring_view a, std::wstring_view b)
    {
        return CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
    }

    // Whole numbers only, without a sign.
    std::optional<uint32_t> ToNumber(std::wstring_view text)
    {
        const bool digits = std::ranges::all_of(text, [](wchar_t c) { return c >= L'0' && c <= L'9'; });
        if (text.empty() || text.size() > 6 || !digits)
            return std::nullopt;
        uint32_t number = 0;
        for (const wchar_t c : text)
            number = number * 10 + static_cast<uint32_t>(c - L'0');
        return number;
    }

    // Applies one setting. Returns an empty text, or what is wrong.
    std::wstring Apply(midisynth::Settings& settings, std::wstring_view section, std::wstring_view key,
        std::wstring_view value, const fs::path& folder)
    {
        std::error_code error;
        if (SameName(section, L"GeneralMidi") && SameName(key, L"SoundFont"))
        {
            settings.soundFont.clear();
            const bool onlyName = value.find_first_of(L"\\/:") == std::wstring_view::npos;
            const fs::path path = onlyName ? fs::path(value) : folder / value;
            if (!value.empty() && !onlyName && !fs::is_regular_file(path, error))
                return std::format(L"this SoundFont does not exist: {}", path.native());
            settings.soundFont = path.native();
        }
        else if (SameName(section, L"MT32") && SameName(key, L"RomFolder"))
        {
            settings.romFolder.clear();
            if (value.empty())
                return {};
            const fs::path path = folder / value;
            if (!fs::is_directory(path, error))
                return std::format(L"this folder does not exist: {}", path.native());
            settings.romFolder = path.native();
        }
        else if (SameName(section, L"Audio") && SameName(key, L"Output"))
            settings.output = value;
        else if (SameName(section, L"Audio") && SameName(key, L"Volume"))
        {
            settings.volume = 1.0f;
            const std::optional<uint32_t> number = ToNumber(value);
            if (!value.empty() && (!number || *number > 200))
                return std::format(L"Volume must be a whole number from 0 to 200, not {}", value);
            if (number)
                settings.volume = static_cast<float>(*number) / 100.0f;
        }
        else if (SameName(section, L"Audio") && SameName(key, L"Latency"))
        {
            settings.latency = 0;
            const std::optional<uint32_t> number = ToNumber(value);
            if (!value.empty() && (!number || *number > 500 || (*number > 0 && *number < 10)))
                return std::format(L"Latency must be 0, or a whole number from 10 to 500, not {}", value);
            settings.latency = number.value_or(0);
        }
        else
            return std::format(L"unknown setting: [{}] {}", section, key);
        return {};
    }
}

namespace midisynth
{
    Settings ParseSettings(std::string_view text, const fs::path& folder, std::vector<std::wstring>& warnings)
    {
        Settings settings;
        std::wstring section;
        if (text.starts_with("\xEF\xBB\xBF"))
            text.remove_prefix(3);

        for (int number = 1; !text.empty(); ++number)
        {
            const size_t end = text.find('\n');
            const std::optional<std::wstring> wide = FromUtf8(text.substr(0, end));
            text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);

            std::wstring problem;
            if (!wide)
                problem = L"the text is not in UTF-8";
            else if (const std::wstring_view line = Trim(*wide); line.empty() || line.front() == L';' || line.front() == L'#')
                continue;
            else if (line.front() == L'[' && line.back() == L']')
                section = Trim(line.substr(1, line.size() - 2));
            else if (const size_t equals = line.find(L'='); equals == std::wstring_view::npos)
                problem = std::format(L"not a setting: {}", line);
            else
            {
                std::wstring_view value = Trim(line.substr(equals + 1));
                if (value.size() >= 2 && value.front() == L'"' && value.back() == L'"')
                    value = value.substr(1, value.size() - 2);
                problem = Apply(settings, section, Trim(line.substr(0, equals)), value, folder);
            }
            if (!problem.empty())
                warnings.push_back(std::format(L"Line {} is ignored: {}", number, problem));
        }
        return settings;
    }

    Settings ReadSettings(const fs::path& folder)
    {
        const fs::path path = folder / (L"" PRODUCT_NAME L".ini");
        std::error_code error;
        if (folder.empty() || !fs::is_regular_file(path, error))
            return {};

        std::ifstream file(path, std::ios::binary);
        const uintmax_t size = fs::file_size(path, error);
        std::string text;
        if (file && !error && size <= MaxFileSize)
            text.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        if (!file || error || size > MaxFileSize)
        {
            log::Write(SYNTH_LOG_WARNING, Component, SYNTH_OK, std::format(L"The settings file cannot be read: {}", path.native()));
            return {};
        }

        log::Write(SYNTH_LOG_INFO, Component, SYNTH_OK, std::format(L"Settings file: {}", path.native()));
        std::vector<std::wstring> warnings;
        const Settings settings = ParseSettings(text, folder, warnings);
        for (const std::wstring& warning : warnings)
            log::Write(SYNTH_LOG_WARNING, Component, SYNTH_OK, warning);
        return settings;
    }
}

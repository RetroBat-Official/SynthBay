#include "synth/DataSearch.h"

#include "core/Log.h"
#include "synth/Mt32Synth.h"
#include "synth/SoundFontSynth.h"

#include <Windows.h>

#include <algorithm>
#include <filesystem>
#include <format>
#include <utility>

namespace
{
    namespace fs = std::filesystem;

    constexpr wchar_t Component[] = L"synth";

    int CompareNames(const std::wstring& a, const std::wstring& b)
    {
        return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE);
    }

    void AddOnce(std::vector<std::wstring>& places, const std::wstring& place)
    {
        if (std::ranges::none_of(places, [&](const std::wstring& known) { return CompareNames(known, place) == CSTR_EQUAL; }))
            places.push_back(place);
    }

    // The .sf2 files of a folder, by name.
    std::vector<std::wstring> ListSoundFonts(const std::wstring& folder, std::error_code& error)
    {
        std::vector<std::wstring> files;
        for (fs::directory_iterator it(folder, error); !error && it != fs::directory_iterator(); it.increment(error))
        {
            std::error_code fileError;
            if (CompareNames(it->path().extension().native(), L".sf2") == CSTR_EQUAL && it->is_regular_file(fileError))
                files.push_back(it->path().native());
        }
        std::ranges::sort(files, [](const std::wstring& a, const std::wstring& b) { return CompareNames(a, b) == CSTR_LESS_THAN; });
        return files;
    }
}

namespace midisynth::synth
{
    Result FindMt32(const Settings& settings, const std::vector<std::wstring>& folders, std::unique_ptr<Synth>& synth)
    {
        std::vector<std::wstring> places;
        if (!settings.romFolder.empty())
            places.push_back(settings.romFolder);
        for (const std::wstring& folder : folders)
            AddOnce(places, folder);

        int code = SYNTH_ROMS_MISSING;
        std::wstring tried;
        for (const std::wstring& place : places)
        {
            std::unique_ptr<Mt32Synth> found;
            Result result = Mt32Synth::Load(place.c_str(), found);
            if (result.Ok())
            {
                log::Write(SYNTH_LOG_INFO, Component, SYNTH_OK, std::format(L"ROM folder: {}", place));
                synth = std::move(found);
                return {};
            }
            // Another folder can only help if the ROMs are the problem.
            if (result.code != SYNTH_ROMS_MISSING && result.code != SYNTH_ROMS_INVALID)
                return result;
            if (result.code == SYNTH_ROMS_INVALID)
                code = SYNTH_ROMS_INVALID;
            if (place == settings.romFolder)
                log::Write(SYNTH_LOG_WARNING, Component, result.code, L"The ROM folder of the settings is ignored. " + result.message);
            tried += L" - " + result.message;
        }
        return Fail(code, L"No complete MT-32 ROM set was found." + tried);
    }

    Result FindSoundFont(const Settings& settings, const std::vector<std::wstring>& places, uint32_t sampleRate,
        std::unique_ptr<Synth>& synth)
    {
        std::vector<std::wstring> files;
        std::wstring tried;
        std::error_code error;

        // The choice of the settings: a path, or a name to look for in the folders.
        if (const fs::path chosen = settings.soundFont; chosen.has_parent_path())
            files.push_back(chosen.native());
        else if (!chosen.empty())
        {
            for (const std::wstring& place : places)
            {
                if (const fs::path file = fs::path(place) / chosen; fs::is_regular_file(file, error))
                    AddOnce(files, file.native());
            }
            if (files.empty())
                log::Write(SYNTH_LOG_WARNING, Component, SYNTH_SOUNDFONT_MISSING,
                    std::format(L"The SoundFont of the settings was not found, so it is ignored: {}", settings.soundFont));
        }

        for (const std::wstring& place : places)
        {
            if (fs::is_regular_file(place, error))
            {
                AddOnce(files, place);
                continue;
            }
            const std::vector<std::wstring> found = ListSoundFonts(place, error);
            if (found.empty())
                tried += std::format(L" - {}: {}", error ? L"The folder cannot be read" : L"The folder contains no .sf2 file", place);
            for (const std::wstring& file : found)
                AddOnce(files, file);
        }

        for (const std::wstring& file : files)
        {
            std::unique_ptr<SoundFontSynth> found;
            Result result = SoundFontSynth::Load(file, sampleRate, found);
            if (result.Ok())
            {
                log::Write(SYNTH_LOG_INFO, Component, SYNTH_OK, std::format(L"SoundFont: {}", file));
                synth = std::move(found);
                return {};
            }
            if (result.code != SYNTH_SOUNDFONT_INVALID)
                return result;
            log::Write(SYNTH_LOG_WARNING, Component, result.code, result.message);
            tried += L" - " + result.message;
        }
        return Fail(files.empty() ? SYNTH_SOUNDFONT_MISSING : SYNTH_SOUNDFONT_INVALID, L"No usable SoundFont was found." + tried);
    }
}

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace midisynth
{
    // The optional settings file of the user. An empty text means that nothing was chosen.
    struct Settings
    {
        std::wstring soundFont; // whole path, or only a name to look for in the usual folders
        std::wstring romFolder; // whole path
        std::wstring output;    // name of the audio output, or its beginning
        float volume = 1.0f;    // 0 to 2
        uint32_t latency = 0;   // size of the audio buffer in ms, 0 for the smallest
    };

    // Reads PRODUCT_NAME.ini in this folder and logs what is wrong in it.
    // Can block if the drive does not answer.
    Settings ReadSettings(const std::filesystem::path& folder);

    // text is UTF-8. Relative paths start from folder. Wrong values are ignored, with one warning each.
    Settings ParseSettings(std::string_view text, const std::filesystem::path& folder, std::vector<std::wstring>& warnings);
}

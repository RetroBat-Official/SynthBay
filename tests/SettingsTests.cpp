// The settings file. Creates no MIDI port and opens no audio output.

#include "Expect.h"
#include "Product.h"
#include "core/ModuleFiles.h"
#include "core/Settings.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using midisynth::Settings;

void TestSettings(const fs::path& parent)
{
    const fs::path folder = parent / L"settings é 音";
    fs::create_directories(folder / L"ROMs é");
    std::ofstream(folder / L"music é.sf2") << 'x';

    std::vector<std::wstring> warnings;
    const auto parse = [&](std::string_view text)
    {
        warnings.clear();
        return midisynth::ParseSettings(text, folder, warnings);
    };
    const auto isDefault = [](const Settings& s)
    {
        return s.soundFont.empty() && s.romFolder.empty() && s.output.empty() && s.volume == 1.0f && s.latency == 0;
    };

    EXPECT(isDefault(parse("")) && warnings.empty());
    EXPECT(isDefault(parse("; comment\r\n# another\r\n\r\n[Audio]\r\nVolume=\r\nOutput=\r\nLatency=\r\n[MT32]\nRomFolder=\n[GeneralMidi]\nSoundFont=\n"))
        && warnings.empty());

    // Every setting, with a byte order mark, spaces, quotes and other letter cases.
    Settings s = parse("\xEF\xBB\xBF[audio]\r\n volume = 50 \r\nOutput=\"Speakers (\xC3\xA9)\"\r\nLatency=100\r\n"
        "[ mt32 ]\r\nromfolder=ROMs \xC3\xA9\r\n[GeneralMidi]\r\nSoundFont=.\\music \xC3\xA9.sf2");
    EXPECT(warnings.empty());
    EXPECT(s.volume == 0.5f && s.latency == 100 && s.output == L"Speakers (é)");
    EXPECT(fs::equivalent(s.romFolder, folder / L"ROMs é") && fs::path(s.romFolder).is_absolute());
    EXPECT(fs::equivalent(s.soundFont, folder / L"music é.sf2") && fs::path(s.soundFont).is_absolute());

    // Only a name: it is searched later, so it can be missing here.
    EXPECT(parse("[GeneralMidi]\nSoundFont=other.sf2").soundFont == L"other.sf2" && warnings.empty());

    // Limits.
    EXPECT(parse("[Audio]\nVolume=0").volume == 0.0f && warnings.empty());
    EXPECT(parse("[Audio]\nVolume=200\nLatency=10").volume == 2.0f && warnings.empty());
    EXPECT(parse("[Audio]\nLatency=500").latency == 500 && warnings.empty());

    // Wrong values: one warning each, with the line, and the other lines still count.
    for (const char* line : { "Volume=201", "Volume=-1", "Volume=loud", "Volume=50%", "Volume=99999999999", "Latency=9", "Latency=501",
        "Latency=1.5", "Speed=3", "no equals sign", "[MT32]\nRomFolder=missing folder", "[MT32]\nRomFolder=music \xC3\xA9.sf2",
        "[GeneralMidi]\nSoundFont=.\\missing.sf2", "[Other]\nVolume=3", "[MT32]\nVolume=3", "Output=\xFF\xFE" })
    {
        EXPECT(isDefault(parse(std::string("[Audio]\n") + line)) && warnings.size() == 1);
    }
    s = parse("[Audio]\nVolume=loud\nLatency=20\nVolume=30");
    EXPECT(s.volume == 0.3f && s.latency == 20 && warnings.size() == 1 && warnings[0].starts_with(L"Line 2 "));
    EXPECT(isDefault(parse("Volume=50")) && warnings.size() == 1); // no section

    // The file itself.
    EXPECT(isDefault(midisynth::ReadSettings(folder)));
    EXPECT(isDefault(midisynth::ReadSettings({})));
    std::ofstream(folder / L"" PRODUCT_NAME L".ini", std::ios::binary) << "[Audio]\r\nVolume=25\r\n";
    EXPECT(midisynth::ReadSettings(folder).volume == 0.25f);

    // The example delivered with the program is valid and changes nothing.
    std::ifstream example(midisynth::ModuleFolder() / L"" PRODUCT_NAME L".example.ini", std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(example)), std::istreambuf_iterator<char>());
    EXPECT(text.find("[Audio]") != std::string::npos);
    EXPECT(isDefault(parse(text)) && warnings.empty());
}

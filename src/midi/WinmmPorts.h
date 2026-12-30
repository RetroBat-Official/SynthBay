#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

// MIDI outputs as older apps see them. These calls may block if the MIDI service does not answer.
namespace midisynth::midi
{
    std::optional<std::wstring> GetOutputName(int number);

    // Numbers of the outputs with exactly this name.
    std::vector<int> FindOutputs(std::wstring_view name);
}

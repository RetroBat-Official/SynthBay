#pragma once

#include "core/Settings.h"
#include "synth/Synth.h"

#include <memory>
#include <string>
#include <vector>

namespace midisynth::synth
{
    // Loads the synthesizer of a mode with the first usable data: the choice of the settings first,
    // then these folders in order, without their subfolders. The log says what is used.
    // On failure, the message says every place tried. Can block if a drive does not answer.

    // SYNTH_ROMS_MISSING or SYNTH_ROMS_INVALID if no folder has a complete set.
    Result FindMt32(const Settings& settings, const std::vector<std::wstring>& folders, std::unique_ptr<Synth>& synth);

    // A place can also be a file. In a folder, the .sf2 files are tried in alphabetical order.
    // SYNTH_SOUNDFONT_MISSING if there is no file, SYNTH_SOUNDFONT_INVALID if none can be used.
    Result FindSoundFont(const Settings& settings, const std::vector<std::wstring>& places, uint32_t sampleRate,
        std::unique_ptr<Synth>& synth);
}

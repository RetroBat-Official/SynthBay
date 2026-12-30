#pragma once

#include <string_view>

namespace midisynth::log
{
    // Uses the SYNTH_LOG_* levels. A null path closes the file.
    bool Open(const wchar_t* path, int level) noexcept;

    // Does nothing without a file. Never throws and never reports a failure:
    // logging must not disturb the music. Do not call it from an audio or MIDI callback.
    void Write(int level, const wchar_t* component, int code, std::wstring_view message) noexcept;
}

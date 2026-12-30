#pragma once

#include "Api.h"

#include <string>
#include <utility>

namespace midisynth
{
    // One of the SYNTH_* codes, and the reason when it is not SYNTH_OK.
    struct Result
    {
        int code = SYNTH_OK;
        std::wstring message;

        bool Ok() const { return code == SYNTH_OK; }
    };

    inline Result Fail(int code, std::wstring message)
    {
        return { code, std::move(message) };
    }
}

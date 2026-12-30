#include "midi/WinmmPorts.h"

#include <Windows.h>
#include <mmsystem.h>

namespace midisynth::midi
{
    std::optional<std::wstring> GetOutputName(int number)
    {
        MIDIOUTCAPSW caps{};
        if (number < 0 || static_cast<UINT>(number) >= midiOutGetNumDevs()
            || midiOutGetDevCapsW(static_cast<UINT_PTR>(number), &caps, sizeof(caps)) != MMSYSERR_NOERROR)
        {
            return std::nullopt;
        }
        return caps.szPname;
    }

    std::vector<int> FindOutputs(std::wstring_view name)
    {
        std::vector<int> numbers;
        const int count = static_cast<int>(midiOutGetNumDevs());
        for (int number = 0; number < count; ++number)
        {
            if (GetOutputName(number) == name)
                numbers.push_back(number);
        }
        return numbers;
    }
}

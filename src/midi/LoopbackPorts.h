#pragma once

#include "midi/PortProvider.h"

#include <string_view>

namespace midisynth::midi
{
    // Pairs of loopback endpoints of Windows MIDI Services. They belong to the service,
    // so this class keeps nothing: it finds its pairs by their fixed ids. The emulator plays on
    // side A, and the DLL listens on side B. Nothing is ever sent to side B.
    class LoopbackPorts final : public PortProvider
    {
    public:
        Result CheckAvailable() override;
        Result Open(const PortRequest& request) override;
        Result Listen(const PortRequest& request, std::shared_ptr<MessageSink> sink,
            std::shared_ptr<Listener>& listener) override;
        Result FindNumber(const PortRequest& request, std::optional<int>& number) override;
        Result Remove(const std::wstring& gameId, const std::wstring& synthId) override;
    };

    // True if the Windows device id is the one of a loopback endpoint created with uniqueId.
    // side is L'A' or L'B'.
    bool IsLoopbackEndpoint(std::wstring_view deviceId, wchar_t side, std::wstring_view uniqueId);
}

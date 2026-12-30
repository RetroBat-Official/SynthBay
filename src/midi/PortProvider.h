#pragma once

#include "core/Result.h"
#include "midi/MessageParser.h"

#include <memory>
#include <optional>
#include <string>

namespace midisynth::midi
{
    struct PortRequest
    {
        std::wstring gameName;  // displayed name of the side the emulator uses
        std::wstring synthName; // displayed name of the side the DLL listens on
        std::wstring gameId;    // fixed ids, see core/Identity.h
        std::wstring synthId;
    };

    // Open reception of messages. Close may block, and can be called again.
    class Listener
    {
    public:
        virtual ~Listener() = default;
        virtual void Close() = 0;
    };

    // Way to give a port to the emulator. Any call may block. PortSession calls it on
    // threads of the DLL that joined no COM apartment, never on the thread of the host.
    class PortProvider
    {
    public:
        virtual ~PortProvider() = default;

        // SYNTH_MIDI_UNAVAILABLE if ports cannot be created on this PC. Creates nothing.
        virtual Result CheckAvailable() = 0;

        // Creates the port, or takes over the one left by a killed process.
        // The caller must hold the instance lock.
        virtual Result Open(const PortRequest& request) = 0;

        // Starts to receive what the emulator plays on the open port.
        virtual Result Listen(const PortRequest& request, std::shared_ptr<MessageSink> sink,
            std::shared_ptr<Listener>& listener) = 0;

        // Current WinMM number of the output the emulator uses. Empty if older apps do not see it.
        virtual Result FindNumber(const PortRequest& request, std::optional<int>& number) = 0;

        // Removes the port with these ids, whoever created it. SYNTH_OK if there is none.
        virtual Result Remove(const std::wstring& gameId, const std::wstring& synthId) = 0;
    };
}

#pragma once

#include "core/InstanceLock.h"
#include "core/TimedCall.h"
#include "midi/PortProvider.h"

#include <chrono>
#include <functional>
#include <memory>
#include <string>

namespace midisynth::midi
{
    // Fixed identity of the port, see core/Identity.h.
    struct PortIdentity
    {
        std::wstring gameId;
        std::wstring synthId;
        std::wstring mutexName;
    };

    // The port, from start to stop. Every function returns within the limit,
    // even if Windows never answers. Not thread-safe: the owner protects it.
    class PortSession
    {
    public:
        // Checks the ROMs or the SoundFont, then the sound. For Start, also opens the sink.
        // It runs on another thread, so it owns its data, and it says what a time-out means.
        using DataCheck = std::function<Result(TimedCall&)>;

        PortSession(std::shared_ptr<PortProvider> provider, PortIdentity identity, std::chrono::milliseconds limit);

        Result Check(DataCheck checkData);

        // SYNTH_OK only when older apps can see the port. After a failure, no port remains,
        // or it is removed as soon as Windows answers.
        // sink receives the messages from the emulator until Stop. Closed after any failure.
        Result Start(const std::wstring& name, DataCheck checkData, std::shared_ptr<MessageSink> sink);

        // number is the current WinMM number.
        Result GetPort(std::wstring& name, int& number);

        // After a failure, the session keeps running so that the caller can try again.
        Result Stop();

        // Removes the port left by a killed process.
        Result Cleanup();

    private:
        // Shared with the threads of blocked calls.
        struct OpenPort
        {
            InstanceLock lock;
            std::shared_ptr<Listener> listener;
            std::shared_ptr<MessageSink> sink;
        };

        // Reception ends first, then the sound, then the port.
        static Result Close(PortProvider& provider, OpenPort& port, const PortIdentity& identity);

        std::shared_ptr<PortProvider> m_provider;
        PortIdentity m_identity;
        std::chrono::milliseconds m_limit;
        TimedCalls m_calls;
        std::shared_ptr<OpenPort> m_port; // set while running
        PortRequest m_request;            // valid while running
    };
}

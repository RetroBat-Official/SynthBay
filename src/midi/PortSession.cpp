#include "midi/PortSession.h"

#include "core/Log.h"

#include <format>
#include <optional>
#include <thread>
#include <utility>

namespace
{
    using namespace midisynth;

    constexpr wchar_t Component[] = L"port";
    constexpr auto PollInterval = std::chrono::milliseconds(10);

    // In this order: MIDI service, ROMs or SoundFont, sound. No port is created.
    Result RunChecks(TimedCall& call, midi::PortProvider& provider, const midi::PortSession::DataCheck& checkData)
    {
        if (Result result = provider.CheckAvailable(); !result.Ok())
            return result;
        log::Write(SYNTH_LOG_INFO, Component, SYNTH_OK, L"MIDI service: available");
        return checkData(call);
    }

    // The WinMM list is the reference, because it is what the emulator reads.
    Result WaitUntilVisible(midi::PortProvider& provider, const midi::PortRequest& request, TimedCall::Clock::time_point deadline)
    {
        const auto start = TimedCall::Clock::now();
        for (;;)
        {
            std::optional<int> number;
            if (Result result = provider.FindNumber(request, number); !result.Ok())
                return result;
            const auto now = TimedCall::Clock::now();
            if (number)
            {
                log::Write(SYNTH_LOG_INFO, Component, SYNTH_OK, std::format(L"Visible to older apps after {} ms, number {}.",
                    std::chrono::duration_cast<std::chrono::milliseconds>(now - start).count(), *number));
                return {};
            }
            if (now >= deadline)
                return Fail(SYNTH_PORT_TIMEOUT, L"The port was created, but older apps do not see it.");
            std::this_thread::sleep_for(PollInterval);
        }
    }
}

namespace midisynth::midi
{
    PortSession::PortSession(std::shared_ptr<PortProvider> provider, PortIdentity identity, std::chrono::milliseconds limit)
        : m_provider(std::move(provider)), m_identity(std::move(identity)), m_limit(limit)
    {
    }

    Result PortSession::Check(DataCheck checkData)
    {
        return m_calls.Run(m_limit, [provider = m_provider, checkData = std::move(checkData)](TimedCall& call)
        {
            return RunChecks(call, *provider, checkData);
        });
    }

    Result PortSession::Close(PortProvider& provider, OpenPort& port, const PortIdentity& identity)
    {
        if (port.listener)
            port.listener->Close();
        if (port.sink)
            port.sink->Close();
        Result result = provider.Remove(identity.gameId, identity.synthId);
        if (result.Ok())
        {
            port.listener.reset();
            port.lock.Release();
        }
        return result;
    }

    Result PortSession::Start(const std::wstring& name, DataCheck checkData, std::shared_ptr<MessageSink> sink)
    {
        const PortRequest request{ name, name + L" (Synth)", m_identity.gameId, m_identity.synthId };
        const auto port = std::make_shared<OpenPort>();
        port->sink = std::move(sink);

        // Leaves time to remove a port that never becomes visible.
        const auto margin = m_limit / 10;

        Result result = m_calls.Run(m_limit,
            [provider = m_provider, checkData = std::move(checkData),
                request, port, identity = m_identity, margin]
            (TimedCall& call) -> Result
            {
                // Whatever fails below, no sound stays open.
                struct SinkCloser
                {
                    MessageSink* sink;
                    ~SinkCloser() { if (sink != nullptr) sink->Close(); }
                } closer{ port->sink.get() };

                if (Result checks = RunChecks(call, *provider, checkData); !checks.Ok())
                    return checks;
                call.SetTimeoutResult(Fail(SYNTH_MIDI_UNAVAILABLE, L"The Windows MIDI service did not create the port in time."));
                if (call.Abandoned())
                    return Fail(SYNTH_MIDI_UNAVAILABLE, L"The caller no longer waits for the port.");

                if (!port->lock.TryAcquire(identity.mutexName.c_str()))
                    return Fail(SYNTH_ALREADY_RUNNING, L"Another instance already owns the port.");

                if (Result opened = provider->Open(request); !opened.Ok())
                {
                    port->lock.Release();
                    return opened;
                }

                // Listen first: the emulator can play as soon as it sees the port.
                Result ready = provider->Listen(request, port->sink, port->listener);
                if (ready.Ok())
                {
                    call.SetTimeoutResult(Fail(SYNTH_PORT_TIMEOUT, L"The port was created, but older apps did not see it in time."));
                    ready = WaitUntilVisible(*provider, request, call.Deadline() - margin);
                }
                if (ready.Ok())
                    closer.sink = nullptr;
                else
                {
                    Close(*provider, *port, identity);
                    port->lock.Release();
                }
                return ready;
            },
            [provider = m_provider, port, identity = m_identity]
            {
                Close(*provider, *port, identity);
                port->lock.Release();
            });

        if (result.Ok())
        {
            m_port = port;
            m_request = request;
        }
        return result;
    }

    Result PortSession::GetPort(std::wstring& name, int& number)
    {
        if (!m_port)
            return Fail(SYNTH_BAD_ARGUMENT, L"The port is not started.");

        const auto found = std::make_shared<std::optional<int>>();
        Result result = m_calls.Run(m_limit, [provider = m_provider, request = m_request, found](TimedCall&)
        {
            return provider->FindNumber(request, *found);
        });
        if (!result.Ok())
            return result;
        if (!*found)
            return Fail(SYNTH_PORT_TIMEOUT, L"Older apps do not see the port at this moment.");

        name = m_request.gameName;
        number = **found;
        return {};
    }

    Result PortSession::Stop()
    {
        if (!m_port)
            return {};

        Result result = m_calls.Run(m_limit, [provider = m_provider, port = m_port, identity = m_identity](TimedCall&)
        {
            return Close(*provider, *port, identity);
        });
        if (!result.Ok())
            return result;

        m_port.reset();
        log::Write(SYNTH_LOG_INFO, Component, SYNTH_OK, L"Stopped by the caller.");
        return {};
    }

    Result PortSession::Cleanup()
    {
        return m_calls.Run(m_limit, [provider = m_provider, identity = m_identity](TimedCall&) -> Result
        {
            if (Result result = provider->CheckAvailable(); !result.Ok())
                return result;

            // Held until the end, so that no instance can start during the removal.
            InstanceLock lock;
            if (!lock.TryAcquire(identity.mutexName.c_str()))
                return Fail(SYNTH_ALREADY_RUNNING, L"A live instance owns the port, so it was not removed.");
            return provider->Remove(identity.gameId, identity.synthId);
        });
    }
}

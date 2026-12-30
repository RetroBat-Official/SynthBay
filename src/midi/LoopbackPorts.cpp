#include "midi/LoopbackPorts.h"

#include "Product.h"
#include "core/Log.h"
#include "core/ModuleFiles.h"
#include "midi/WinmmPorts.h"

#include <Windows.h>
#include <combaseapi.h>

#include <winrt/base.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Midi2.h>
#include <winrt/Windows.Devices.Midi2.Enumeration.h>
#include <winrt/Windows.Devices.Midi2.Enumeration.Legacy.h>
#include <winrt/Windows.Devices.Midi2.Transports.Loopback.h>

#include <algorithm>
#include <format>
#include <mutex>
#include <utility>
#include <vector>

namespace
{
    using namespace winrt::Windows::Devices::Midi2;
    using namespace winrt::Windows::Devices::Midi2::Transports::Loopback;
    using midisynth::Fail;
    using midisynth::Result;

    constexpr wchar_t Component[] = L"port";

    // Keeps the multithreaded apartment open until the process ends. Without this, it closes
    // with the calling thread when the host has no MTA thread, and the next use of the MIDI API
    // crashes: objects cached by C++/WinRT or by the MIDI DLL still depend on it.
    void KeepMtaOpen()
    {
        static std::once_flag once;
        std::call_once(once, []
        {
            CO_MTA_USAGE_COOKIE cookie{};
            winrt::check_hresult(CoIncrementMTAUsage(&cookie));
        });
    }

    // Until Windows contains the API, its DLL is installed next to ours. C++/WinRT looks for it by
    // name, and finds it if it is already loaded. Without it, C++/WinRT gives the error.
    void LoadMidiApi()
    {
        static std::once_flag once;
        std::call_once(once, [] { midisynth::LoadFromModuleFolder(L"Windows.Devices.Midi2.dll"); });
    }

    // HRESULT errors become failureCode.
    template <typename Work>
    Result RunWinrt(int failureCode, Work work)
    {
        try
        {
            // The calling thread joined no apartment, so it belongs to the open MTA.
            KeepMtaOpen();
            LoadMidiApi();
            return work();
        }
        catch (const winrt::hresult_error& error)
        {
            return Fail(failureCode, std::format(L"Windows error 0x{:08X}: {}",
                static_cast<uint32_t>(error.code()), std::wstring_view(error.message())));
        }
    }

    std::vector<MidiLoopbackEntry> FindPairs(const std::wstring& gameId, const std::wstring& synthId)
    {
        std::vector<MidiLoopbackEntry> pairs;
        const auto entries = MidiLoopbackManager::GetActiveLoopbackEntries();
        for (uint32_t i = 0; i < entries.Size(); ++i)
        {
            const auto entry = entries.GetAt(i);
            if (midisynth::midi::IsLoopbackEndpoint(entry.EndpointA().EndpointDeviceId(), L'A', gameId)
                && midisynth::midi::IsLoopbackEndpoint(entry.EndpointB().EndpointDeviceId(), L'B', synthId))
            {
                pairs.push_back(entry);
            }
        }
        return pairs;
    }

    class LoopbackListener final : public midisynth::midi::Listener
    {
    public:
        LoopbackListener(MidiSession session, std::shared_ptr<midisynth::midi::MessageParser> parser)
            : m_session(std::move(session)), m_parser(std::move(parser))
        {
        }

        bool Connect(const winrt::hstring& endpointDeviceId)
        {
            m_connection = m_session.CreateEndpointConnection(endpointDeviceId);
            if (!m_connection)
                return false;
            // The handler owns the parser, because it can still be running after its removal.
            m_token = m_connection.MessageReceived(
                [parser = m_parser](const auto&, const MidiMessageReceivedEventArgs& message)
                {
                    uint32_t words[4]{};
                    message.FillWords(words[0], words[1], words[2], words[3]);
                    parser->Push(words);
                });
            return m_connection.Open();
        }

        void Close() override
        {
            const std::lock_guard lock(m_mutex);
            if (!m_session)
                return;
            if (m_connection)
            {
                m_connection.MessageReceived(m_token);
                m_session.DisconnectEndpointConnection(m_connection.ConnectionId());
            }
            m_connection = nullptr;
            m_session.Close();
            m_session = nullptr;

            const auto& count = m_parser->Count();
            const uint64_t lost = count.brokenSysex + count.tooLongSysex;
            midisynth::log::Write(lost > 0 ? SYNTH_LOG_WARNING : SYNTH_LOG_INFO, Component, SYNTH_OK, std::format(
                L"Received: {} short messages, {} SysEx. Dropped: {} incomplete and {} too long SysEx.",
                count.shortMessages.load(), count.sysex.load(), count.brokenSysex.load(), count.tooLongSysex.load()));
        }

    private:
        std::mutex m_mutex;
        MidiSession m_session{ nullptr };
        MidiEndpointConnection m_connection{ nullptr };
        winrt::event_token m_token{};
        std::shared_ptr<midisynth::midi::MessageParser> m_parser;
    };

    Result RemovePair(const MidiLoopbackEntry& pair)
    {
        MidiLoopbackRemovalConfig config{ pair.AssociationId() };
        const auto response = MidiLoopbackManager::RemoveTransientLoopback(config);
        if (response && response.Success())
            return {};
        return Fail(SYNTH_PORT_FAILED, std::format(L"The port pair could not be removed: {}",
            response ? std::wstring_view(response.ErrorMessage()) : std::wstring_view(L"no answer")));
    }
}

namespace midisynth::midi
{
    bool IsLoopbackEndpoint(std::wstring_view deviceId, wchar_t side, std::wstring_view uniqueId)
    {
        const auto lower = [](std::wstring text)
        {
            std::ranges::transform(text, text.begin(), [](wchar_t c)
            {
                return c >= L'A' && c <= L'Z' ? static_cast<wchar_t>(c + (L'a' - L'A')) : c;
            });
            return text;
        };

        // Example: \\?\swd#midisrv#midiu_loop_a_<unique id>#{interface class}
        const std::wstring expected = std::format(L"#midiu_loop_{}_{}#", side, uniqueId);
        return lower(std::wstring(deviceId)).find(lower(expected)) != std::wstring::npos;
    }

    Result LoopbackPorts::CheckAvailable()
    {
        return RunWinrt(SYNTH_MIDI_UNAVAILABLE, []() -> Result
        {
            if (!MidiApi::EnsureServiceAvailable())
                return Fail(SYNTH_MIDI_UNAVAILABLE,
                    L"The Windows MIDI service does not answer, or Windows is in legacy MIDI mode.");
            if (!MidiLoopbackManager::IsTransportAvailable())
                return Fail(SYNTH_MIDI_UNAVAILABLE, L"The MIDI loopback transport is not available.");
            return {};
        });
    }

    Result LoopbackPorts::Open(const PortRequest& request)
    {
        return RunWinrt(SYNTH_PORT_FAILED, [&]() -> Result
        {
            for (const auto& pair : FindPairs(request.gameId, request.synthId))
            {
                if (pair.EndpointA().Name() == request.gameName
                    && pair.EndpointB().Name() == request.synthName
                    && !pair.IsMuted())
                {
                    log::Write(SYNTH_LOG_INFO, Component, SYNTH_OK, L"Reusing the port pair left by an earlier process.");
                    return {};
                }

                log::Write(SYNTH_LOG_INFO, Component, SYNTH_OK, L"Replacing a port pair left by an earlier process.");
                if (Result removed = RemovePair(pair); !removed.Ok())
                    return removed;
            }

            MidiLoopbackEndpointDefinition game{ request.gameName, L"Select this port in the emulator", request.gameId };
            MidiLoopbackEndpointDefinition synth{ request.synthName, L"Used by " PRODUCT_NAME L", do not select", request.synthId };
            game.CreateOnlyUmpEndpoint(false);
            synth.CreateOnlyUmpEndpoint(false);

            const MidiLoopbackCreationConfig config{ game, synth };
            const auto response = MidiLoopbackManager::CreateTransientLoopback(config);
            if (!response || !response.Success())
                return Fail(SYNTH_PORT_FAILED, std::format(L"The port pair could not be created: {}",
                    response ? std::wstring_view(response.ErrorMessage()) : std::wstring_view(L"no answer")));

            log::Write(SYNTH_LOG_INFO, Component, SYNTH_OK, L"Port pair created.");

            // Without this check, a pair whose ids Windows changed could never be removed.
            if (FindPairs(request.gameId, request.synthId).empty())
            {
                if (const auto created = response.CreatedLoopbackEntry())
                    RemovePair(created);
                return Fail(SYNTH_PORT_FAILED, L"The new port pair was not found under its ids.");
            }
            return {};
        });
    }

    Result LoopbackPorts::Listen(const PortRequest& request, std::shared_ptr<MessageSink> sink,
        std::shared_ptr<Listener>& listener)
    {
        return RunWinrt(SYNTH_PORT_FAILED, [&]() -> Result
        {
            const auto pairs = FindPairs(request.gameId, request.synthId);
            const auto session = MidiSession::Create(L"" PRODUCT_NAME);
            if (pairs.empty() || !session)
                return Fail(SYNTH_PORT_FAILED, L"The port cannot be listened to: no pair or no MIDI session.");

            const auto created = std::make_shared<LoopbackListener>(
                session, std::make_shared<MessageParser>(std::move(sink)));
            if (!created->Connect(pairs.front().EndpointB().EndpointDeviceId()))
            {
                created->Close();
                return Fail(SYNTH_PORT_FAILED, L"The port cannot be listened to: the connection did not open.");
            }
            listener = created;
            return {};
        });
    }

    Result LoopbackPorts::FindNumber(const PortRequest& request, std::optional<int>& number)
    {
        return RunWinrt(SYNTH_PORT_FAILED, [&]() -> Result
        {
            const std::vector<int> outputs = FindOutputs(request.gameName);
            number = outputs.empty() ? std::nullopt : std::optional(outputs.front());
            if (outputs.size() < 2)
                return {};

            // Another output has the same name. The service knows which one is ours, but its numbers
            // are wrong when a driver such as CoolSoft MIDIMapper is installed, so they only
            // choose between the outputs that have the right name.
            using namespace winrt::Windows::Devices::Midi2::Enumeration;
            for (const auto& pair : FindPairs(request.gameId, request.synthId))
            {
                const auto ports = Legacy::MidiLegacyPortDeviceInformation::FindAllForAssociatedEndpoint(
                    pair.EndpointA().EndpointDeviceId(), Midi1PortFlow::MidiMessageDestination);
                for (uint32_t i = 0; i < ports.Size(); ++i)
                {
                    const int candidate = static_cast<int>(ports.GetAt(i).Number());
                    if (std::ranges::find(outputs, candidate) != outputs.end())
                    {
                        number = candidate;
                        return {};
                    }
                }
            }
            log::Write(SYNTH_LOG_WARNING, Component, SYNTH_OK,
                std::format(L"{} outputs are named {}. The first one was chosen.", outputs.size(), request.gameName));
            return {};
        });
    }

    Result LoopbackPorts::Remove(const std::wstring& gameId, const std::wstring& synthId)
    {
        return RunWinrt(SYNTH_PORT_FAILED, [&]() -> Result
        {
            Result result;
            for (const auto& pair : FindPairs(gameId, synthId))
            {
                // Windows mutes a loopback when it believes that messages go around in a circle.
                if (pair.IsMuted())
                    log::Write(SYNTH_LOG_WARNING, Component, SYNTH_OK, pair.IsMutedForFeedback()
                        ? L"Windows had muted the port because of a feedback loop."
                        : L"The port was muted.");
                Result removed = RemovePair(pair);
                if (removed.Ok())
                    log::Write(SYNTH_LOG_INFO, Component, SYNTH_OK, L"Port pair removed.");
                else
                    result = std::move(removed);
            }
            return result;
        });
    }
}

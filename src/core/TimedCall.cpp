#include "core/TimedCall.h"

#include "core/Log.h"

#include <exception>
#include <string>
#include <thread>
#include <utility>

namespace
{
    using midisynth::Fail;
    using midisynth::Result;

    constexpr wchar_t Component[] = L"call";

    template <typename Function>
    Result RunSafely(Function function) noexcept
    {
        try
        {
            try
            {
                return function();
            }
            catch (const std::exception& error)
            {
                const std::string what = error.what();
                return Fail(SYNTH_INTERNAL, L"Unexpected error: " + std::wstring(what.begin(), what.end()));
            }
            catch (...)
            {
                return Fail(SYNTH_INTERNAL, L"Unexpected error.");
            }
        }
        catch (...)
        {
            Result result; // no memory left for a message
            result.code = SYNTH_INTERNAL;
            return result;
        }
    }
}

namespace midisynth
{
    void TimedCall::SetTimeoutResult(Result result)
    {
        const std::lock_guard lock(m_mutex);
        m_timeoutResult = std::move(result);
    }

    bool TimedCall::Abandoned() const
    {
        const std::lock_guard lock(m_mutex);
        return m_abandoned;
    }

    Result TimedCalls::Run(std::chrono::milliseconds limit, Work work, std::function<void()> undo)
    {
        if (m_last)
        {
            const std::lock_guard lock(m_last->m_mutex);
            if (!m_last->m_finished)
                return Fail(SYNTH_MIDI_UNAVAILABLE, L"An earlier call is still waiting for an answer from Windows.");
        }

        const auto call = std::make_shared<TimedCall>();
        call->m_deadline = TimedCall::Clock::now() + limit;
        call->m_timeoutResult = Fail(SYNTH_MIDI_UNAVAILABLE, L"The Windows MIDI service did not answer in time.");

        std::thread([call, work = std::move(work), undo = std::move(undo)]() noexcept
        {
            Result result = RunSafely([&] { return work(*call); });
            {
                const std::lock_guard lock(call->m_mutex);
                if (!call->m_abandoned)
                {
                    call->m_result = std::move(result);
                    call->m_answered = true;
                    call->m_finished = true;
                    call->m_changed.notify_all();
                    return;
                }
            }

            log::Write(SYNTH_LOG_WARNING, Component, result.code, L"A blocked call ended after its time limit.");
            if (result.Ok() && undo)
                RunSafely([&]() -> Result { undo(); return {}; });
            const std::lock_guard lock(call->m_mutex);
            call->m_finished = true;
        }).detach();
        m_last = call;

        std::unique_lock lock(call->m_mutex);
        if (call->m_changed.wait_until(lock, call->m_deadline, [&] { return call->m_answered; }))
            return std::move(call->m_result);
        call->m_abandoned = true;
        return call->m_timeoutResult;
    }
}

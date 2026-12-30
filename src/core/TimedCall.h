#pragma once

#include "core/Result.h"

#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>

namespace midisynth
{
    // One call that may never return, seen from the thread that runs it.
    class TimedCall
    {
    public:
        using Clock = std::chrono::steady_clock;

        // What the caller gets if the time runs out from now on.
        void SetTimeoutResult(Result result);

        // True once the caller has stopped waiting.
        bool Abandoned() const;

        Clock::time_point Deadline() const { return m_deadline; }

    private:
        friend class TimedCalls;

        mutable std::mutex m_mutex; // protects everything below except m_deadline
        std::condition_variable m_changed;
        Clock::time_point m_deadline;
        Result m_result;
        Result m_timeoutResult;
        bool m_answered = false;  // m_result is ready for the caller
        bool m_abandoned = false; // the caller left before that
        bool m_finished = false;  // the thread has nothing left to do
    };

    // Runs calls with a time limit, one at a time, each on a new thread. Windows cannot safely
    // cancel a blocked call, so after the limit its thread is left behind until the call returns.
    // The functions must therefore own everything they use.
    // Not thread-safe: the owner calls Run from one thread at a time.
    class TimedCalls
    {
    public:
        using Work = std::function<Result(TimedCall&)>;

        // If work succeeds after the caller has left, undo runs on the same thread.
        // Fails at once with SYNTH_MIDI_UNAVAILABLE while an earlier call is still blocked.
        Result Run(std::chrono::milliseconds limit, Work work, std::function<void()> undo = {});

    private:
        std::shared_ptr<TimedCall> m_last;
    };
}

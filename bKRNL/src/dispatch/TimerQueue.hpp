#pragma once

#include "dispatch/DPCQueue.hpp"
#include "dispatch/Dispatcher.hpp"
#include "time/Clock.hpp"

#include <bjit/guest/Memory.hpp>

#include <condition_variable>
#include <cstdint>
#include <map>
#include <thread>
#include <unordered_map>

namespace bkrnl
{
    /// The kernel's timers (KTIMER in title memory).
    ///
    /// One host thread sleeps until the earliest due time, then signals the timer, satisfies
    /// its waiters and queues its DPC.
    ///
    /// @note Timer state is guarded by the dispatcher lock, since expiring a timer is a
    ///       dispatcher operation.
    class TimerQueue
    {
    public:
        /// Starts the timer thread, with no timer set.
        ///
        /// @param kernelDispatcher The dispatcher, whose lock guards the timers and which
        ///        satisfies their waiters.
        /// @param dpcQueue Where due timers queue their DPCs.
        TimerQueue(Dispatcher& kernelDispatcher, DPCQueue& dpcQueue);
        TimerQueue(const TimerQueue&) = delete;
        TimerQueue& operator=(const TimerQueue&) = delete;
        /// Stops the timer thread and waits for it; set timers never fire.
        ~TimerQueue();

        /// Sets a timer, as KeSetTimerEx does, clearing its signal state.
        ///
        /// @param timer The KTIMER's guest address.
        /// @param dueTime When it is first due, as NT due times are; see clock::DeadlineFor.
        /// @param period The interval it repeats at, in milliseconds, or 0 or less for once.
        /// @param dpc The KDPC to queue each time it is due, or 0.
        /// @return Whether the timer was already set.
        bool Set(bjit::guest::Address timer, std::int64_t dueTime, std::int32_t period, bjit::guest::Address dpc);

        /// Cancels a timer, as KeCancelTimer does.
        ///
        /// @param timer The KTIMER's guest address.
        /// @return Whether the timer was set.
        bool Cancel(bjit::guest::Address timer);

    private:
        /// The set timers by due time, earliest first.
        using Queue = std::multimap<clock::Deadline, bjit::guest::Address>;

        /// A set timer's state on the host.
        struct Timer
        {
            std::int32_t Period;      ///< The interval it repeats at, in milliseconds, or 0 or less for once.
            bjit::guest::Address DPC; ///< The KDPC it queues, or 0.
            Queue::iterator Position; ///< Its entry in the queue.
        };

        /// The timer thread: fires timers as they fall due until @p stop is requested.
        ///
        /// @param stop Requested by the destructor.
        void Run(std::stop_token stop);

        /// Unsets a timer, with the dispatcher lock held.
        ///
        /// @param timer The KTIMER's guest address.
        /// @return Whether it was set.
        bool RemoveLocked(bjit::guest::Address timer);

        Dispatcher& dispatcher;                                 ///< Its lock guards the timers; it satisfies their waiters.
        DPCQueue& dpcs;                                         ///< Where due timers' DPCs go.
        Queue queue;                                            ///< The set timers by due time.
        std::unordered_map<bjit::guest::Address, Timer> timers; ///< The set timers by guest address.
        std::condition_variable_any changed;                    ///< Notified when a timer is set, so that the thread looks again.
        std::jthread thread;                                    ///< The timer thread, "Kernel Timers".
    };
}

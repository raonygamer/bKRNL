#pragma once

#include "dispatch/DPCQueue.hpp"
#include "dispatch/Dispatcher.hpp"
#include "time/Clock.hpp"

#include <bjit/Memory.hpp>

#include <condition_variable>
#include <cstdint>
#include <map>
#include <thread>
#include <unordered_map>

namespace bkrnl
{
    // The kernel's timers (KTIMER in title memory). One host thread sleeps until the earliest
    // due time, then signals the timer, satisfies its waiters and queues its DPC. Timer state
    // is guarded by the dispatcher lock, since expiring a timer is a dispatcher operation.
    class TimerQueue
    {
    public:
        TimerQueue(Dispatcher& dispatcher, DPCQueue& dpcs);
        TimerQueue(const TimerQueue&) = delete;
        TimerQueue& operator=(const TimerQueue&) = delete;
        ~TimerQueue();

        // KeSetTimerEx: dueTime as NT due times are, period in milliseconds. Returns whether
        // the timer was already set.
        bool set(bjit::Address timer, std::int64_t dueTime, std::int32_t period, bjit::Address dpc);
        // KeCancelTimer: returns whether the timer was set.
        bool cancel(bjit::Address timer);

    private:
        using Queue = std::multimap<clock::Deadline, bjit::Address>;

        struct Timer
        {
            std::int32_t Period;
            bjit::Address DPC;
            Queue::iterator Position;
        };

        void run(std::stop_token stop);
        bool removeLocked(bjit::Address timer);

        Dispatcher& m_Dispatcher;
        DPCQueue& m_DPCs;
        Queue m_Queue;
        std::unordered_map<bjit::Address, Timer> m_Timers;
        std::condition_variable_any m_Changed;
        std::jthread m_Thread;
    };
}

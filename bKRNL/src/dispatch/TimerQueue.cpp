#include "dispatch/TimerQueue.hpp"

#include "dispatch/DispatcherLayout.hpp"
#include "host/ThreadName.hpp"

#include <cstddef>

namespace bkrnl
{
    TimerQueue::TimerQueue(Dispatcher& dispatcher, DPCQueue& dpcs) :
        m_Dispatcher(dispatcher),
        m_DPCs(dpcs),
        m_Thread([this](std::stop_token stop)
    {
        host::nameThisThread("Kernel Timers");
        run(stop);
    })
    {
    }

    TimerQueue::~TimerQueue()
    {
        m_Thread.request_stop();
        m_Thread.join();
    }

    bool TimerQueue::removeLocked(bjit::guest::Address timer)
    {
        const auto it = m_Timers.find(timer);
        if (it == m_Timers.end())
        {
            return false;
        }
        m_Queue.erase(it->second.Position);
        m_Timers.erase(it);
        bjit::guest::Store<std::uint8_t>(layout::insertedOf(timer), 0);
        return true;
    }

    bool TimerQueue::set(bjit::guest::Address timer, std::int64_t dueTime, std::int32_t period, bjit::guest::Address dpc)
    {
        const clock::Deadline due = clock::deadlineFor(dueTime);
        bool wasSet;
        {
            std::scoped_lock lock(m_Dispatcher.lock());
            wasSet = removeLocked(timer);
            // Setting a timer clears its signal state.
            bjit::guest::Store<std::int32_t>(layout::signalStateOf(timer), 0);
            bjit::guest::Store<std::uint8_t>(layout::insertedOf(timer), 1);
            bjit::guest::Store(timer + static_cast<bjit::guest::Address>(offsetof(layout::KTIMER, DueTime)), static_cast<std::uint64_t>(dueTime));
            bjit::guest::Store(timer + static_cast<bjit::guest::Address>(offsetof(layout::KTIMER, Dpc)), dpc);
            bjit::guest::Store(timer + static_cast<bjit::guest::Address>(offsetof(layout::KTIMER, Period)), period);
            const auto position = m_Queue.emplace(due, timer);
            m_Timers.emplace(timer, Timer{ period, dpc, position });
        }
        m_Changed.notify_one();
        return wasSet;
    }

    bool TimerQueue::cancel(bjit::guest::Address timer)
    {
        std::scoped_lock lock(m_Dispatcher.lock());
        return removeLocked(timer);
    }

    void TimerQueue::run(std::stop_token stop)
    {
        std::unique_lock lock(m_Dispatcher.lock());
        while (!stop.stop_requested())
        {
            if (m_Queue.empty())
            {
                m_Changed.wait(lock, stop, [this]
                {
                    return !m_Queue.empty();
                });
                continue;
            }
            const clock::Deadline due = m_Queue.begin()->first;
            if (std::chrono::steady_clock::now() < due)
            {
                // Wakes early when a sooner timer is set, then looks again.
                m_Changed.wait_until(lock, stop, due, [this, due]
                {
                    return m_Queue.empty() || m_Queue.begin()->first < due;
                });
                continue;
            }
            const bjit::guest::Address timer = m_Queue.begin()->second;
            Timer& entry = m_Timers.at(timer);
            m_Queue.erase(m_Queue.begin());
            bjit::guest::Store<std::int32_t>(layout::signalStateOf(timer), 1);
            m_Dispatcher.satisfyWaiters(timer);
            const bjit::guest::Address dpc = entry.DPC;
            if (entry.Period > 0)
            {
                entry.Position = m_Queue.emplace(due + std::chrono::milliseconds(entry.Period), timer);
            }
            else
            {
                m_Timers.erase(timer);
                bjit::guest::Store<std::uint8_t>(layout::insertedOf(timer), 0);
            }
            if (dpc != 0)
            {
                const auto now = static_cast<std::uint64_t>(clock::systemTime());
                m_DPCs.insert(dpc, static_cast<std::uint32_t>(now), static_cast<std::uint32_t>(now >> 32));
            }
        }
    }
}

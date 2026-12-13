#include "dispatch/TimerQueue.hpp"

#include "dispatch/DispatcherLayout.hpp"
#include "host/ThreadName.hpp"

#include <cstddef>

namespace bkrnl
{
    TimerQueue::TimerQueue(Dispatcher& kernelDispatcher, DPCQueue& dpcQueue) :
        dispatcher(kernelDispatcher),
        dpcs(dpcQueue),
        thread([this](std::stop_token stop)
    {
        host::NameThisThread("Kernel Timers");
        Run(stop);
    })
    {
    }

    TimerQueue::~TimerQueue()
    {
        thread.request_stop();
        thread.join();
    }

    bool TimerQueue::RemoveLocked(bjit::guest::Address timer)
    {
        const auto it = timers.find(timer);
        if (it == timers.end())
        {
            return false;
        }
        queue.erase(it->second.Position);
        timers.erase(it);
        bjit::guest::Store<std::uint8_t>(layout::InsertedOf(timer), 0);
        return true;
    }

    bool TimerQueue::Set(bjit::guest::Address timer, std::int64_t dueTime, std::int32_t period, bjit::guest::Address dpc)
    {
        const clock::Deadline due = clock::DeadlineFor(dueTime);
        bool wasSet;
        {
            std::scoped_lock lock(dispatcher.Lock());
            wasSet = RemoveLocked(timer);
            // Setting a timer clears its signal state.
            bjit::guest::Store<std::int32_t>(layout::SignalStateOf(timer), 0);
            bjit::guest::Store<std::uint8_t>(layout::InsertedOf(timer), 1);
            bjit::guest::Store(timer + static_cast<bjit::guest::Address>(offsetof(layout::KTIMER, DueTime)), static_cast<std::uint64_t>(dueTime));
            bjit::guest::Store(timer + static_cast<bjit::guest::Address>(offsetof(layout::KTIMER, Dpc)), dpc);
            bjit::guest::Store(timer + static_cast<bjit::guest::Address>(offsetof(layout::KTIMER, Period)), period);
            const auto position = queue.emplace(due, timer);
            timers.emplace(timer, Timer{ period, dpc, position });
        }
        changed.notify_one();
        return wasSet;
    }

    bool TimerQueue::Cancel(bjit::guest::Address timer)
    {
        std::scoped_lock lock(dispatcher.Lock());
        return RemoveLocked(timer);
    }

    void TimerQueue::Run(std::stop_token stop)
    {
        std::unique_lock lock(dispatcher.Lock());
        while (!stop.stop_requested())
        {
            if (queue.empty())
            {
                changed.wait(lock, stop, [this]
                {
                    return !queue.empty();
                });
                continue;
            }
            const clock::Deadline due = queue.begin()->first;
            if (std::chrono::steady_clock::now() < due)
            {
                // Wakes early when a sooner timer is set, then looks again.
                changed.wait_until(lock, stop, due, [this, due]
                {
                    return queue.empty() || queue.begin()->first < due;
                });
                continue;
            }
            const bjit::guest::Address timer = queue.begin()->second;
            Timer& entry = timers.at(timer);
            queue.erase(queue.begin());
            bjit::guest::Store<std::int32_t>(layout::SignalStateOf(timer), 1);
            dispatcher.SatisfyWaiters(timer);
            const bjit::guest::Address dpc = entry.DPC;
            if (entry.Period > 0)
            {
                entry.Position = queue.emplace(due + std::chrono::milliseconds(entry.Period), timer);
            }
            else
            {
                timers.erase(timer);
                bjit::guest::Store<std::uint8_t>(layout::InsertedOf(timer), 0);
            }
            if (dpc != 0)
            {
                const auto now = static_cast<std::uint64_t>(clock::GetSystemTime());
                dpcs.Insert(dpc, static_cast<std::uint32_t>(now), static_cast<std::uint32_t>(now >> 32));
            }
        }
    }
}

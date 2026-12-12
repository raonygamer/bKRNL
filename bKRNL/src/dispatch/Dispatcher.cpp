#include "dispatch/Dispatcher.hpp"

#include "Status.hpp"
#include "dispatch/DispatcherLayout.hpp"

#include <array>
#include <cstddef>

namespace bkrnl
{
    namespace
    {
        using layout::DispatcherType;

        DispatcherType typeOf(bjit::guest::Address object)
        {
            return static_cast<DispatcherType>(bjit::guest::Load<std::uint8_t>(object));
        }

        std::int32_t signalState(bjit::guest::Address object)
        {
            return bjit::guest::Load<std::int32_t>(layout::signalStateOf(object));
        }

        void setSignalState(bjit::guest::Address object, std::int32_t state)
        {
            bjit::guest::Store(layout::signalStateOf(object), state);
        }

        bjit::guest::Address ownerOf(bjit::guest::Address mutant)
        {
            return bjit::guest::Load<bjit::guest::Address>(mutant + static_cast<bjit::guest::Address>(offsetof(layout::KMUTANT, OwnerThread)));
        }
    }

    bool Dispatcher::isSignaled(bjit::guest::Address object, const WaitState& waiter) const
    {
        if (typeOf(object) == DispatcherType::Mutant)
        {
            return signalState(object) > 0 || ownerOf(object) == waiter.Thread;
        }
        return signalState(object) > 0;
    }

    std::uint32_t Dispatcher::acquire(bjit::guest::Address object, WaitState& waiter)
    {
        switch (typeOf(object))
        {
        case DispatcherType::SynchronizationEvent:
        case DispatcherType::SynchronizationTimer:
            setSignalState(object, 0);
            return 0;
        case DispatcherType::Semaphore:
            setSignalState(object, signalState(object) - 1);
            return 0;
        case DispatcherType::Mutant: {
            setSignalState(object, signalState(object) - 1);
            bjit::guest::Store(object + static_cast<bjit::guest::Address>(offsetof(layout::KMUTANT, OwnerThread)), waiter.Thread);
            const auto abandoned = object + static_cast<bjit::guest::Address>(offsetof(layout::KMUTANT, Abandoned));
            if (bjit::guest::Load<std::uint8_t>(abandoned) != 0)
            {
                bjit::guest::Store<std::uint8_t>(abandoned, 0);
                return status::Abandoned;
            }
            return 0;
        }
        default:
            // Notification objects stay signaled.
            return 0;
        }
    }

    std::optional<std::uint32_t> Dispatcher::trySatisfy(std::span<const bjit::guest::Address> objects, bool waitAll, WaitState& waiter)
    {
        if (!waitAll)
        {
            for (std::uint32_t i = 0; i < objects.size(); i++)
            {
                if (isSignaled(objects[i], waiter))
                {
                    return i | acquire(objects[i], waiter);
                }
            }
            return std::nullopt;
        }
        for (const bjit::guest::Address object : objects)
        {
            if (!isSignaled(object, waiter))
            {
                return std::nullopt;
            }
        }
        std::uint32_t abandoned = 0;
        for (const bjit::guest::Address object : objects)
        {
            abandoned |= acquire(object, waiter);
        }
        return status::Wait0 | abandoned;
    }

    void Dispatcher::link(WaitBlock& block)
    {
        WaiterList& list = m_Waiters[block.Object];
        block.Previous = list.Tail;
        block.Next = nullptr;
        (list.Tail ? list.Tail->Next : list.Head) = &block;
        list.Tail = &block;
        block.Linked = true;
    }

    void Dispatcher::unlink(WaitBlock& block)
    {
        if (!block.Linked)
        {
            return;
        }
        WaiterList& list = m_Waiters[block.Object];
        (block.Previous ? block.Previous->Next : list.Head) = block.Next;
        (block.Next ? block.Next->Previous : list.Tail) = block.Previous;
        block.Linked = false;
    }

    void Dispatcher::complete(WaitState& waiter, std::uint32_t result)
    {
        for (std::uint32_t i = 0; i < waiter.BlockCount; i++)
        {
            unlink(waiter.Blocks[i]);
        }
        waiter.Result = result;
        waiter.Wake.notify_one();
    }

    void Dispatcher::satisfyWaiters(bjit::guest::Address object)
    {
        const auto list = m_Waiters.find(object);
        if (list == m_Waiters.end())
        {
            return;
        }
        WaitBlock* block = list->second.Head;
        while (block && isSignaled(object, *block->Waiter))
        {
            WaitBlock* const next = block->Next;
            WaitState& waiter = *block->Waiter;
            if (!waiter.WaitAll)
            {
                complete(waiter, block->Index | acquire(object, waiter));
            }
            else
            {
                bool all = true;
                for (std::uint32_t i = 0; i < waiter.BlockCount && all; i++)
                {
                    all = isSignaled(waiter.Blocks[i].Object, waiter);
                }
                if (all)
                {
                    std::uint32_t abandoned = 0;
                    for (std::uint32_t i = 0; i < waiter.BlockCount; i++)
                    {
                        abandoned |= acquire(waiter.Blocks[i].Object, waiter);
                    }
                    complete(waiter, status::Wait0 | abandoned);
                }
            }
            block = next;
        }
    }

    std::uint32_t Dispatcher::runAPCs(WaitState& waiter, bjit::guest::CallFrame& frame, std::unique_lock<std::mutex>& lock)
    {
        while (!waiter.APCs.empty())
        {
            const UserAPC apc = waiter.APCs.front();
            waiter.APCs.pop_front();
            lock.unlock();
            const bjit::guest::CallResult result = frame.Call(apc.Routine, apc.Arguments);
            lock.lock();
            if (result.Status != bjit::guest::CallStatus::Returned)
            {
                break;
            }
        }
        return status::UserAPC;
    }

    std::uint32_t Dispatcher::wait(WaitState& waiter, std::span<const bjit::guest::Address> objects, bool waitAll, std::optional<clock::Deadline> deadline, bjit::guest::CallFrame* frame)
    {
        if (objects.size() > MaximumWaitObjects)
        {
            return status::InvalidParameter;
        }
        std::array<WaitBlock, MaximumWaitObjects> blocks;
        std::unique_lock lock(m_Lock);
        for (;;)
        {
            if (frame && !waiter.APCs.empty())
            {
                return runAPCs(waiter, *frame, lock);
            }
            if (const auto satisfied = trySatisfy(objects, waitAll, waiter))
            {
                return *satisfied;
            }
            if (m_Recompiler.IsStopRequested())
            {
                return status::Alerted;
            }
            if (deadline && std::chrono::steady_clock::now() >= *deadline)
            {
                return status::Timeout;
            }

            for (std::uint32_t i = 0; i < objects.size(); i++)
            {
                blocks[i] = WaitBlock{ &waiter, objects[i], i, nullptr, nullptr, false };
                link(blocks[i]);
            }
            waiter.Blocks = blocks.data();
            waiter.BlockCount = static_cast<std::uint32_t>(objects.size());
            waiter.WaitAll = waitAll;
            waiter.Alertable = frame != nullptr;
            waiter.Result.reset();
            waiter.Waiting = true;
            waiter.PreviousWaiting = nullptr;
            waiter.NextWaiting = m_Waiting;
            if (m_Waiting)
            {
                m_Waiting->PreviousWaiting = &waiter;
            }
            m_Waiting = &waiter;

            const auto woken = [&]
            {
                return waiter.Result || (waiter.Alertable && !waiter.APCs.empty()) || m_Recompiler.IsStopRequested();
            };
            if (deadline)
            {
                waiter.Wake.wait_until(lock, *deadline, woken);
            }
            else
            {
                waiter.Wake.wait(lock, woken);
            }

            (waiter.PreviousWaiting ? waiter.PreviousWaiting->NextWaiting : m_Waiting) = waiter.NextWaiting;
            if (waiter.NextWaiting)
            {
                waiter.NextWaiting->PreviousWaiting = waiter.PreviousWaiting;
            }
            waiter.Waiting = false;
            for (std::uint32_t i = 0; i < waiter.BlockCount; i++)
            {
                unlink(blocks[i]);
            }
            waiter.Blocks = nullptr;
            waiter.BlockCount = 0;
            if (waiter.Result)
            {
                return *waiter.Result;
            }
            // Woken for an APC, the stop or the deadline: the next pass decides which.
        }
    }

    std::uint32_t Dispatcher::delay(WaitState& waiter, clock::Deadline deadline, bjit::guest::CallFrame* frame)
    {
        const std::uint32_t result = wait(waiter, {}, false, deadline, frame);
        return result == status::Timeout ? status::Success : result;
    }

    std::int32_t Dispatcher::setEvent(bjit::guest::Address event)
    {
        std::scoped_lock lock(m_Lock);
        const std::int32_t previous = signalState(event);
        if (previous == 0)
        {
            setSignalState(event, 1);
            satisfyWaiters(event);
        }
        return previous;
    }

    std::int32_t Dispatcher::resetEvent(bjit::guest::Address event)
    {
        std::scoped_lock lock(m_Lock);
        const std::int32_t previous = signalState(event);
        setSignalState(event, 0);
        return previous;
    }

    std::uint32_t Dispatcher::releaseSemaphore(bjit::guest::Address semaphore, std::int32_t count, std::int32_t& previous)
    {
        std::scoped_lock lock(m_Lock);
        previous = signalState(semaphore);
        const auto limit = bjit::guest::Load<std::int32_t>(semaphore + static_cast<bjit::guest::Address>(offsetof(layout::KSEMAPHORE, Limit)));
        if (count <= 0 || previous > limit - count)
        {
            return status::SemaphoreLimitExceeded;
        }
        setSignalState(semaphore, previous + count);
        satisfyWaiters(semaphore);
        return status::Success;
    }

    void Dispatcher::signal(bjit::guest::Address object, std::int32_t state)
    {
        std::scoped_lock lock(m_Lock);
        setSignalState(object, state);
        satisfyWaiters(object);
    }

    void Dispatcher::queueUserAPC(WaitState& waiter, const UserAPC& apc)
    {
        std::scoped_lock lock(m_Lock);
        waiter.APCs.push_back(apc);
        if (waiter.Waiting && waiter.Alertable)
        {
            waiter.Wake.notify_one();
        }
    }

    void Dispatcher::wakeAll()
    {
        std::scoped_lock lock(m_Lock);
        for (WaitState* waiter = m_Waiting; waiter; waiter = waiter->NextWaiting)
        {
            waiter->Wake.notify_one();
        }
    }
}

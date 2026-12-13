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

        /// Reads a dispatcher object's type from its header.
        ///
        /// @param object The object's guest address.
        /// @return Its DispatcherHeader::Type.
        DispatcherType TypeOf(bjit::guest::Address object)
        {
            return static_cast<DispatcherType>(bjit::guest::Load<std::uint8_t>(object));
        }

        /// Reads a dispatcher object's signal state.
        ///
        /// @param object The object's guest address.
        /// @return Its DispatcherHeader::SignalState.
        std::int32_t SignalState(bjit::guest::Address object)
        {
            return bjit::guest::Load<std::int32_t>(layout::SignalStateOf(object));
        }

        /// Writes a dispatcher object's signal state.
        ///
        /// @param object The object's guest address.
        /// @param state The new DispatcherHeader::SignalState.
        void SetSignalState(bjit::guest::Address object, std::int32_t state)
        {
            bjit::guest::Store(layout::SignalStateOf(object), state);
        }

        /// Reads a mutant's owner.
        ///
        /// @param mutant The KMUTANT's guest address.
        /// @return The owning thread's ETHREAD, or 0 where it has none.
        bjit::guest::Address OwnerOf(bjit::guest::Address mutant)
        {
            return bjit::guest::Load<bjit::guest::Address>(mutant + static_cast<bjit::guest::Address>(offsetof(layout::KMUTANT, OwnerThread)));
        }
    }

    bool Dispatcher::IsSignaled(bjit::guest::Address object, const WaitState& waiter) const
    {
        if (TypeOf(object) == DispatcherType::Mutant)
        {
            return SignalState(object) > 0 || OwnerOf(object) == waiter.Thread;
        }
        return SignalState(object) > 0;
    }

    std::uint32_t Dispatcher::Acquire(bjit::guest::Address object, WaitState& waiter)
    {
        switch (TypeOf(object))
        {
        case DispatcherType::SynchronizationEvent:
        case DispatcherType::SynchronizationTimer:
            SetSignalState(object, 0);
            return 0;
        case DispatcherType::Semaphore:
            SetSignalState(object, SignalState(object) - 1);
            return 0;
        case DispatcherType::Mutant: {
            SetSignalState(object, SignalState(object) - 1);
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

    std::optional<std::uint32_t> Dispatcher::TrySatisfy(std::span<const bjit::guest::Address> objects, bool waitAll, WaitState& waiter)
    {
        if (!waitAll)
        {
            for (std::uint32_t i = 0; i < objects.size(); i++)
            {
                if (IsSignaled(objects[i], waiter))
                {
                    return i | Acquire(objects[i], waiter);
                }
            }
            return std::nullopt;
        }
        for (const bjit::guest::Address object : objects)
        {
            if (!IsSignaled(object, waiter))
            {
                return std::nullopt;
            }
        }
        std::uint32_t abandoned = 0;
        for (const bjit::guest::Address object : objects)
        {
            abandoned |= Acquire(object, waiter);
        }
        return status::Wait0 | abandoned;
    }

    void Dispatcher::Link(WaitBlock& block)
    {
        WaiterList& list = waiters[block.Object];
        block.Previous = list.Tail;
        block.Next = nullptr;
        (list.Tail ? list.Tail->Next : list.Head) = &block;
        list.Tail = &block;
        block.Linked = true;
    }

    void Dispatcher::Unlink(WaitBlock& block)
    {
        if (!block.Linked)
        {
            return;
        }
        WaiterList& list = waiters[block.Object];
        (block.Previous ? block.Previous->Next : list.Head) = block.Next;
        (block.Next ? block.Next->Previous : list.Tail) = block.Previous;
        block.Linked = false;
    }

    void Dispatcher::Complete(WaitState& waiter, std::uint32_t result)
    {
        for (std::uint32_t i = 0; i < waiter.BlockCount; i++)
        {
            Unlink(waiter.Blocks[i]);
        }
        waiter.Result = result;
        waiter.Wake.notify_one();
    }

    void Dispatcher::SatisfyWaiters(bjit::guest::Address object)
    {
        const auto list = waiters.find(object);
        if (list == waiters.end())
        {
            return;
        }
        WaitBlock* block = list->second.Head;
        while (block && IsSignaled(object, *block->Waiter))
        {
            WaitBlock* const next = block->Next;
            WaitState& waiter = *block->Waiter;
            if (!waiter.WaitAll)
            {
                Complete(waiter, block->Index | Acquire(object, waiter));
            }
            else
            {
                bool all = true;
                for (std::uint32_t i = 0; i < waiter.BlockCount && all; i++)
                {
                    all = IsSignaled(waiter.Blocks[i].Object, waiter);
                }
                if (all)
                {
                    std::uint32_t abandoned = 0;
                    for (std::uint32_t i = 0; i < waiter.BlockCount; i++)
                    {
                        abandoned |= Acquire(waiter.Blocks[i].Object, waiter);
                    }
                    Complete(waiter, status::Wait0 | abandoned);
                }
            }
            block = next;
        }
    }

    std::uint32_t Dispatcher::RunAPCs(WaitState& waiter, bjit::guest::CallFrame& frame, std::unique_lock<std::mutex>& guard)
    {
        while (!waiter.APCs.empty())
        {
            const UserAPC apc = waiter.APCs.front();
            waiter.APCs.pop_front();
            guard.unlock();
            const bjit::guest::CallResult result = frame.Call(apc.Routine, apc.Arguments);
            guard.lock();
            if (result.Status != bjit::guest::CallStatus::Returned)
            {
                break;
            }
        }
        return status::UserAPC;
    }

    std::uint32_t Dispatcher::Wait(WaitState& waiter, std::span<const bjit::guest::Address> objects, bool waitAll, std::optional<clock::Deadline> deadline, bjit::guest::CallFrame* frame)
    {
        if (objects.size() > MaximumWaitObjects)
        {
            return status::InvalidParameter;
        }
        std::array<WaitBlock, MaximumWaitObjects> blocks;
        std::unique_lock guard(lock);
        for (;;)
        {
            if (frame && !waiter.APCs.empty())
            {
                return RunAPCs(waiter, *frame, guard);
            }
            if (const auto satisfied = TrySatisfy(objects, waitAll, waiter))
            {
                return *satisfied;
            }
            if (machine.IsStopRequested())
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
                Link(blocks[i]);
            }
            waiter.Blocks = blocks.data();
            waiter.BlockCount = static_cast<std::uint32_t>(objects.size());
            waiter.WaitAll = waitAll;
            waiter.Alertable = frame != nullptr;
            waiter.Result.reset();
            waiter.Waiting = true;
            waiter.PreviousWaiting = nullptr;
            waiter.NextWaiting = waiting;
            if (waiting)
            {
                waiting->PreviousWaiting = &waiter;
            }
            waiting = &waiter;

            const auto woken = [&]
            {
                return waiter.Result || (waiter.Alertable && !waiter.APCs.empty()) || machine.IsStopRequested();
            };
            if (deadline)
            {
                waiter.Wake.wait_until(guard, *deadline, woken);
            }
            else
            {
                waiter.Wake.wait(guard, woken);
            }

            (waiter.PreviousWaiting ? waiter.PreviousWaiting->NextWaiting : waiting) = waiter.NextWaiting;
            if (waiter.NextWaiting)
            {
                waiter.NextWaiting->PreviousWaiting = waiter.PreviousWaiting;
            }
            waiter.Waiting = false;
            for (std::uint32_t i = 0; i < waiter.BlockCount; i++)
            {
                Unlink(blocks[i]);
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

    std::uint32_t Dispatcher::Delay(WaitState& waiter, clock::Deadline deadline, bjit::guest::CallFrame* frame)
    {
        const std::uint32_t result = Wait(waiter, {}, false, deadline, frame);
        return result == status::Timeout ? status::Success : result;
    }

    std::int32_t Dispatcher::SetEvent(bjit::guest::Address event)
    {
        std::scoped_lock guard(lock);
        const std::int32_t previous = SignalState(event);
        if (previous == 0)
        {
            SetSignalState(event, 1);
            SatisfyWaiters(event);
        }
        return previous;
    }

    std::int32_t Dispatcher::ResetEvent(bjit::guest::Address event)
    {
        std::scoped_lock guard(lock);
        const std::int32_t previous = SignalState(event);
        SetSignalState(event, 0);
        return previous;
    }

    std::uint32_t Dispatcher::ReleaseSemaphore(bjit::guest::Address semaphore, std::int32_t count, std::int32_t& previous)
    {
        std::scoped_lock guard(lock);
        previous = SignalState(semaphore);
        const auto limit = bjit::guest::Load<std::int32_t>(semaphore + static_cast<bjit::guest::Address>(offsetof(layout::KSEMAPHORE, Limit)));
        if (count <= 0 || previous > limit - count)
        {
            return status::SemaphoreLimitExceeded;
        }
        SetSignalState(semaphore, previous + count);
        SatisfyWaiters(semaphore);
        return status::Success;
    }

    void Dispatcher::Signal(bjit::guest::Address object, std::int32_t state)
    {
        std::scoped_lock guard(lock);
        SetSignalState(object, state);
        SatisfyWaiters(object);
    }

    void Dispatcher::QueueUserAPC(WaitState& waiter, const UserAPC& apc)
    {
        std::scoped_lock guard(lock);
        waiter.APCs.push_back(apc);
        if (waiter.Waiting && waiter.Alertable)
        {
            waiter.Wake.notify_one();
        }
    }

    void Dispatcher::WakeAll()
    {
        std::scoped_lock guard(lock);
        for (WaitState* waiter = waiting; waiter; waiter = waiter->NextWaiting)
        {
            waiter->Wake.notify_one();
        }
    }
}

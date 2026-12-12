#pragma once

#include "dispatch/WaitState.hpp"
#include "time/Clock.hpp"

#include <bjit/guest/HostCall.hpp>
#include <bjit/guest/Machine.hpp>

#include <cstdint>
#include <mutex>
#include <optional>
#include <span>
#include <unordered_map>

namespace bkrnl
{
    // The kernel's dispatcher: waiting on, and signalling, the dispatcher objects in title
    // memory. One lock guards all dispatcher state, as on the Xbox. A waiting thread links
    // a wait block per object into that object's waiter list and sleeps on its own condition
    // variable; signalling an object hands it to the waiters it satisfies, in order, and
    // wakes only those. Thread-safe.
    class Dispatcher
    {
    public:
        static constexpr std::uint32_t MaximumWaitObjects = 64;

        explicit Dispatcher(bjit::guest::Machine& recompiler) noexcept :
            m_Recompiler(recompiler)
        {
        }

        // Waits as KeWaitForMultipleObjects does and returns its NTSTATUS. When frame is
        // given the wait is alertable, and runs queued user APCs on that frame.
        std::uint32_t wait(WaitState& waiter, std::span<const bjit::guest::Address> objects, bool waitAll, std::optional<clock::Deadline> deadline, bjit::guest::CallFrame* frame);

        // KeDelayExecutionThread: STATUS_SUCCESS when the interval passes.
        std::uint32_t delay(WaitState& waiter, clock::Deadline deadline, bjit::guest::CallFrame* frame);

        // Event operations; they return the previous signal state.
        std::int32_t setEvent(bjit::guest::Address event);
        std::int32_t resetEvent(bjit::guest::Address event);
        std::uint32_t releaseSemaphore(bjit::guest::Address semaphore, std::int32_t count, std::int32_t& previous);

        // Sets an object's signal state and satisfies its waiters, for thread exit.
        void signal(bjit::guest::Address object, std::int32_t state);

        void queueUserAPC(WaitState& waiter, const UserAPC& apc);

        // Wakes every waiting thread, so that it sees the title stopping.
        void wakeAll();

        // For the timer queue, which updates timers under the dispatcher lock.
        std::mutex& lock() noexcept
        {
            return m_Lock;
        }

        // Satisfies the waiters an object can satisfy now. Call with the lock held.
        void satisfyWaiters(bjit::guest::Address object);

    private:
        struct WaiterList
        {
            WaitBlock* Head = nullptr;
            WaitBlock* Tail = nullptr;
        };

        bool isSignaled(bjit::guest::Address object, const WaitState& waiter) const;
        // Consumes the object for the waiter, as its type requires. Returns the status bit
        // for an abandoned mutant.
        std::uint32_t acquire(bjit::guest::Address object, WaitState& waiter);
        std::optional<std::uint32_t> trySatisfy(std::span<const bjit::guest::Address> objects, bool waitAll, WaitState& waiter);
        void link(WaitBlock& block);
        void unlink(WaitBlock& block);
        void complete(WaitState& waiter, std::uint32_t result);
        std::uint32_t runAPCs(WaitState& waiter, bjit::guest::CallFrame& frame, std::unique_lock<std::mutex>& lock);

        bjit::guest::Machine& m_Recompiler;
        std::mutex m_Lock;
        // Entries stay once created, so that waiting on an object again does not allocate.
        std::unordered_map<bjit::guest::Address, WaiterList> m_Waiters;
        WaitState* m_Waiting = nullptr;
    };
}

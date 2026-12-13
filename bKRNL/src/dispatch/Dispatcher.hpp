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
    /// The kernel's dispatcher: waiting on, and signalling, the dispatcher objects in title
    /// memory.
    ///
    /// One lock guards all dispatcher state, as on the Xbox. A waiting thread links a wait
    /// block per object into that object's waiter list and sleeps on its own condition
    /// variable; signalling an object hands it to the waiters it satisfies, in order, and wakes
    /// only those.
    ///
    /// @note Thread-safe.
    class Dispatcher
    {
    public:
        /// The most objects one wait may name, MAXIMUM_WAIT_OBJECTS.
        static constexpr std::uint32_t MaximumWaitObjects = 64;

        /// Makes a dispatcher with no waiters.
        ///
        /// @param guestMachine The machine whose stop requests end waits.
        explicit Dispatcher(bjit::guest::Machine& guestMachine) noexcept :
            machine(guestMachine)
        {
        }

        /// Waits as KeWaitForMultipleObjects does.
        ///
        /// @param waiter The waiting thread's state.
        /// @param objects The dispatcher objects, at most MaximumWaitObjects; none waits for
        ///        the deadline alone.
        /// @param waitAll Whether the wait needs every object at once, rather than any.
        /// @param deadline When the wait times out, or nothing to wait without a limit.
        /// @param frame The waiting thread's call frame, which makes the wait alertable and
        ///        runs queued user APCs on it; null for a wait that is not.
        /// @return The NTSTATUS: STATUS_WAIT_0 plus the index of the object that satisfied a
        ///         wait-any, or STATUS_WAIT_0 for a wait-all, with the abandoned bit where it
        ///         acquired an abandoned mutant; STATUS_USER_APC once queued APCs ran;
        ///         STATUS_TIMEOUT; STATUS_ALERTED when the title is stopping; or
        ///         STATUS_INVALID_PARAMETER for too many objects.
        std::uint32_t Wait(WaitState& waiter, std::span<const bjit::guest::Address> objects, bool waitAll, std::optional<clock::Deadline> deadline, bjit::guest::CallFrame* frame);

        /// Sleeps until a deadline, as KeDelayExecutionThread does.
        ///
        /// @param waiter The sleeping thread's state.
        /// @param deadline When it wakes.
        /// @param frame The thread's call frame for an alertable delay, else null; see Wait.
        /// @return STATUS_SUCCESS when the deadline passes, else what Wait returns for an
        ///         APC or the stop.
        std::uint32_t Delay(WaitState& waiter, clock::Deadline deadline, bjit::guest::CallFrame* frame);

        /// Sets an event and satisfies its waiters, as KeSetEvent does.
        ///
        /// @param event The KEVENT's guest address.
        /// @return Its previous signal state.
        std::int32_t SetEvent(bjit::guest::Address event);

        /// Resets an event, as KeResetEvent does.
        ///
        /// @param event The KEVENT's guest address.
        /// @return Its previous signal state.
        std::int32_t ResetEvent(bjit::guest::Address event);

        /// Adds to a semaphore's count and satisfies its waiters, as KeReleaseSemaphore does.
        ///
        /// @param semaphore The KSEMAPHORE's guest address.
        /// @param count What to add.
        /// @param previous Set to the count before.
        /// @return STATUS_SUCCESS, or STATUS_SEMAPHORE_LIMIT_EXCEEDED, which changes nothing,
        ///         where @p count is not positive or would take the count past the limit.
        std::uint32_t ReleaseSemaphore(bjit::guest::Address semaphore, std::int32_t count, std::int32_t& previous);

        /// Sets an object's signal state and satisfies its waiters, for thread exit.
        ///
        /// @param object The dispatcher object's guest address.
        /// @param state The signal state to set.
        void Signal(bjit::guest::Address object, std::int32_t state);

        /// Queues a user APC for a thread, waking it where it waits alertably.
        ///
        /// @param waiter The thread's state.
        /// @param apc The APC.
        void QueueUserAPC(WaitState& waiter, const UserAPC& apc);

        /// Wakes every waiting thread, so that it sees the title stopping.
        void WakeAll();

        /// @return The dispatcher lock, for the timer queue, which updates timers under it.
        std::mutex& Lock() noexcept
        {
            return lock;
        }

        /// Satisfies the waiters an object can satisfy now, in the order they began waiting,
        /// and wakes them.
        ///
        /// @param object The dispatcher object's guest address.
        /// @note Call with the lock held.
        void SatisfyWaiters(bjit::guest::Address object);

    private:
        /// The waiters on one object, in the order they began waiting.
        struct WaiterList
        {
            WaitBlock* Head = nullptr; ///< The first waiter, or null.
            WaitBlock* Tail = nullptr; ///< The last waiter, or null.
        };

        /// Tells whether an object would satisfy a thread's wait now.
        ///
        /// @param object The dispatcher object's guest address.
        /// @param waiter The thread; a mutant it owns is signaled for it.
        /// @return Whether the object is signaled for @p waiter.
        bool IsSignaled(bjit::guest::Address object, const WaitState& waiter) const;

        /// Consumes the object for the waiter, as its type requires: resets a synchronization
        /// event or timer, decrements a semaphore, takes a mutant.
        ///
        /// @param object The signaled dispatcher object's guest address.
        /// @param waiter The thread it satisfies.
        /// @return STATUS_ABANDONED's bit for an abandoned mutant, else 0.
        std::uint32_t Acquire(bjit::guest::Address object, WaitState& waiter);

        /// Satisfies a wait at once where its objects allow, acquiring them.
        ///
        /// @param objects The objects waited on.
        /// @param waitAll Whether the wait needs every object.
        /// @param waiter The waiting thread.
        /// @return The wait's NTSTATUS, as Wait returns it, or nothing where it must block.
        std::optional<std::uint32_t> TrySatisfy(std::span<const bjit::guest::Address> objects, bool waitAll, WaitState& waiter);

        /// Appends a wait block to its object's waiter list.
        ///
        /// @param block The block, which stays linked until Unlink.
        void Link(WaitBlock& block);

        /// Takes a wait block out of its object's waiter list; does nothing where it is not in it.
        ///
        /// @param block The block.
        void Unlink(WaitBlock& block);

        /// Ends a thread's wait with a result: unlinks its blocks and wakes it.
        ///
        /// @param waiter The thread.
        /// @param result The wait's NTSTATUS.
        void Complete(WaitState& waiter, std::uint32_t result);

        /// Runs a thread's queued user APCs on its frame, with the lock released around each
        /// call; stops at an APC that does not return.
        ///
        /// @param waiter The thread.
        /// @param frame Its call frame.
        /// @param guard The held dispatcher lock.
        /// @return STATUS_USER_APC.
        std::uint32_t RunAPCs(WaitState& waiter, bjit::guest::CallFrame& frame, std::unique_lock<std::mutex>& guard);

        bjit::guest::Machine& machine;                                ///< The machine whose stop requests end waits.
        std::mutex lock;                                              ///< The dispatcher lock, which guards every WaitState and dispatcher object.
        std::unordered_map<bjit::guest::Address, WaiterList> waiters; ///< Each object's waiters; entries stay once created, so that waiting on an object again does not allocate.
        WaitState* waiting = nullptr;                                 ///< The waiting threads, most recent first.
    };
}

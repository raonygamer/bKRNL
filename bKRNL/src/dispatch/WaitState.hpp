#pragma once

#include <bjit/guest/Memory.hpp>

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <optional>

namespace bkrnl
{
    struct WaitState;

    /// One object a thread waits on, linked into that object's list of waiters.
    ///
    /// @note Wait blocks live on the waiting thread's host stack for the duration of the wait.
    struct WaitBlock
    {
        WaitState* Waiter;           ///< The waiting thread.
        bjit::guest::Address Object; ///< The dispatcher object waited on.
        std::uint32_t Index;         ///< The object's index in the wait, which a wait-any reports.
        WaitBlock* Previous;         ///< The previous waiter on the object, or null.
        WaitBlock* Next;             ///< The next waiter on the object, or null.
        bool Linked;                 ///< Whether the block is in the object's list.
    };

    /// A user-mode APC: an IO completion routine, run in the thread's next alertable wait.
    struct UserAPC
    {
        bjit::guest::Address Routine; ///< The guest routine, a stdcall of three arguments.
        std::uint32_t Arguments[3];   ///< Its arguments, first first.
    };

    /// A thread's state in the dispatcher.
    ///
    /// @note Every field is guarded by the dispatcher lock.
    struct WaitState
    {
        bjit::guest::Address Thread = 0;      ///< The thread's ETHREAD, which owns the mutants it acquires.
        std::condition_variable Wake;         ///< Notified when the wait is satisfied, an APC is queued or the title stops.
        WaitBlock* Blocks = nullptr;          ///< The current wait's blocks, or null when not waiting.
        std::uint32_t BlockCount = 0;         ///< How many Blocks the current wait has.
        bool WaitAll = false;                 ///< Whether the current wait needs every object, rather than any.
        bool Alertable = false;               ///< Whether queued user APCs end the current wait.
        bool Waiting = false;                 ///< Whether the thread is waiting.
        std::optional<std::uint32_t> Result;  ///< The wait's NTSTATUS, set by the thread that satisfied the wait.
        std::deque<UserAPC> APCs;             ///< The user APCs queued for the thread, oldest first.
        WaitState* PreviousWaiting = nullptr; ///< The previous thread in the dispatcher's list of waiting threads.
        WaitState* NextWaiting = nullptr;     ///< The next thread in the dispatcher's list of waiting threads.
    };
}

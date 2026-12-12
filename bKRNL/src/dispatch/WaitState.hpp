#pragma once

#include <bjit/guest/Memory.hpp>

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <optional>

namespace bkrnl
{
    struct WaitState;

    // One object a thread waits on, linked into that object's list of waiters. Wait blocks
    // live on the waiting thread's host stack for the duration of the wait.
    struct WaitBlock
    {
        WaitState* Waiter;
        bjit::guest::Address Object;
        std::uint32_t Index;
        WaitBlock* Previous;
        WaitBlock* Next;
        bool Linked;
    };

    // A user-mode APC: an IO completion routine, run in the thread's next alertable wait.
    struct UserAPC
    {
        bjit::guest::Address Routine;
        std::uint32_t Arguments[3];
    };

    // A thread's state in the dispatcher. Every field is guarded by the dispatcher lock.
    struct WaitState
    {
        // The thread's ETHREAD, which owns the mutants it acquires.
        bjit::guest::Address Thread = 0;
        std::condition_variable Wake;
        WaitBlock* Blocks = nullptr;
        std::uint32_t BlockCount = 0;
        bool WaitAll = false;
        bool Alertable = false;
        bool Waiting = false;
        // Set by the thread that satisfied the wait.
        std::optional<std::uint32_t> Result;
        std::deque<UserAPC> APCs;
        // The dispatcher's list of waiting threads.
        WaitState* PreviousWaiting = nullptr;
        WaitState* NextWaiting = nullptr;
    };
}

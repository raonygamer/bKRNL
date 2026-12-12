#pragma once

#include <bjit/guest/Memory.hpp>

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>

namespace bkrnl
{
    // Deferred procedure calls (KDPC in title memory) waiting for the kernel's DPC thread.
    // A DPC is queued once until it runs, as its Inserted field records. Thread-safe; never
    // calls into the dispatcher, so it may be used with the dispatcher lock held.
    class DPCQueue
    {
    public:
        // A DPC taken from the queue, with its fields as they were when it was taken.
        struct Entry
        {
            bjit::guest::Address Routine;
            bjit::guest::Address DPC;
            std::uint32_t Context;
            std::uint32_t Argument1;
            std::uint32_t Argument2;
        };

        // KeInsertQueueDpc: false when the DPC is already queued.
        bool insert(bjit::guest::Address dpc, std::uint32_t argument1, std::uint32_t argument2);
        // KeRemoveQueueDpc: false when the DPC was not queued.
        bool remove(bjit::guest::Address dpc);

        // Blocks for the next DPC, marking it no longer queued; nothing once stopped.
        std::optional<Entry> next();
        void stop();

    private:
        std::mutex m_Mutex;
        std::condition_variable m_Queued;
        std::deque<bjit::guest::Address> m_Queue;
        bool m_Stopped = false;
    };
}

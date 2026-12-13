#pragma once

#include <bjit/guest/Memory.hpp>

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>

namespace bkrnl
{
    /// Deferred procedure calls (KDPC in title memory) waiting for the kernel's DPC thread.
    ///
    /// A DPC is queued once until it runs, as its Inserted field records.
    ///
    /// @note Thread-safe. It never calls into the dispatcher, so it may be used with the
    ///       dispatcher lock held.
    class DPCQueue
    {
    public:
        /// A DPC taken from the queue, with its fields as they were when it was taken.
        struct Entry
        {
            bjit::guest::Address Routine; ///< The DPC's DeferredRoutine.
            bjit::guest::Address DPC;     ///< The KDPC's guest address.
            std::uint32_t Context;        ///< The DPC's DeferredContext.
            std::uint32_t Argument1;      ///< The DPC's SystemArgument1.
            std::uint32_t Argument2;      ///< The DPC's SystemArgument2.
        };

        /// Queues a DPC, as KeInsertQueueDpc does, storing its arguments in it.
        ///
        /// @param dpc The KDPC's guest address.
        /// @param argument1 Its SystemArgument1.
        /// @param argument2 Its SystemArgument2.
        /// @return Whether it was queued: false when it is already, which leaves it unchanged.
        bool Insert(bjit::guest::Address dpc, std::uint32_t argument1, std::uint32_t argument2);

        /// Takes a DPC off the queue unrun, as KeRemoveQueueDpc does.
        ///
        /// @param dpc The KDPC's guest address.
        /// @return Whether it was queued.
        bool Remove(bjit::guest::Address dpc);

        /// Blocks for the next DPC and takes it, marking it no longer queued.
        ///
        /// @return The DPC, or nothing once stopped.
        std::optional<Entry> Next();

        /// Stops the queue: Next returns nothing from now on, to every thread waiting in it.
        void Stop();

    private:
        std::mutex mutex;                       ///< Guards queue, stopped and the queued DPCs' Inserted fields.
        std::condition_variable queued;         ///< Notified when a DPC is queued or the queue stops.
        std::deque<bjit::guest::Address> queue; ///< The queued KDPCs, oldest first.
        bool stopped = false;                   ///< Whether Stop was called.
    };
}

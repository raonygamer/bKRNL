#pragma once

#include "threads/ThreadLayout.hpp"

#include <cstddef>
#include <cstdint>

/// @file
/// Dispatcher objects as the Xbox lays them out in title memory. Titles initialize some of
/// them inline, without calling the kernel, so the kernel recognizes objects by the type in
/// their header.

namespace bkrnl::layout
{
    /// The DispatcherHeader::Type values: what a waitable object is, and so how a wait on it
    /// is satisfied.
    enum class DispatcherType : std::uint8_t
    {
        NotificationEvent = 0,    ///< An event that stays signaled until reset, releasing every waiter.
        SynchronizationEvent = 1, ///< An event that a satisfied wait resets, releasing one waiter.
        Mutant = 2,               ///< A mutant (mutex), which its owner may acquire again.
        Process = 3,              ///< A process.
        Queue = 4,                ///< A queue.
        Semaphore = 5,            ///< A semaphore, which each satisfied wait decrements.
        Thread = 6,               ///< A thread, signaled when it ends.
        NotificationTimer = 8,    ///< A timer that stays signaled once due, releasing every waiter.
        SynchronizationTimer = 9, ///< A timer that a satisfied wait resets, releasing one waiter.
    };

    /// KEVENT: an event, all header.
    struct KEVENT
    {
        DispatcherHeader Header; ///< Its SignalState is 1 while set.
    };

    /// KSEMAPHORE: a semaphore, whose count is its header's SignalState.
    ///
    /// @note 0x14 bytes, Limit after the header.
    struct KSEMAPHORE
    {
        DispatcherHeader Header; ///< Its SignalState is the count.
        std::int32_t Limit;      ///< The highest count a release may reach.
    };

    static_assert(sizeof(KSEMAPHORE) == 0x14);

    /// KMUTANT: a mutant, which the thread that acquires it owns.
    ///
    /// @note OwnerThread at 0x18, and 0x20 bytes in all.
    struct KMUTANT
    {
        DispatcherHeader Header;   ///< Its SignalState is 1 while free, and below 1 while owned.
        ListEntry MutantListEntry; ///< The link in the owner's list of mutants, which the kernel does not keep.
        Address OwnerThread;       ///< The ETHREAD of the thread that owns it.
        std::uint8_t Abandoned;    ///< Whether its owner ended holding it; the next acquisition reports it and clears it.
        std::uint8_t Padding1D[3]; ///< Padding to the structure's size.
    };

    static_assert(offsetof(KMUTANT, OwnerThread) == 0x18);
    static_assert(sizeof(KMUTANT) == 0x20);

    /// KTIMER: a timer, which TimerQueue signals when due.
    ///
    /// @note DueTime at 0x10, Dpc at 0x20, and 0x28 bytes in all.
    struct KTIMER
    {
        DispatcherHeader Header;  ///< Its Inserted is 1 while the timer is set.
        std::uint64_t DueTime;    ///< The due time it was last set with, as KeSetTimerEx took it.
        ListEntry TimerListEntry; ///< The link in the guest's timer list, which the kernel does not keep.
        Address Dpc;              ///< The KDPC queued when it is due, or 0.
        std::int32_t Period;      ///< The interval it repeats at, in milliseconds, or 0 for once.
    };

    static_assert(offsetof(KTIMER, DueTime) == 0x10);
    static_assert(offsetof(KTIMER, Dpc) == 0x20);
    static_assert(sizeof(KTIMER) == 0x28);

    /// The KDPC::Type of a DPC object.
    constexpr std::int16_t DpcObjectType = 0x13;

    /// KDPC: a deferred procedure call, which DPCQueue runs on its thread.
    ///
    /// @note DeferredRoutine at 0x0C, and 0x1C bytes in all.
    struct KDPC
    {
        std::int16_t Type;       ///< DpcObjectType.
        std::uint8_t Inserted;   ///< 1 while it is queued.
        std::uint8_t Padding3;   ///< Padding.
        ListEntry DpcListEntry;  ///< The link in the guest's DPC queue, which the kernel does not keep.
        Address DeferredRoutine; ///< The routine to call, with the DPC, the context and both arguments.
        Address DeferredContext; ///< The context the routine is called with.
        Address SystemArgument1; ///< The first argument the DPC was queued with.
        Address SystemArgument2; ///< The second argument the DPC was queued with.
    };

    static_assert(offsetof(KDPC, DeferredRoutine) == 0x0C);
    static_assert(sizeof(KDPC) == 0x1C);

    /// Finds a dispatcher object's SignalState, which the kernel updates in place.
    ///
    /// @param object The object's guest address.
    /// @return The field's guest address.
    constexpr Address SignalStateOf(Address object) noexcept
    {
        return object + static_cast<Address>(offsetof(DispatcherHeader, SignalState));
    }

    /// Finds a dispatcher object's Inserted, which the kernel updates in place.
    ///
    /// @param object The object's guest address.
    /// @return The field's guest address.
    constexpr Address InsertedOf(Address object) noexcept
    {
        return object + static_cast<Address>(offsetof(DispatcherHeader, Inserted));
    }
}

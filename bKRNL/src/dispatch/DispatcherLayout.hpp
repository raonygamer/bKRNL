#pragma once

#include "threads/ThreadLayout.hpp"

#include <cstddef>
#include <cstdint>

// Dispatcher objects as the Xbox lays them out in title memory. Titles initialize some of
// them inline, without calling the kernel, so the kernel recognizes objects by the type in
// their header.
namespace bkrnl::layout
{
    enum class DispatcherType : std::uint8_t
    {
        NotificationEvent = 0,
        SynchronizationEvent = 1,
        Mutant = 2,
        Process = 3,
        Queue = 4,
        Semaphore = 5,
        Thread = 6,
        NotificationTimer = 8,
        SynchronizationTimer = 9,
    };

    struct KEVENT
    {
        DispatcherHeader Header;
    };

    struct KSEMAPHORE
    {
        DispatcherHeader Header;
        std::int32_t Limit;
    };

    static_assert(sizeof(KSEMAPHORE) == 0x14);

    struct KMUTANT
    {
        DispatcherHeader Header;
        ListEntry MutantListEntry;
        Address OwnerThread;
        std::uint8_t Abandoned;
        std::uint8_t Padding1D[3];
    };

    static_assert(offsetof(KMUTANT, OwnerThread) == 0x18);
    static_assert(sizeof(KMUTANT) == 0x20);

    struct KTIMER
    {
        DispatcherHeader Header;
        std::uint64_t DueTime;
        ListEntry TimerListEntry;
        Address Dpc;
        std::int32_t Period;
    };

    static_assert(offsetof(KTIMER, DueTime) == 0x10);
    static_assert(offsetof(KTIMER, Dpc) == 0x20);
    static_assert(sizeof(KTIMER) == 0x28);

    constexpr std::int16_t DpcObjectType = 0x13;

    struct KDPC
    {
        std::int16_t Type;
        std::uint8_t Inserted;
        std::uint8_t Padding3;
        ListEntry DpcListEntry;
        Address DeferredRoutine;
        Address DeferredContext;
        Address SystemArgument1;
        Address SystemArgument2;
    };

    static_assert(offsetof(KDPC, DeferredRoutine) == 0x0C);
    static_assert(sizeof(KDPC) == 0x1C);

    // Field addresses, for the fields the kernel updates in place.
    constexpr Address signalStateOf(Address object) noexcept
    {
        return object + static_cast<Address>(offsetof(DispatcherHeader, SignalState));
    }

    constexpr Address insertedOf(Address object) noexcept
    {
        return object + static_cast<Address>(offsetof(DispatcherHeader, Inserted));
    }
}

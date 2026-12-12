#pragma once

#include <bjit/guest/Memory.hpp>

#include <cstddef>
#include <cstdint>

// The Xbox kernel's per-thread structures, as titles read them. Layouts follow the public
// xboxkrnl headers (Cxbx-Reloaded) and the offsets XDK code uses: FS points at the KPCR,
// whose KPRCB holds the current thread, whose TlsData XDK code reads at 0x28.
namespace bkrnl::layout
{
    using bjit::guest::Address;

    struct ListEntry
    {
        Address Flink;
        Address Blink;
    };

    struct DispatcherHeader
    {
        std::uint8_t Type;
        std::uint8_t Absolute;
        std::uint8_t Size;
        std::uint8_t Inserted;
        std::int32_t SignalState;
        ListEntry WaitListHead;
    };

    static_assert(sizeof(DispatcherHeader) == 0x10);

    constexpr std::uint8_t ThreadObjectType = 6;

    struct KTHREAD
    {
        DispatcherHeader Header;
        ListEntry MutantListHead;
        std::uint32_t KernelTime;
        Address StackBase;
        Address StackLimit;
        Address KernelStack;
        Address TlsData;
        std::uint8_t State;
        // The rest, from Alerted to the end, is not modelled yet.
        std::uint8_t Unknown2D[0x110 - 0x2D];
    };

    static_assert(offsetof(KTHREAD, StackBase) == 0x1C);
    static_assert(offsetof(KTHREAD, TlsData) == 0x28);
    static_assert(sizeof(KTHREAD) == 0x110);

    struct ETHREAD
    {
        KTHREAD Tcb;
        std::uint64_t CreateTime;
        std::uint64_t ExitTime;
        std::uint32_t ExitStatus;
        ListEntry ReaperListEntry;
        std::uint32_t UniqueThread;
        Address StartAddress;
        ListEntry IrpList;
    };

    static_assert(offsetof(ETHREAD, ExitStatus) == 0x120);
    static_assert(offsetof(ETHREAD, UniqueThread) == 0x12C);
    static_assert(offsetof(ETHREAD, IrpList) == 0x134);
    static_assert(sizeof(ETHREAD) == 0x140);

    struct NT_TIB
    {
        Address ExceptionList;
        Address StackBase;
        Address StackLimit;
        Address SubSystemTib;
        Address FiberData;
        Address ArbitraryUserPointer;
        Address Self;
    };

    struct KPCR
    {
        NT_TIB NtTib;
        Address SelfPcr;
        Address Prcb;
        std::uint8_t Irql;
        std::uint8_t Padding25[3];
        // KPRCB, of which only the first field is modelled.
        Address CurrentThread;
    };

    static_assert(offsetof(KPCR, SelfPcr) == 0x1C);
    static_assert(offsetof(KPCR, Prcb) == 0x20);
    static_assert(offsetof(KPCR, CurrentThread) == 0x28);

    constexpr Address EndOfExceptionList = 0xFFFFFFFF;
}

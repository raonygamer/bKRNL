#pragma once

#include <bjit/guest/Memory.hpp>

#include <cstddef>
#include <cstdint>

/// @file
/// The Xbox kernel's per-thread structures, as titles read them: FS points at the KPCR, whose
/// KPRCB holds the current thread, whose TlsData XDK code reads at 0x28.

/// The Xbox kernel's structures as titles lay them out in guest memory.
///
/// Titles read and write these directly, without calling the kernel, so the kernel keeps them
/// at the offsets titles expect. Layouts follow the public xboxkrnl headers (Cxbx-Reloaded) and
/// the offsets XDK code uses; the static_asserts after each structure pin the offsets the kernel
/// or titles rely on. Field names are the kernel's own.
namespace bkrnl::layout
{
    using bjit::guest::Address;

    /// LIST_ENTRY: a link in a doubly linked list of guest structures.
    struct ListEntry
    {
        Address Flink; ///< The next entry, or the list head.
        Address Blink; ///< The previous entry, or the list head.
    };

    /// DISPATCHER_HEADER: the header every waitable kernel object starts with.
    ///
    /// @see DispatcherType for the values of Type.
    struct DispatcherHeader
    {
        std::uint8_t Type;        ///< What object it heads, a DispatcherType value.
        std::uint8_t Absolute;    ///< For a timer, whether its due time is absolute; the kernel leaves it 0.
        std::uint8_t Size;        ///< The object's size in 32-bit words.
        std::uint8_t Inserted;    ///< For a timer, whether it is set; 0 otherwise.
        std::int32_t SignalState; ///< Above 0 while signaled: a semaphore's count, or 1 less a mutant's acquisitions.
        ListEntry WaitListHead;   ///< The guest's list of waiters; the kernel keeps its own in Dispatcher instead.
    };

    static_assert(sizeof(DispatcherHeader) == 0x10);

    /// The DispatcherHeader::Type of a thread object, DispatcherType::Thread.
    constexpr std::uint8_t ThreadObjectType = 6;

    /// KTHREAD: the kernel's part of a thread object, at the start of its ETHREAD.
    ///
    /// @note XDK code reads the current thread's TlsData at 0x28 and its StackBase at 0x1C; the
    ///       structure is 0x110 bytes, so that ETHREAD's fields follow at their own offsets.
    struct KTHREAD
    {
        DispatcherHeader Header;              ///< Signaled once the thread ends.
        ListEntry MutantListHead;             ///< The guest's list of mutants the thread owns, which the kernel does not keep.
        std::uint32_t KernelTime;             ///< The time the thread spent in the kernel, which the kernel does not keep.
        Address StackBase;                    ///< The top of the thread's stack.
        Address StackLimit;                   ///< The lowest address of the thread's stack.
        Address KernelStack;                  ///< The thread's saved kernel stack pointer, which the kernel does not keep.
        Address TlsData;                      ///< The thread's TLS block, which XDK code reads at 0x28.
        std::uint8_t State;                   ///< The thread's scheduling state, which the kernel does not keep.
        std::uint8_t Unknown2D[0x110 - 0x2D]; ///< The rest, from Alerted to the end, which is not modelled yet.
    };

    static_assert(offsetof(KTHREAD, StackBase) == 0x1C);
    static_assert(offsetof(KTHREAD, TlsData) == 0x28);
    static_assert(sizeof(KTHREAD) == 0x110);

    /// ETHREAD: a thread object as the executive sees it, the one a thread handle names.
    ///
    /// @note Offsets: ExitStatus at 0x120, UniqueThread (the thread ID) at 0x12C, IrpList at
    ///       0x134, and 0x140 bytes in all.
    struct ETHREAD
    {
        KTHREAD Tcb;                ///< The kernel's part.
        std::uint64_t CreateTime;   ///< When the thread was created, which the kernel does not keep.
        std::uint64_t ExitTime;     ///< When the thread ended, which the kernel does not keep.
        std::uint32_t ExitStatus;   ///< The status the thread ended with.
        ListEntry ReaperListEntry;  ///< The link in the kernel's list of threads to reap, which the kernel does not keep.
        std::uint32_t UniqueThread; ///< The thread's ID.
        Address StartAddress;       ///< The routine the thread starts in.
        ListEntry IrpList;          ///< The thread's pending IO requests, which the kernel does not keep.
    };

    static_assert(offsetof(ETHREAD, ExitStatus) == 0x120);
    static_assert(offsetof(ETHREAD, UniqueThread) == 0x12C);
    static_assert(offsetof(ETHREAD, IrpList) == 0x134);
    static_assert(sizeof(ETHREAD) == 0x140);

    /// NT_TIB: the thread information block at the start of the KPCR, at FS:0.
    struct NT_TIB
    {
        Address ExceptionList;        ///< The innermost SEH registration, or EndOfExceptionList.
        Address StackBase;            ///< The top of the current thread's stack.
        Address StackLimit;           ///< The lowest address of the current thread's stack.
        Address SubSystemTib;         ///< Not used; left 0.
        Address FiberData;            ///< The current fiber's data; the kernel leaves it 0.
        Address ArbitraryUserPointer; ///< A pointer the title may keep for itself; the kernel leaves it 0.
        Address Self;                 ///< The NT_TIB's own address.
    };

    /// KPCR: the processor control region FS points at, one per guest thread here.
    ///
    /// @note Offsets: SelfPcr at 0x1C, Prcb at 0x20 and the KPRCB's CurrentThread at 0x28,
    ///       which XDK code reads as FS:[0x28] to find the current KTHREAD.
    struct KPCR
    {
        NT_TIB NtTib;              ///< The thread information block.
        Address SelfPcr;           ///< The KPCR's own address.
        Address Prcb;              ///< The address of the KPRCB, which follows at CurrentThread.
        std::uint8_t Irql;         ///< The current IRQL.
        std::uint8_t Padding25[3]; ///< Padding up to the KPRCB.
        Address CurrentThread;     ///< The KPRCB's first field, the current KTHREAD; the rest of the KPRCB is not modelled.
    };

    static_assert(offsetof(KPCR, SelfPcr) == 0x1C);
    static_assert(offsetof(KPCR, Prcb) == 0x20);
    static_assert(offsetof(KPCR, CurrentThread) == 0x28);

    /// The NT_TIB::ExceptionList value that ends the chain of SEH registrations.
    constexpr Address EndOfExceptionList = 0xFFFFFFFF;
}

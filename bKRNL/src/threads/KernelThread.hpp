#pragma once

#include "dispatch/WaitState.hpp"
#include "memory/MemoryRegion.hpp"
#include "objects/KernelObject.hpp"

#include <bjit/Error.hpp>
#include <bjit/guest/Execution.hpp>

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>

namespace bkrnl
{
    /// What a thread is created with.
    struct ThreadParameters
    {
        std::uint32_t StackSize;     ///< Bytes of stack, rounded up to whole pages.
        std::uint32_t TLSSize;       ///< Bytes of thread-local storage at the top of the stack, which the title fills.
        std::uint32_t ExtensionSize; ///< Bytes the title keeps after the ETHREAD.
        std::uint32_t UniqueID;      ///< The thread's ID, from ThreadManager::NextUniqueID.
        bool System;                 ///< Whether it is the kernel's own, such as the DPC thread, which does not keep the title running.
    };

    /// A title thread: its processor control region, ETHREAD and stack in system memory, and
    /// its state in the kernel.
    ///
    /// The memory goes back when the last reference does.
    ///
    /// @note The control area holds the KPCR first and the ETHREAD, with the title's
    ///       extension, from ETHREADOffset (0x400) on; the stack follows, with the TLS at its
    ///       top, where XDK code expects it relative to StackBase.
    class KernelThread final : public KernelObject, public std::enable_shared_from_this<KernelThread>
    {
    public:
        /// Creates a thread's structures in system memory: its KPCR, ETHREAD and stack.
        ///
        /// @param system Where they go, which must outlive the thread.
        /// @param parameters What the thread is created with.
        /// @return The thread, not yet started, or OutOfMemory where @p system is exhausted.
        static bjit::Result<std::shared_ptr<KernelThread>> Create(MemoryRegion& system, const ThreadParameters& parameters);

        /// Gives the thread's memory back.
        ~KernelThread() override;

        /// Lays out a stdcall to a routine on the thread's empty stack, and records the
        /// routine as the ETHREAD's StartAddress.
        ///
        /// @param routine The guest routine.
        /// @param arguments Its arguments, first first.
        /// @param returnAddress Where the routine returns to.
        /// @return Where the thread starts: the routine, its stack pointer and its FS base.
        bjit::guest::ThreadStart PrepareCall(bjit::guest::Address routine, std::span<const std::uint32_t> arguments, bjit::guest::Address returnAddress) const;

        /// Stores the status the thread ends with in its ETHREAD.
        ///
        /// @param status The exit status.
        void SetExitStatus(std::uint32_t status) noexcept;

        /// @return The guest address of the thread's ETHREAD, its object body.
        bjit::guest::Address GetETHREAD() const noexcept
        {
            return GetBody();
        }

        /// @return The guest address of the thread's KPCR, its FS base.
        bjit::guest::Address GetKPCR() const noexcept
        {
            return kpcr;
        }

        /// @return The guest address of the thread's TLS data, at the top of its stack.
        bjit::guest::Address GetTLSData() const noexcept
        {
            return tlsData;
        }

        /// @return The thread's ID.
        std::uint32_t GetUniqueID() const noexcept
        {
            return uniqueID;
        }

        /// @return Whether it is the kernel's own thread, which does not keep the title running.
        bool IsSystem() const noexcept
        {
            return system;
        }

        /// @return The thread's IRQL, from its KPCR.
        std::uint8_t GetIRQL() const noexcept;

        /// Stores the thread's IRQL in its KPCR.
        ///
        /// @param irql The new IRQL.
        void SetIRQL(std::uint8_t irql) noexcept;

        /// The thread's state in the dispatcher, guarded by the dispatcher lock.
        WaitState Wait;

        /// The bJIT thread, once started. This and the fields after it up to BasePriority
        /// are guarded by the thread manager's lock.
        std::optional<bjit::guest::ThreadID> HostID;
        std::int32_t SuspendCount = 0;                        ///< How many suspensions are pending, guarded by the thread manager's lock.
        std::optional<bjit::guest::ThreadStart> PendingStart; ///< Where the thread starts, while it waits to be resumed for the first time.
        std::int32_t BasePriority = 0;                        ///< The increment KeSetBasePriorityThread sets; recorded only, since the host schedules.

        bool HoldsDispatchLevel = false; ///< Whether the thread holds the dispatch level lock; only the thread itself uses it.

    private:
        /// Makes a thread with no memory yet; Create lays it out.
        ///
        /// @param systemMemory Where its memory goes.
        explicit KernelThread(MemoryRegion& systemMemory) noexcept :
            KernelObject(ObjectType::Thread, 0),
            systemRegion(systemMemory)
        {
        }

        MemoryRegion& systemRegion;       ///< Where the thread's memory comes from and goes back to.
        bjit::guest::Address region = 0;  ///< The start of the thread's memory, its control area.
        std::uint32_t regionPages = 0;    ///< The pages of the thread's memory.
        bjit::guest::Address kpcr = 0;    ///< The guest address of the thread's KPCR.
        bjit::guest::Address tlsData = 0; ///< The guest address of the thread's TLS data.
        std::uint32_t uniqueID = 0;       ///< The thread's ID.
        bool system = false;              ///< Whether it is the kernel's own thread.
    };
}

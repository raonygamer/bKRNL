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
    struct ThreadParameters
    {
        std::uint32_t StackSize;
        // Bytes of thread-local storage at the top of the stack, which the title fills.
        std::uint32_t TLSSize;
        // Bytes the title keeps after the ETHREAD.
        std::uint32_t ExtensionSize;
        std::uint32_t UniqueID;
        // Kernel threads, such as the DPC thread, do not keep the title running.
        bool System;
    };

    // A title thread: its processor control region, ETHREAD and stack in system memory, and
    // its state in the kernel. The memory goes back when the last reference does.
    class KernelThread final : public KernelObject, public std::enable_shared_from_this<KernelThread>
    {
    public:
        static bjit::Result<std::shared_ptr<KernelThread>> create(MemoryRegion& system, const ThreadParameters& parameters);
        ~KernelThread() override;

        // Lays out a stdcall to routine on the thread's empty stack, returning to
        // returnAddress, and returns where the thread starts.
        bjit::guest::ThreadStart prepareCall(bjit::guest::Address routine, std::span<const std::uint32_t> arguments, bjit::guest::Address returnAddress) const;

        void setExitStatus(std::uint32_t status) noexcept;

        bjit::guest::Address ethread() const noexcept
        {
            return body();
        }

        bjit::guest::Address kpcr() const noexcept
        {
            return m_KPCR;
        }

        // The thread's TLS data, at the top of its stack.
        bjit::guest::Address tlsData() const noexcept
        {
            return m_TLSData;
        }

        std::uint32_t uniqueID() const noexcept
        {
            return m_UniqueID;
        }

        bool isSystem() const noexcept
        {
            return m_System;
        }

        std::uint8_t irql() const noexcept;
        void setIRQL(std::uint8_t irql) noexcept;

        // Guarded by the dispatcher lock.
        WaitState Wait;

        // The rest is guarded by the thread manager's lock.
        // The bJIT thread, once started.
        std::optional<bjit::guest::ThreadID> HostID;
        std::int32_t SuspendCount = 0;
        // Where the thread starts, while it waits to be resumed for the first time.
        std::optional<bjit::guest::ThreadStart> PendingStart;
        // The increment KeSetBasePriorityThread sets. Recorded only: the host schedules.
        std::int32_t BasePriority = 0;

        // Whether the thread holds the dispatch level lock. Only the thread itself uses it.
        bool HoldsDispatchLevel = false;

    private:
        explicit KernelThread(MemoryRegion& system) noexcept :
            KernelObject(ObjectType::Thread, 0),
            m_SystemRegion(system)
        {
        }

        MemoryRegion& m_SystemRegion;
        bjit::guest::Address m_Region = 0;
        std::uint32_t m_RegionPages = 0;
        bjit::guest::Address m_KPCR = 0;
        bjit::guest::Address m_TLSData = 0;
        std::uint32_t m_UniqueID = 0;
        bool m_System = false;
    };
}

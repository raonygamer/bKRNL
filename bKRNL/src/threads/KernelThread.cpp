#include "threads/KernelThread.hpp"

#include "memory/AddressSpace.hpp"
#include "threads/ThreadLayout.hpp"

#include <cstddef>

namespace bkrnl
{
    namespace
    {
        // The KPCR comes first in the control area; the ETHREAD and its extension follow.
        constexpr std::uint32_t s_ETHREADOffset = 0x400;

        constexpr bjit::guest::Address fieldOf(bjit::guest::Address base, std::size_t offset)
        {
            return base + static_cast<bjit::guest::Address>(offset);
        }
    }

    bjit::Result<std::shared_ptr<KernelThread>> KernelThread::create(MemoryRegion& system, const ThreadParameters& parameters)
    {
        const std::uint32_t controlPages = space::pagesFor(std::uint64_t(s_ETHREADOffset) + sizeof(layout::ETHREAD) + parameters.ExtensionSize);
        const std::uint32_t stackPages = space::pagesFor(parameters.StackSize);
        const std::uint32_t tlsSize = static_cast<std::uint32_t>(space::alignUp(parameters.TLSSize, 4));
        const std::uint32_t pages = controlPages + stackPages + space::pagesFor(tlsSize);
        const auto region = system.allocate(pages);
        if (!region)
        {
            return bjit::fail(bjit::ErrorCode::OutOfMemory, "no memory for a thread");
        }
        std::shared_ptr<KernelThread> thread(new KernelThread(system));
        thread->m_Region = *region;
        thread->m_RegionPages = pages;
        thread->m_KPCR = *region;
        thread->setBody(*region + s_ETHREADOffset);
        thread->m_UniqueID = parameters.UniqueID;
        thread->m_System = parameters.System;
        thread->Wait.Thread = thread->body();

        const bjit::guest::Address stackBase = *region + pages * space::PageSize;
        const bjit::guest::Address stackLimit = stackBase - tlsSize - stackPages * space::PageSize;
        // TLS sits at the top of the stack, where XDK code expects it relative to StackBase.
        thread->m_TLSData = stackBase - tlsSize;

        const bjit::guest::Address ethreadAddress = thread->body();
        layout::ETHREAD ethread{};
        ethread.Tcb.Header.Type = layout::ThreadObjectType;
        ethread.Tcb.Header.Size = sizeof(layout::ETHREAD) / 4;
        // An empty list points at itself.
        const bjit::guest::Address waitList = fieldOf(ethreadAddress, offsetof(layout::DispatcherHeader, WaitListHead));
        ethread.Tcb.Header.WaitListHead = { waitList, waitList };
        ethread.Tcb.StackBase = stackBase;
        ethread.Tcb.StackLimit = stackLimit;
        ethread.Tcb.TlsData = thread->m_TLSData;
        ethread.UniqueThread = parameters.UniqueID;
        bjit::guest::Store(ethreadAddress, ethread);

        layout::KPCR kpcr{};
        kpcr.NtTib.ExceptionList = layout::EndOfExceptionList;
        kpcr.NtTib.StackBase = stackBase;
        kpcr.NtTib.StackLimit = stackLimit;
        kpcr.NtTib.Self = thread->m_KPCR;
        kpcr.SelfPcr = thread->m_KPCR;
        kpcr.Prcb = fieldOf(thread->m_KPCR, offsetof(layout::KPCR, CurrentThread));
        kpcr.CurrentThread = ethreadAddress;
        bjit::guest::Store(thread->m_KPCR, kpcr);
        return thread;
    }

    KernelThread::~KernelThread()
    {
        m_SystemRegion.free(m_Region, m_RegionPages);
    }

    bjit::guest::ThreadStart KernelThread::prepareCall(bjit::guest::Address routine, std::span<const std::uint32_t> arguments, bjit::guest::Address returnAddress) const
    {
        bjit::guest::Address stackPointer = (m_TLSData & ~15u) - 16;
        for (auto it = arguments.rbegin(); it != arguments.rend(); ++it)
        {
            stackPointer -= 4;
            bjit::guest::Store(stackPointer, *it);
        }
        stackPointer -= 4;
        bjit::guest::Store(stackPointer, returnAddress);
        bjit::guest::Store(fieldOf(ethread(), offsetof(layout::ETHREAD, StartAddress)), routine);
        return bjit::guest::ThreadStart{ .EntryPoint = routine, .StackPointer = stackPointer, .FSBase = m_KPCR };
    }

    std::uint8_t KernelThread::irql() const noexcept
    {
        return bjit::guest::Load<std::uint8_t>(fieldOf(m_KPCR, offsetof(layout::KPCR, Irql)));
    }

    void KernelThread::setIRQL(std::uint8_t irql) noexcept
    {
        bjit::guest::Store(fieldOf(m_KPCR, offsetof(layout::KPCR, Irql)), irql);
    }

    void KernelThread::setExitStatus(std::uint32_t status) noexcept
    {
        bjit::guest::Store(fieldOf(ethread(), offsetof(layout::ETHREAD, ExitStatus)), status);
    }
}

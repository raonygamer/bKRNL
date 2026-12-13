#include "threads/KernelThread.hpp"

#include "memory/AddressSpace.hpp"
#include "threads/ThreadLayout.hpp"

#include <cstddef>

namespace bkrnl
{
    namespace
    {
        /// Where the ETHREAD lies in a thread's control area: the KPCR comes first, and the
        /// ETHREAD and its extension follow.
        constexpr std::uint32_t ETHREADOffset = 0x400;

        /// Finds a field of a guest structure.
        ///
        /// @param base The structure's guest address.
        /// @param offset The field's offset, from offsetof.
        /// @return The field's guest address.
        constexpr bjit::guest::Address FieldOf(bjit::guest::Address base, std::size_t offset)
        {
            return base + static_cast<bjit::guest::Address>(offset);
        }
    }

    bjit::Result<std::shared_ptr<KernelThread>> KernelThread::Create(MemoryRegion& system, const ThreadParameters& parameters)
    {
        const std::uint32_t controlPages = space::PagesFor(std::uint64_t(ETHREADOffset) + sizeof(layout::ETHREAD) + parameters.ExtensionSize);
        const std::uint32_t stackPages = space::PagesFor(parameters.StackSize);
        const std::uint32_t tlsSize = static_cast<std::uint32_t>(space::AlignUp(parameters.TLSSize, 4));
        const std::uint32_t pages = controlPages + stackPages + space::PagesFor(tlsSize);
        const auto region = system.Allocate(pages);
        if (!region)
        {
            return bjit::Fail(bjit::ErrorCode::OutOfMemory, "no memory for a thread");
        }
        std::shared_ptr<KernelThread> thread(new KernelThread(system));
        thread->region = *region;
        thread->regionPages = pages;
        thread->kpcr = *region;
        thread->SetBody(*region + ETHREADOffset);
        thread->uniqueID = parameters.UniqueID;
        thread->system = parameters.System;
        thread->Wait.Thread = thread->GetBody();

        const bjit::guest::Address stackBase = *region + pages * space::PageSize;
        const bjit::guest::Address stackLimit = stackBase - tlsSize - stackPages * space::PageSize;
        // TLS sits at the top of the stack, where XDK code expects it relative to StackBase.
        thread->tlsData = stackBase - tlsSize;

        const bjit::guest::Address ethreadAddress = thread->GetBody();
        layout::ETHREAD ethread{};
        ethread.Tcb.Header.Type = layout::ThreadObjectType;
        ethread.Tcb.Header.Size = sizeof(layout::ETHREAD) / 4;
        // An empty list points at itself.
        const bjit::guest::Address waitList = FieldOf(ethreadAddress, offsetof(layout::DispatcherHeader, WaitListHead));
        ethread.Tcb.Header.WaitListHead = { waitList, waitList };
        ethread.Tcb.StackBase = stackBase;
        ethread.Tcb.StackLimit = stackLimit;
        ethread.Tcb.TlsData = thread->tlsData;
        ethread.UniqueThread = parameters.UniqueID;
        bjit::guest::Store(ethreadAddress, ethread);

        layout::KPCR kpcr{};
        kpcr.NtTib.ExceptionList = layout::EndOfExceptionList;
        kpcr.NtTib.StackBase = stackBase;
        kpcr.NtTib.StackLimit = stackLimit;
        kpcr.NtTib.Self = thread->kpcr;
        kpcr.SelfPcr = thread->kpcr;
        kpcr.Prcb = FieldOf(thread->kpcr, offsetof(layout::KPCR, CurrentThread));
        kpcr.CurrentThread = ethreadAddress;
        bjit::guest::Store(thread->kpcr, kpcr);
        return thread;
    }

    KernelThread::~KernelThread()
    {
        systemRegion.Free(region, regionPages);
    }

    bjit::guest::ThreadStart KernelThread::PrepareCall(bjit::guest::Address routine, std::span<const std::uint32_t> arguments, bjit::guest::Address returnAddress) const
    {
        bjit::guest::Address stackPointer = (tlsData & ~15u) - 16;
        for (auto it = arguments.rbegin(); it != arguments.rend(); ++it)
        {
            stackPointer -= 4;
            bjit::guest::Store(stackPointer, *it);
        }
        stackPointer -= 4;
        bjit::guest::Store(stackPointer, returnAddress);
        bjit::guest::Store(FieldOf(GetETHREAD(), offsetof(layout::ETHREAD, StartAddress)), routine);
        return bjit::guest::ThreadStart{ .EntryPoint = routine, .StackPointer = stackPointer, .FSBase = kpcr };
    }

    std::uint8_t KernelThread::GetIRQL() const noexcept
    {
        return bjit::guest::Load<std::uint8_t>(FieldOf(kpcr, offsetof(layout::KPCR, Irql)));
    }

    void KernelThread::SetIRQL(std::uint8_t irql) noexcept
    {
        bjit::guest::Store(FieldOf(kpcr, offsetof(layout::KPCR, Irql)), irql);
    }

    void KernelThread::SetExitStatus(std::uint32_t status) noexcept
    {
        bjit::guest::Store(FieldOf(GetETHREAD(), offsetof(layout::ETHREAD, ExitStatus)), status);
    }
}

#include "threads/KernelThread.hpp"

#include "threads/ThreadLayout.hpp"

#include <cstddef>

namespace bkrnl
{
    namespace
    {
        constexpr std::uint32_t s_PageSize = 0x1000;
        // The KPCR comes first in the control area; the ETHREAD and its extension follow.
        constexpr std::uint32_t s_ETHREADOffset = 0x400;
        // Thread memory is placed in title space above the image.
        constexpr bjit::Address s_TitleSpaceEnd = 0x80000000;

        constexpr std::uint32_t roundUp(std::uint64_t value, std::uint32_t step)
        {
            return static_cast<std::uint32_t>((value + step - 1) / step * step);
        }
    }

    bjit::Result<std::shared_ptr<KernelThread>> KernelThread::create(bjit::Recompiler& recompiler, const ThreadParameters& parameters)
    {
        const std::uint32_t controlSize = roundUp(std::uint64_t(s_ETHREADOffset) + sizeof(layout::ETHREAD) + parameters.ExtensionSize, s_PageSize);
        const std::uint32_t stackSize = roundUp(parameters.StackSize, s_PageSize);
        const std::uint32_t tlsSize = roundUp(parameters.TLSSize, 4);
        const std::uint32_t regionSize = controlSize + stackSize + roundUp(tlsSize, s_PageSize);

        const bjit::XBEImage& image = *recompiler.image();
        auto region = recompiler.reserveTitleMemory(image.baseAddress() + image.imageSize(), s_TitleSpaceEnd, regionSize);
        if (!region)
        {
            return std::unexpected(std::move(region.error()));
        }
        std::shared_ptr<KernelThread> thread(new KernelThread(recompiler));
        thread->m_Region = *region;
        if (auto committed = recompiler.commitTitleMemory(*region, regionSize); !committed)
        {
            return std::unexpected(std::move(committed.error()));
        }

        const bjit::Address stackBase = *region + regionSize;
        const bjit::Address stackLimit = stackBase - tlsSize - stackSize;
        thread->m_KPCR = *region;
        thread->m_ETHREAD = *region + s_ETHREADOffset;
        // TLS sits at the top of the stack, where XDK code expects it relative to StackBase.
        thread->m_TLSData = stackBase - tlsSize;
        thread->m_UniqueID = parameters.UniqueID;

        layout::ETHREAD ethread{};
        ethread.Tcb.Header.Type = layout::ThreadObjectType;
        ethread.Tcb.Header.Size = sizeof(layout::ETHREAD) / 4;
        // An empty list points at itself.
        const auto waitList = static_cast<bjit::Address>(thread->m_ETHREAD + offsetof(layout::DispatcherHeader, WaitListHead));
        ethread.Tcb.Header.WaitListHead = { waitList, waitList };
        ethread.Tcb.StackBase = stackBase;
        ethread.Tcb.StackLimit = stackLimit;
        ethread.Tcb.TlsData = thread->m_TLSData;
        ethread.UniqueThread = parameters.UniqueID;
        bjit::store(thread->m_ETHREAD, ethread);

        layout::KPCR kpcr{};
        kpcr.NtTib.ExceptionList = layout::EndOfExceptionList;
        kpcr.NtTib.StackBase = stackBase;
        kpcr.NtTib.StackLimit = stackLimit;
        kpcr.NtTib.Self = thread->m_KPCR;
        kpcr.SelfPcr = thread->m_KPCR;
        kpcr.Prcb = static_cast<bjit::Address>(thread->m_KPCR + offsetof(layout::KPCR, CurrentThread));
        kpcr.CurrentThread = thread->m_ETHREAD;
        bjit::store(thread->m_KPCR, kpcr);
        return thread;
    }

    KernelThread::~KernelThread()
    {
        if (m_Region != 0)
        {
            static_cast<void>(m_Recompiler.releaseTitleMemory(m_Region));
        }
    }

    bjit::ThreadStart KernelThread::prepareCall(bjit::Address routine, std::span<const std::uint32_t> arguments, bjit::Address returnAddress) const
    {
        bjit::Address stackPointer = (m_TLSData & ~15u) - 16;
        for (auto it = arguments.rbegin(); it != arguments.rend(); ++it)
        {
            stackPointer -= 4;
            bjit::store(stackPointer, *it);
        }
        stackPointer -= 4;
        bjit::store(stackPointer, returnAddress);
        bjit::store(static_cast<bjit::Address>(m_ETHREAD + offsetof(layout::ETHREAD, StartAddress)), routine);
        return bjit::ThreadStart{ .EntryPoint = routine, .StackPointer = stackPointer, .FSBase = m_KPCR };
    }

    void KernelThread::setExitStatus(std::uint32_t status) noexcept
    {
        bjit::store(static_cast<bjit::Address>(m_ETHREAD + offsetof(layout::ETHREAD, ExitStatus)), status);
    }
}

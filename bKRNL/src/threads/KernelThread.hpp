#pragma once

#include "objects/KernelObject.hpp"

#include <bjit/Error.hpp>
#include <bjit/Execution.hpp>
#include <bjit/Recompiler.hpp>

#include <cstdint>
#include <memory>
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
    };

    // A title thread: its processor control region, ETHREAD and stack in title memory, which
    // it releases when the last reference goes.
    class KernelThread final : public KernelObject
    {
    public:
        static bjit::Result<std::shared_ptr<KernelThread>> create(bjit::Recompiler& recompiler, const ThreadParameters& parameters);
        ~KernelThread() override;

        // Lays out a stdcall to routine on the thread's empty stack, returning to
        // returnAddress, and returns where the thread starts.
        bjit::ThreadStart prepareCall(bjit::Address routine, std::span<const std::uint32_t> arguments, bjit::Address returnAddress) const;

        void setExitStatus(std::uint32_t status) noexcept;

        bjit::Address ethread() const noexcept
        {
            return m_ETHREAD;
        }

        std::uint32_t uniqueID() const noexcept
        {
            return m_UniqueID;
        }

    private:
        explicit KernelThread(bjit::Recompiler& recompiler) noexcept :
            KernelObject(ObjectType::Thread),
            m_Recompiler(recompiler)
        {
        }

        bjit::Recompiler& m_Recompiler;
        bjit::Address m_Region = 0;
        bjit::Address m_KPCR = 0;
        bjit::Address m_ETHREAD = 0;
        bjit::Address m_TLSData = 0;
        std::uint32_t m_UniqueID = 0;
    };
}

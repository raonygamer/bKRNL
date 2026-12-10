#include "exports/ExportTable.hpp"

#include <stdexcept>

namespace bkrnl
{
    namespace
    {
        // The kernel's functions leave the x87 alone, so that the guest's stack stays where
        // translated code has it across their calls: bKRNL's build checks its code for x87
        // instructions (bjit_check_x87), and what it calls of the host's, files, threads,
        // clocks and synchronization, computes none. A debug build of bJIT compares the
        // x87 state around each call.
        constexpr bjit::HostTraits KernelTraits{ .X87 = bjit::X87Use::Leaves };
    }

    ExportTable::~ExportTable()
    {
        for (const std::uint32_t ordinal : m_Ordinals)
        {
            static_cast<void>(m_Recompiler.unbindKernelExport(ordinal));
        }
        for (const bjit::Address address : m_Addresses)
        {
            static_cast<void>(m_Recompiler.unbindFunction(address));
        }
    }

    void ExportTable::bind(std::uint32_t ordinal, bjit::CallingConvention convention, std::uint32_t argumentCount, bjit::HostFunction function)
    {
        auto entered = [&entry = m_Entry, function = std::move(function)](bjit::CallFrame& frame)
        {
            entry.enter(frame);
            function(frame);
        };
        if (auto bound = m_Recompiler.bindKernelExport(ordinal, std::move(entered), convention, argumentCount, KernelTraits); !bound)
        {
            // Ordinals are the kernel's own constants, so this is a bug in bKRNL.
            throw std::logic_error(bound.error().Message);
        }
        m_Ordinals.push_back(ordinal);
    }

    void ExportTable::bindData(std::uint32_t ordinal, bjit::Address address)
    {
        // A title that does not import the export has no thunk to resolve.
        static_cast<void>(m_Recompiler.bindKernelData(ordinal, address));
    }

    void ExportTable::bindInternal(bjit::Address address, bjit::CallingConvention convention, std::uint32_t argumentCount, bjit::HostFunction function)
    {
        m_Recompiler.bindFunction(address, std::move(function), convention, argumentCount, KernelTraits);
        m_Addresses.push_back(address);
    }
}

#include "exports/ExportTable.hpp"

#include <stdexcept>

namespace bkrnl
{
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
        if (auto bound = m_Recompiler.bindKernelExport(ordinal, std::move(entered), convention, argumentCount); !bound)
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
        m_Recompiler.bindFunction(address, std::move(function), convention, argumentCount);
        m_Addresses.push_back(address);
    }
}

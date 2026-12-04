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
        if (auto bound = m_Recompiler.bindKernelExport(ordinal, std::move(function), convention, argumentCount); !bound)
        {
            // Ordinals are the kernel's own constants, so this is a bug in bKRNL.
            throw std::logic_error(bound.error().Message);
        }
        m_Ordinals.push_back(ordinal);
    }

    void ExportTable::bindInternal(bjit::Address address, bjit::CallingConvention convention, std::uint32_t argumentCount, bjit::HostFunction function)
    {
        m_Recompiler.bindFunction(address, std::move(function), convention, argumentCount);
        m_Addresses.push_back(address);
    }
}

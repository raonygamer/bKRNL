#pragma once

#include <bjit/HostCall.hpp>
#include <bjit/Recompiler.hpp>

#include <cstdint>
#include <vector>

namespace bkrnl
{
    // The kernel exports bound in a recompiler, which it unbinds when destroyed.
    class ExportTable
    {
    public:
        explicit ExportTable(bjit::Recompiler& recompiler) noexcept :
            m_Recompiler(recompiler)
        {
        }

        ExportTable(const ExportTable&) = delete;
        ExportTable& operator=(const ExportTable&) = delete;
        ~ExportTable();

        // Most exports are stdcall; argumentCount counts 32-bit arguments.
        void bind(std::uint32_t ordinal, bjit::CallingConvention convention, std::uint32_t argumentCount, bjit::HostFunction function);

        // Binds a host function at an address of the kernel's own, outside the title.
        void bindInternal(bjit::Address address, bjit::CallingConvention convention, std::uint32_t argumentCount, bjit::HostFunction function);

    private:
        bjit::Recompiler& m_Recompiler;
        std::vector<std::uint32_t> m_Ordinals;
        std::vector<bjit::Address> m_Addresses;
    };
}

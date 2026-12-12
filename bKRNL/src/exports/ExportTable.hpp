#pragma once

#include <bjit/guest/HostCall.hpp>
#include <bjit/guest/Machine.hpp>

#include <cstdint>
#include <vector>

namespace bkrnl
{
    // Runs on every call into an export, before the export, as the Xbox kernel delivers
    // pending work on kernel entry.
    class KernelEntry
    {
    public:
        virtual void enter(bjit::guest::CallFrame& frame) = 0;

    protected:
        ~KernelEntry() = default;
    };

    // The kernel exports bound in a recompiler, which it unbinds when destroyed.
    class ExportTable
    {
    public:
        ExportTable(bjit::guest::Machine& recompiler, KernelEntry& entry) noexcept :
            m_Recompiler(recompiler),
            m_Entry(entry)
        {
        }

        ExportTable(const ExportTable&) = delete;
        ExportTable& operator=(const ExportTable&) = delete;
        ~ExportTable();

        // Most exports are stdcall; argumentCount counts 32-bit arguments.
        void bind(std::uint32_t ordinal, bjit::guest::CallingConvention convention, std::uint32_t argumentCount, bjit::guest::HostFunction function);

        // Resolves a data export to address, when the title imports it.
        void bindData(std::uint32_t ordinal, bjit::guest::Address address);

        // Binds a host function at an address of the kernel's own, outside the title. Calls to
        // it are not kernel entries.
        void bindInternal(bjit::guest::Address address, bjit::guest::CallingConvention convention, std::uint32_t argumentCount, bjit::guest::HostFunction function);

    private:
        bjit::guest::Machine& m_Recompiler;
        KernelEntry& m_Entry;
        std::vector<std::uint32_t> m_Ordinals;
        std::vector<bjit::guest::Address> m_Addresses;
    };
}

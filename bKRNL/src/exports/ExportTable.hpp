#pragma once

#include <bjit/guest/HostCall.hpp>
#include <bjit/guest/Machine.hpp>

#include <cstdint>
#include <vector>

namespace bkrnl
{
    /// Runs on every call into an export, before the export, as the Xbox kernel delivers
    /// pending work on kernel entry.
    class KernelEntry
    {
    public:
        /// Does the work pending for the calling thread, before an export runs.
        ///
        /// @param frame The export's call, on the calling guest thread.
        virtual void Enter(bjit::guest::CallFrame& frame) = 0;

    protected:
        /// Not destroyed through this interface.
        ~KernelEntry() = default;
    };

    /// The kernel exports bound in a machine, which it unbinds when destroyed.
    class ExportTable
    {
    public:
        /// Makes a table with no exports bound.
        ///
        /// @param guestMachine The machine to bind them in, which must outlive the table.
        /// @param kernelEntry Runs before every export, and must outlive the table.
        ExportTable(bjit::guest::Machine& guestMachine, KernelEntry& kernelEntry) noexcept :
            machine(guestMachine),
            entry(kernelEntry)
        {
        }

        ExportTable(const ExportTable&) = delete;
        ExportTable& operator=(const ExportTable&) = delete;
        /// Unbinds the exports and functions bound.
        ~ExportTable();

        /// Binds a function export, which runs after KernelEntry::Enter.
        ///
        /// @param ordinal The export's ordinal.
        /// @param convention Its calling convention; most exports are stdcall.
        /// @param argumentCount The 32-bit arguments it takes.
        /// @param function The host function it runs.
        /// @note Throws std::logic_error where the machine refuses the ordinal, a bug in bKRNL.
        void Bind(std::uint32_t ordinal, bjit::guest::CallingConvention convention, std::uint32_t argumentCount, bjit::guest::HostFunction function);

        /// Resolves a data export, where the title imports it.
        ///
        /// @param ordinal The export's ordinal.
        /// @param address The guest address the title's import gets.
        void BindData(std::uint32_t ordinal, bjit::guest::Address address);

        /// Binds a host function at an address of the kernel's own, outside the title.
        ///
        /// @param address Where the guest calls it.
        /// @param convention Its calling convention.
        /// @param argumentCount The 32-bit arguments it takes.
        /// @param function The host function it runs.
        /// @note Calls to it are not kernel entries: KernelEntry::Enter does not run.
        void BindInternal(bjit::guest::Address address, bjit::guest::CallingConvention convention, std::uint32_t argumentCount, bjit::guest::HostFunction function);

    private:
        bjit::guest::Machine& machine;               ///< The machine the exports are bound in.
        KernelEntry& entry;                          ///< Runs before every export.
        std::vector<std::uint32_t> ordinals;         ///< The exports bound, to unbind.
        std::vector<bjit::guest::Address> addresses; ///< The internal functions bound, to unbind.
    };
}

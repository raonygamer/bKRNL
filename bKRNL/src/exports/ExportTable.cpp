#include "exports/ExportTable.hpp"

#include <stdexcept>

namespace bkrnl
{
    namespace
    {
        /// How the kernel's functions are bound: without keeping the guest's XMM registers
        /// and flags, under the guest's control words.
        ///
        /// @note The kernel's functions are stdcall or cdecl, which leave the caller's XMM
        ///       registers and flags undefined, and none reads them, nor the guest's control
        ///       words, which its own code runs under on the Xbox. A call skips keeping them, a
        ///       third of its cost.
        constexpr bjit::guest::BindingTraits KernelTraits{ .KeepXMM = false, .UseHostControl = false, .KeepFlags = false };
    }

    ExportTable::~ExportTable()
    {
        for (const std::uint32_t ordinal : ordinals)
        {
            static_cast<void>(machine.UnbindKernelExport(ordinal));
        }
        for (const bjit::guest::Address address : addresses)
        {
            static_cast<void>(machine.UnbindFunction(address));
        }
    }

    void ExportTable::Bind(std::uint32_t ordinal, bjit::guest::CallingConvention convention, std::uint32_t argumentCount, bjit::guest::HostFunction function)
    {
        auto entered = [&entry = entry, function = std::move(function)](bjit::guest::CallFrame& frame)
        {
            entry.Enter(frame);
            function(frame);
        };
        if (auto bound = machine.BindKernelExport(ordinal, std::move(entered), convention, argumentCount, KernelTraits); !bound)
        {
            // Ordinals are the kernel's own constants, so this is a bug in bKRNL.
            throw std::logic_error(bound.error().Message);
        }
        ordinals.push_back(ordinal);
    }

    void ExportTable::BindData(std::uint32_t ordinal, bjit::guest::Address address)
    {
        // A title that does not import the export has no thunk to resolve.
        static_cast<void>(machine.BindKernelData(ordinal, address));
    }

    void ExportTable::BindInternal(bjit::guest::Address address, bjit::guest::CallingConvention convention, std::uint32_t argumentCount, bjit::guest::HostFunction function)
    {
        machine.BindFunction(address, std::move(function), convention, argumentCount, KernelTraits);
        addresses.push_back(address);
    }
}

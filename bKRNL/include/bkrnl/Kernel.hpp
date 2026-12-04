#pragma once

#include <bkrnl/Export.hpp>

#include <bjit/Error.hpp>
#include <bjit/Recompiler.hpp>

#include <cstdint>
#include <memory>
#include <string_view>

namespace bkrnl
{
    using bjit::Result;

    BKRNL_API std::string_view version() noexcept;

    // The public name of a kernel export, or empty when no export has the ordinal.
    BKRNL_API std::string_view exportName(std::uint32_t ordinal) noexcept;

    // The Xbox kernel for the title loaded in a bJIT Recompiler. It binds its exports to the
    // title's kernel imports, lays out and starts the title's threads, and owns the kernel
    // objects the title creates.
    //
    // Exports it does not implement stay unbound, so a title that calls one stops with
    // StopReason::KernelCall and the ordinal.
    class Kernel
    {
    public:
        // Binds the kernel's exports and takes the recompiler's execution callbacks. The
        // recompiler must have an image loaded and outlive the kernel.
        BKRNL_API static Result<Kernel> attach(bjit::Recompiler& recompiler);

        // Stops the title's threads, then unbinds the kernel from the recompiler.
        BKRNL_API ~Kernel();
        BKRNL_API Kernel(Kernel&&) noexcept;
        BKRNL_API Kernel& operator=(Kernel&&) noexcept;
        Kernel(const Kernel&) = delete;
        Kernel& operator=(const Kernel&) = delete;

        // Starts the image's entry point on the title's first thread, as the Xbox does once
        // it has loaded the title. Wait for the title with Recompiler::waitForStop.
        BKRNL_API Result<void> start();

    private:
        struct State;

        explicit Kernel(std::unique_ptr<State> state) noexcept;
        void detach() noexcept;

        std::unique_ptr<State> m_State;
    };
}

#include <bkrnl/Kernel.hpp>

#include "exports/ExportTable.hpp"
#include "objects/HandleTable.hpp"
#include "objects/ObjectExports.hpp"
#include "threads/ThreadManager.hpp"

#include <algorithm>
#include <array>

namespace bkrnl
{
    namespace
    {
        constexpr std::uint32_t s_MinimumStackSize = 0x10000;
        constexpr std::uint32_t s_TLSAlignment = 16;
        // XAPI keeps a pointer beside the TLS data.
        constexpr std::uint32_t s_TLSReserve = 4;
    }

    // Members are destroyed in reverse order: the exports are unbound before the objects
    // their functions use go away.
    struct Kernel::State
    {
        explicit State(bjit::Recompiler& recompiler) :
            Recompiler(recompiler),
            Threads(recompiler, Handles),
            Exports(recompiler)
        {
        }

        bjit::Recompiler& Recompiler;
        HandleTable Handles;
        ThreadManager Threads;
        ExportTable Exports;
    };

    std::string_view version() noexcept
    {
        return BKRNL_VERSION;
    }

    Result<Kernel> Kernel::attach(bjit::Recompiler& recompiler)
    {
        if (!recompiler.image())
        {
            return bjit::fail(bjit::ErrorCode::NotLoaded, "the kernel needs a loaded image");
        }
        auto state = std::make_unique<State>(recompiler);
        State& kernel = *state;
        auto callbacks = recompiler.setExecutionCallbacks({
            .StopRequested = {},
            .ThreadStopped = [&kernel](const bjit::StopInfo& stop)
        {
            kernel.Threads.onThreadStopped(stop);
        },
        });
        if (!callbacks)
        {
            return std::unexpected(std::move(callbacks.error()));
        }
        bindObjectExports(kernel.Exports, kernel.Handles);
        kernel.Threads.bindExports(kernel.Exports);
        return Kernel(std::move(state));
    }

    Kernel::Kernel(std::unique_ptr<State> state) noexcept :
        m_State(std::move(state))
    {
    }

    Kernel::~Kernel()
    {
        detach();
    }

    Kernel::Kernel(Kernel&&) noexcept = default;

    Kernel& Kernel::operator=(Kernel&& other) noexcept
    {
        if (this != &other)
        {
            detach();
            m_State = std::move(other.m_State);
        }
        return *this;
    }

    void Kernel::detach() noexcept
    {
        if (!m_State)
        {
            return;
        }
        bjit::Recompiler& recompiler = m_State->Recompiler;
        recompiler.requestStop();
        static_cast<void>(recompiler.waitForStop());
        static_cast<void>(recompiler.setExecutionCallbacks({}));
        m_State.reset();
    }

    Result<void> Kernel::start()
    {
        const bjit::XBEImage& image = *m_State->Recompiler.image();
        std::uint32_t tlsSize = 0;
        if (const auto& tls = image.tlsDirectory())
        {
            const std::uint64_t data = std::uint64_t(tls->DataEnd) - tls->DataStart + tls->ZeroFillSize;
            tlsSize = static_cast<std::uint32_t>((data + s_TLSAlignment - 1) / s_TLSAlignment * s_TLSAlignment) + s_TLSReserve;
        }
        const ThreadParameters parameters{
            .StackSize = std::max(image.stackCommit(), s_MinimumStackSize),
            .TLSSize = tlsSize,
            .ExtensionSize = 0,
            .UniqueID = 0x0C,
        };
        auto thread = m_State->Threads.start(parameters, image.entryPoint(), {});
        if (!thread)
        {
            return std::unexpected(std::move(thread.error()));
        }
        return {};
    }
}

#include <bkrnl/Kernel.hpp>

#include "Log.hpp"
#include "crypto/CryptoExports.hpp"
#include "dispatch/DPCQueue.hpp"
#include "dispatch/Dispatcher.hpp"
#include "dispatch/DispatcherExports.hpp"
#include "dispatch/TimerQueue.hpp"
#include "exports/ExportTable.hpp"
#include "hal/HalExports.hpp"
#include "image/SectionExports.hpp"
#include "io/DiscVolume.hpp"
#include "io/HostVolume.hpp"
#include "io/IOExports.hpp"
#include "io/ObjectNamespace.hpp"
#include "memory/MemoryManager.hpp"
#include "objects/ObjectManager.hpp"
#include "rtl/ExceptionDispatcher.hpp"
#include "rtl/RtlExports.hpp"
#include "threads/ThreadManager.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <print>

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
    // their functions use go away, and the timer thread stops before the dispatcher.
    struct Kernel::State
    {
        State(bjit::guest::Machine& recompiler, KernelOptions options) :
            Recompiler(recompiler),
            Options(std::move(options)),
            Diagnostics(Options.Log ? Options.Log : LogSink([](LogCategory, std::string_view line)
        {
            std::println(stderr, "{}", line);
        }),
                        Options.LogCategories),
            Memory(recompiler, Diagnostics),
            Objects([this]() -> std::shared_ptr<KernelObject>
        {
            KernelThread* const thread = Threads.current();
            return thread ? thread->shared_from_this() : nullptr;
        }),
            Dispatch(recompiler),
            Timers(Dispatch, DPCs),
            Threads(recompiler, Memory.system(), Objects, Dispatch, DPCs, Diagnostics),
            Waits(Dispatch, Timers, DPCs, Objects, Threads, Memory.pool()),
            Runtime(Dispatch, Threads, Memory.pool(), Diagnostics),
            Exceptions(recompiler, Threads, Diagnostics),
            HAL(recompiler, Threads, Diagnostics, SystemSettings{ .Widescreen = Options.Widescreen, .Speakers = Options.Speakers }),
            Sections(recompiler, Diagnostics),
            IO(Names, Objects, Dispatch, Threads, Memory.pool(), Diagnostics),
            Exports(recompiler, Threads)
        {
        }

        bjit::guest::Machine& Recompiler;
        KernelOptions Options;
        Log Diagnostics;
        MemoryManager Memory;
        ObjectManager Objects;
        Dispatcher Dispatch;
        DPCQueue DPCs;
        TimerQueue Timers;
        ThreadManager Threads;
        DispatcherExports Waits;
        RtlExports Runtime;
        ExceptionDispatcher Exceptions;
        HalExports HAL;
        SectionExports Sections;
        ObjectNamespace Names;
        IOExports IO;
        ExportTable Exports;
    };

    LogCategories builtLogCategories() noexcept
    {
        return Log::Built;
    }

    std::string_view version() noexcept
    {
        return BKRNL_VERSION;
    }

    Result<Kernel> Kernel::attach(bjit::guest::Machine& recompiler, KernelOptions options)
    {
        if (!recompiler.GetExecutable())
        {
            return bjit::fail(bjit::ErrorCode::NotLoaded, "the kernel needs a loaded image");
        }
        auto state = std::make_unique<State>(recompiler, std::move(options));
        State& kernel = *state;
        if (auto initialized = kernel.Memory.initialize(); !initialized)
        {
            return std::unexpected(std::move(initialized.error()));
        }
        if (!kernel.Memory.writeCombinedMapped())
        {
            kernel.Diagnostics.write(LogCategory::Diagnostics, "kernel: the host cannot map physical memory twice; its write-combined view is missing");
        }
        kernel.Objects.initialize(kernel.Memory.data());
        kernel.HAL.initialize(kernel.Memory.data());
        kernel.Sections.initialize();
        std::unique_ptr<Volume> disc;
        if (kernel.Options.Disc)
        {
            disc = std::make_unique<DiscVolume>(kernel.Options.Disc);
        }
        else if (!kernel.Options.DiscRoot.empty())
        {
            disc = std::make_unique<HostVolume>(kernel.Options.DiscRoot, HostVolume::Layout::ReadOnlyFolder);
        }
        kernel.Names.initialize(kernel.Memory.data(), std::move(disc), kernel.Options.StorageRoot);
        auto callbacks = recompiler.SetExecutionCallbacks({
            .StopRequested = [&kernel]
        {
            kernel.DPCs.stop();
            kernel.Dispatch.wakeAll();
            kernel.Threads.onStopRequested();
        },
            .ThreadStopped = [&kernel](const bjit::guest::StopInfo& stop)
        {
            kernel.Threads.onThreadStopped(stop);
        },
            .ThreadAttached = [&kernel](bjit::guest::ThreadID id)
        {
            return kernel.Threads.onThreadAttached(id);
        },
            .ThreadDetached = [&kernel](bjit::guest::ThreadID id)
        {
            kernel.Threads.onThreadDetached(id);
        },
        });
        if (!callbacks)
        {
            return std::unexpected(std::move(callbacks.error()));
        }
        kernel.Memory.bindExports(kernel.Exports);
        kernel.Objects.bindExports(kernel.Exports);
        kernel.Threads.bindExports(kernel.Exports);
        kernel.Waits.bind(kernel.Exports);
        kernel.Runtime.bind(kernel.Exports);
        kernel.Exceptions.bind(kernel.Exports);
        kernel.HAL.bind(kernel.Exports);
        kernel.Sections.bind(kernel.Exports);
        bindCryptoExports(kernel.Exports);
        kernel.IO.bind(kernel.Exports);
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
        bjit::guest::Machine& recompiler = m_State->Recompiler;
        recompiler.RequestStop();
        static_cast<void>(recompiler.WaitForStop());
        static_cast<void>(recompiler.SetExecutionCallbacks({}));
        m_State.reset();
    }

    bjit::guest::Address Kernel::allocateContiguous(std::uint32_t size, std::uint32_t alignment)
    {
        if (alignment & (alignment - 1))
        {
            return 0;
        }
        return m_State->Memory.contiguous().allocate(size, 0, 0xFFFFFFFF, alignment, memory::ReadWrite);
    }

    void Kernel::freeContiguous(bjit::guest::Address address) noexcept
    {
        m_State->Memory.contiguous().free(address);
    }

    bjit::guest::Address Kernel::allocatePool(std::uint32_t size)
    {
        return m_State->Memory.pool().allocate(size);
    }

    void Kernel::freePool(bjit::guest::Address address) noexcept
    {
        m_State->Memory.pool().free(address);
    }

    bool Kernel::setEvent(std::uint32_t handle)
    {
        const auto object = m_State->Objects.reference(handle);
        if (!object || object->type() != ObjectType::Event)
        {
            return false;
        }
        m_State->Dispatch.setEvent(object->body());
        return true;
    }

    void Kernel::setEventObject(bjit::guest::Address event)
    {
        m_State->Dispatch.setEvent(event);
    }

    void Kernel::setSpeakers(SpeakerLayout speakers) noexcept
    {
        m_State->HAL.setSpeakers(speakers);
    }

    void Kernel::setLogCategories(LogCategories categories) noexcept
    {
        m_State->Diagnostics.setCategories(categories);
    }

    Result<void> Kernel::start()
    {
        const bjit::xbe::File& image = *m_State->Recompiler.GetExecutable();
        std::uint32_t tlsSize = 0;
        if (const auto& tls = image.GetTLSDirectory())
        {
            const std::uint64_t data = std::uint64_t(tls->DataEnd) - tls->DataStart + tls->ZeroFillSize;
            tlsSize = static_cast<std::uint32_t>((data + s_TLSAlignment - 1) / s_TLSAlignment * s_TLSAlignment) + s_TLSReserve;
        }
        m_State->Threads.setTLSSize(tlsSize);
        const ThreadParameters parameters{
            .StackSize = std::max(image.GetStackCommit(), s_MinimumStackSize),
            .TLSSize = tlsSize,
            .ExtensionSize = 0,
            .UniqueID = m_State->Threads.nextUniqueID(),
            .System = false,
        };
        if (auto dpcs = m_State->Threads.startDPCThread(); !dpcs)
        {
            return dpcs;
        }
        auto thread = m_State->Threads.create(parameters, image.GetEntryPoint(), {}, false);
        if (!thread)
        {
            return std::unexpected(std::move(thread.error()));
        }
        return {};
    }
}

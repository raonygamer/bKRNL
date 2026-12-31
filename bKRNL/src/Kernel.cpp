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
#include "io/HostVolume.hpp"
#include "io/IOExports.hpp"
#include "io/ObjectNamespace.hpp"
#include "memory/MemoryManager.hpp"
#include "objects/ObjectManager.hpp"
#include "rtl/ExceptionDispatcher.hpp"
#include "rtl/RtlExports.hpp"
#include "threads/ThreadManager.hpp"
#include <bkrnl/io/DiscVolume.hpp>
#include <bkrnl/io/OverlayVolume.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <print>

namespace bkrnl
{
    namespace
    {
        /// The smallest stack the title's first thread gets, whatever the image's stack commit.
        constexpr std::uint32_t MinimumStackSize = 0x10000;
        /// What the size of the image's TLS data is rounded up to.
        constexpr std::uint32_t TLSAlignment = 16;
        /// The bytes each thread's TLS takes beyond the image's data, for the pointer XAPI
        /// keeps beside it.
        constexpr std::uint32_t TLSReserve = 4;
    }

    /// The kernel's parts, each made with the parts it uses, which come before it.
    ///
    /// @note Members are destroyed in reverse order: the exports are unbound before the
    ///       objects their functions use go away, and the timer thread stops before the
    ///       dispatcher.
    struct Kernel::State
    {
        /// Makes the parts; Kernel::Attach initializes and binds them.
        ///
        /// @param machine The machine the title is loaded in.
        /// @param options What the kernel serves the title; without a log, lines go to
        ///        standard error.
        State(bjit::guest::Machine& machine, KernelOptions options) :
            Machine(machine),
            Options(std::move(options)),
            Diagnostics(Options.Log ? Options.Log : LogSink([](LogCategory, std::string_view line)
        {
            std::println(stderr, "{}", line);
        }),
                        Options.LogCategories),
            Memory(machine, Diagnostics),
            Objects([this]() -> std::shared_ptr<KernelObject>
        {
            KernelThread* const thread = Threads.GetCurrent();
            return thread ? thread->shared_from_this() : nullptr;
        }),
            Dispatch(machine),
            Timers(Dispatch, DPCs),
            Threads(machine, Memory.GetSystem(), Objects, Dispatch, DPCs, Diagnostics),
            Waits(Dispatch, Timers, DPCs, Objects, Threads, Memory.GetPool()),
            Runtime(Dispatch, Threads, Memory.GetPool(), Diagnostics),
            Exceptions(machine, Threads, Diagnostics),
            HAL(machine, Threads, Diagnostics, SystemSettings{ .Widescreen = Options.Widescreen, .Speakers = Options.Speakers }),
            Sections(machine, Diagnostics),
            IO(Names, Objects, Dispatch, Threads, Memory.GetPool(), Diagnostics),
            Exports(machine, Threads)
        {
        }

        bjit::guest::Machine& Machine; ///< The machine the title is loaded in.
        KernelOptions Options;         ///< What the kernel serves the title.
        Log Diagnostics;               ///< The title's debug output and the kernel's lines.
        MemoryManager Memory;          ///< The console's memory and the memory exports.
        /// The title's handles and named objects; a thread's current object is its KernelThread.
        ObjectManager Objects;
        Dispatcher Dispatch;            ///< Waits on dispatcher objects and signals them.
        DPCQueue DPCs;                  ///< The DPCs queued to run on the DPC thread.
        TimerQueue Timers;              ///< The timers set, which fire their DPCs.
        ThreadManager Threads;          ///< The title's threads and the thread exports.
        DispatcherExports Waits;        ///< The exports for events, waits, timers and DPCs.
        RtlExports Runtime;             ///< The run-time library's exports.
        ExceptionDispatcher Exceptions; ///< Dispatches the title's exceptions to its handlers.
        HalExports HAL;                 ///< The HAL's exports and the console's settings.
        SectionExports Sections;        ///< The exports that load and unload image sections.
        ObjectNamespace Names;          ///< The object namespace: devices, volumes and links.
        IOExports IO;                   ///< The IO manager's exports.
        ExportTable Exports;            ///< Binds the exports to the title's kernel imports.
    };

    LogCategories GetBuiltLogCategories() noexcept
    {
        return Log::Built;
    }

    std::string_view GetVersion() noexcept
    {
        return BKRNL_VERSION;
    }

    Result<Kernel> Kernel::Attach(bjit::guest::Machine& machine, KernelOptions options)
    {
        if (!machine.GetExecutable())
        {
            return bjit::Fail(bjit::ErrorCode::NotLoaded, "the kernel needs a loaded image");
        }
        auto state = std::make_unique<State>(machine, std::move(options));
        State& kernel = *state;
        if (auto initialized = kernel.Memory.Initialize(); !initialized)
        {
            return std::unexpected(std::move(initialized.error()));
        }
        if (!kernel.Memory.IsWriteCombinedMapped())
        {
            kernel.Diagnostics.Write(LogCategory::Diagnostics, "kernel: the host cannot map physical memory twice; its write-combined view is missing");
        }
        kernel.Objects.Initialize(kernel.Memory.GetKernelData());
        kernel.HAL.Initialize(kernel.Memory.GetKernelData());
        kernel.Sections.Initialize();
        std::unique_ptr<Volume> disc;
        if (kernel.Options.Disc)
        {
            disc = std::make_unique<DiscVolume>(kernel.Options.Disc);
        }
        else if (!kernel.Options.DiscRoot.empty())
        {
            disc = std::make_unique<HostVolume>(kernel.Options.DiscRoot, HostVolume::Layout::ReadOnlyFolder);
        }
        if (disc && kernel.Options.DiscFiles)
        {
            disc = std::make_unique<OverlayVolume>(std::move(disc), kernel.Options.DiscFiles);
        }
        kernel.Names.Initialize(kernel.Memory.GetKernelData(), std::move(disc), kernel.Options.StorageRoot);
        auto callbacks = machine.SetExecutionCallbacks({
            .StopRequested = [&kernel]
        {
            kernel.DPCs.Stop();
            kernel.Dispatch.WakeAll();
            kernel.Threads.OnStopRequested();
        },
            .ThreadStopped = [&kernel](const bjit::guest::StopInfo& stop)
        {
            kernel.Threads.OnThreadStopped(stop);
        },
            .ThreadAttached = [&kernel](bjit::guest::ThreadID id)
        {
            return kernel.Threads.OnThreadAttached(id);
        },
            .ThreadDetached = [&kernel](bjit::guest::ThreadID id)
        {
            kernel.Threads.OnThreadDetached(id);
        },
        });
        if (!callbacks)
        {
            return std::unexpected(std::move(callbacks.error()));
        }
        kernel.Memory.BindExports(kernel.Exports);
        kernel.Objects.BindExports(kernel.Exports);
        kernel.Threads.BindExports(kernel.Exports);
        kernel.Waits.Bind(kernel.Exports);
        kernel.Runtime.Bind(kernel.Exports);
        kernel.Exceptions.Bind(kernel.Exports);
        kernel.HAL.Bind(kernel.Exports);
        kernel.Sections.Bind(kernel.Exports);
        BindCryptoExports(kernel.Exports);
        kernel.IO.Bind(kernel.Exports);
        return Kernel(std::move(state));
    }

    Kernel::Kernel(std::unique_ptr<State> kernelState) noexcept :
        state(std::move(kernelState))
    {
    }

    Kernel::~Kernel()
    {
        Detach();
    }

    Kernel::Kernel(Kernel&&) noexcept = default;

    Kernel& Kernel::operator=(Kernel&& other) noexcept
    {
        if (this != &other)
        {
            Detach();
            state = std::move(other.state);
        }
        return *this;
    }

    void Kernel::Detach() noexcept
    {
        if (!state)
        {
            return;
        }
        bjit::guest::Machine& machine = state->Machine;
        machine.RequestStop();
        static_cast<void>(machine.WaitForStop());
        static_cast<void>(machine.SetExecutionCallbacks({}));
        state.reset();
    }

    bjit::guest::Address Kernel::AllocateContiguous(std::uint32_t size, std::uint32_t alignment)
    {
        if (alignment & (alignment - 1))
        {
            return 0;
        }
        return state->Memory.GetContiguous().Allocate(size, 0, 0xFFFFFFFF, alignment, memory::ReadWrite);
    }

    void Kernel::FreeContiguous(bjit::guest::Address address) noexcept
    {
        state->Memory.GetContiguous().Free(address);
    }

    bjit::guest::Address Kernel::AllocatePool(std::uint32_t size)
    {
        return state->Memory.GetPool().Allocate(size);
    }

    void Kernel::FreePool(bjit::guest::Address address) noexcept
    {
        state->Memory.GetPool().Free(address);
    }

    bool Kernel::SetEvent(std::uint32_t handle)
    {
        const auto object = state->Objects.Reference(handle);
        if (!object || object->GetType() != ObjectType::Event)
        {
            return false;
        }
        state->Dispatch.SetEvent(object->GetBody());
        return true;
    }

    void Kernel::SetEventObject(bjit::guest::Address event)
    {
        state->Dispatch.SetEvent(event);
    }

    void Kernel::SetSpeakers(SpeakerLayout speakers) noexcept
    {
        state->HAL.SetSpeakers(speakers);
    }

    void Kernel::SetLogCategories(LogCategories categories) noexcept
    {
        state->Diagnostics.SetCategories(categories);
    }

    Result<void> Kernel::Start()
    {
        const bjit::xbe::File& image = *state->Machine.GetExecutable();
        std::uint32_t tlsSize = 0;
        if (const auto& tls = image.GetTLSDirectory())
        {
            const std::uint64_t data = std::uint64_t(tls->DataEnd) - tls->DataStart + tls->ZeroFillSize;
            tlsSize = static_cast<std::uint32_t>((data + TLSAlignment - 1) / TLSAlignment * TLSAlignment) + TLSReserve;
        }
        state->Threads.SetTLSSize(tlsSize);
        const ThreadParameters parameters{
            .StackSize = std::max(image.GetStackCommit(), MinimumStackSize),
            .TLSSize = tlsSize,
            .ExtensionSize = 0,
            .UniqueID = state->Threads.NextUniqueID(),
            .System = false,
        };
        if (auto dpcs = state->Threads.StartDPCThread(); !dpcs)
        {
            return dpcs;
        }
        auto thread = state->Threads.Create(parameters, image.GetEntryPoint(), {}, false);
        if (!thread)
        {
            return std::unexpected(std::move(thread.error()));
        }
        return {};
    }
}

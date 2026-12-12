#pragma once

#include <bkrnl/DiscImage.hpp>
#include <bkrnl/Export.hpp>
#include <bkrnl/Log.hpp>

#include <bjit/Error.hpp>
#include <bjit/guest/Machine.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string_view>

namespace bkrnl
{
    using bjit::Result;

    BKRNL_API std::string_view version() noexcept;

    // The public name of a kernel export, or empty when no export has the ordinal.
    BKRNL_API std::string_view exportName(std::uint32_t ordinal) noexcept;

    // The speakers the console's audio setting names, which titles read to choose how they
    // mix.
    enum class SpeakerLayout : std::uint8_t
    {
        Stereo,
        Mono,
        // Surround, with Dolby Digital output enabled.
        Surround
    };

    struct KernelOptions
    {
        // The folder the title's disc is in, which it sees as \Device\CdRom0, where Disc is
        // not given.
        std::filesystem::path DiscRoot;
        // The title's disc as an image, which it sees as \Device\CdRom0.
        std::shared_ptr<const DiscImage> Disc;
        // The folder that holds the hard disk's partitions, one subfolder each, named
        // Partition1 to Partition7. Created as the title writes to them. A partition
        // without its folder uses the one named for its drive letter where there is one:
        // E, C, X, Y, Z, F and G.
        std::filesystem::path StorageRoot;
        // Receives the lines of LogCategories, a line at a time, on the thread that writes
        // it. Without one, they go to standard error.
        LogSink Log;
        bkrnl::LogCategories LogCategories = LogCategory::Debug | LogCategory::Diagnostics;
        // The console's widescreen setting, which titles read to choose their aspect ratio.
        bool Widescreen = true;
        // The console's audio setting.
        SpeakerLayout Speakers = SpeakerLayout::Stereo;
    };

    // The Xbox kernel for the title loaded in a bjit::guest::Machine. It binds its exports to the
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
        BKRNL_API static Result<Kernel> attach(bjit::guest::Machine& recompiler, KernelOptions options = {});

        // Stops the title's threads, then unbinds the kernel from the recompiler.
        BKRNL_API ~Kernel();
        BKRNL_API Kernel(Kernel&&) noexcept;
        BKRNL_API Kernel& operator=(Kernel&&) noexcept;
        Kernel(const Kernel&) = delete;
        Kernel& operator=(const Kernel&) = delete;

        // Starts the image's entry point on the title's first thread, as the Xbox does once
        // it has loaded the title. Wait for the title with guest::Machine::WaitForStop.
        BKRNL_API Result<void> start();

        // Title memory for the embedder's replacements of the title's libraries, such as the
        // frame buffers of a graphics library, taken from the console's memory as the title's
        // own allocations are. Safe to call from any thread.
        //
        // Contiguous memory sits in the physical window, at 0x80000000 plus its physical
        // address, aligned to alignment, a power of two of at least a page. Fails with 0.
        BKRNL_API bjit::guest::Address allocateContiguous(std::uint32_t size, std::uint32_t alignment = 0x1000);
        BKRNL_API void freeContiguous(bjit::guest::Address address) noexcept;
        // Pool memory, for small objects the title reads, such as resource headers. Fails
        // with 0.
        BKRNL_API bjit::guest::Address allocatePool(std::uint32_t size);
        BKRNL_API void freePool(bjit::guest::Address address) noexcept;

        // Signals the event the title's handle names, as NtSetEvent does, for replacements
        // that complete the title's requests, such as an audio library's packets. Safe to
        // call from any thread. Fails with false when the handle names no event.
        BKRNL_API bool setEvent(std::uint32_t handle);
        // Sets the KEVENT at event, one the title or its libraries laid out in title memory
        // without a handle, as KeSetEvent does: for replacements that stand in for an
        // interrupt, such as a display's vertical blank. Safe to call from any thread.
        BKRNL_API void setEventObject(bjit::guest::Address event);

        // Sends the lines of the categories given to the log, KernelOptions::Log, and no
        // others, from now on; for categories not built in, see builtLogCategories. Safe to
        // call from any thread.
        BKRNL_API void setLogCategories(LogCategories categories) noexcept;

        // Changes the console's audio setting, as its dashboard would: titles read it as
        // they choose how to mix, most once as they start. Safe to call from any thread.
        BKRNL_API void setSpeakers(SpeakerLayout speakers) noexcept;

    private:
        struct State;

        explicit Kernel(std::unique_ptr<State> state) noexcept;
        void detach() noexcept;

        std::unique_ptr<State> m_State;
    };
}

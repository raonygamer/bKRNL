#pragma once

#include <bkrnl/DiscImage.hpp>
#include <bkrnl/Export.hpp>
#include <bkrnl/Log.hpp>
#include <bkrnl/io/ProvidedFiles.hpp>

#include <bjit/Error.hpp>
#include <bjit/guest/Machine.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string_view>

/// The Xbox kernel, xboxkrnl.exe, for a title running in bJIT: its exports, the kernel objects
/// titles create, and the structures titles read in guest memory, in the kernel's own names.
namespace bkrnl
{
    using bjit::Result;

    /// @return bKRNL's version, as the build names it.
    BKRNL_API std::string_view GetVersion() noexcept;

    /// The public name of a kernel export.
    ///
    /// @param ordinal The export's ordinal.
    /// @return Its name, or empty when no export has the ordinal.
    BKRNL_API std::string_view ExportName(std::uint32_t ordinal) noexcept;

    /// The speakers the console's audio setting names, which titles read to choose how they
    /// mix.
    enum class SpeakerLayout : std::uint8_t
    {
        Stereo, ///< Two speakers.
        Mono,   ///< One speaker.
        /// Surround, with Dolby Digital output enabled.
        Surround
    };

    /// What a kernel serves the title: its disc, its hard disk, its log and the console's
    /// settings.
    struct KernelOptions
    {
        /// The folder the title's disc is in, which it sees as \\Device\\CdRom0, where Disc is
        /// not given.
        std::filesystem::path DiscRoot = {};
        /// The title's disc as an image, which it sees as \\Device\\CdRom0.
        std::shared_ptr<const DiscImage> Disc = {};
        /// Files the title finds on its disc beside those it holds, or in place of them, which
        /// may change while it runs. Without a disc they are not served.
        std::shared_ptr<const ProvidedFiles> DiscFiles = {};
        /// The folder that holds the hard disk's partitions, one subfolder each, named
        /// Partition1 to Partition7.
        ///
        /// They are created as the title writes to them. A partition without its folder uses
        /// the one named for its drive letter where there is one: E, C, X, Y, Z, F and G.
        std::filesystem::path StorageRoot = {};
        /// Receives the lines of LogCategories, a line at a time, on the thread that writes
        /// each. Without one, they go to standard error.
        LogSink Log = {};
        /// The categories the log receives from the start; see Kernel::SetLogCategories.
        bkrnl::LogCategories LogCategories = LogCategory::Debug | LogCategory::Diagnostics;
        /// The console's widescreen setting, which titles read to choose their aspect ratio.
        bool Widescreen = true;
        /// The console's audio setting.
        SpeakerLayout Speakers = SpeakerLayout::Stereo;
    };

    /// The Xbox kernel for the title loaded in a bjit::guest::Machine.
    ///
    /// It binds its exports to the title's kernel imports, lays out and starts the title's
    /// threads, and owns the kernel objects the title creates. Exports it does not implement
    /// stay unbound, so a title that calls one stops with StopReason::KernelCall and the
    /// ordinal.
    class Kernel
    {
    public:
        /// Binds the kernel's exports and takes the machine's execution callbacks.
        ///
        /// @param machine The machine, which must have an image loaded and outlive the
        ///        kernel.
        /// @param options What the kernel serves the title.
        /// @return The kernel; NotLoaded where the machine has no image, or the error of
        ///         laying out kernel memory or of taking the execution callbacks.
        BKRNL_API static Result<Kernel> Attach(bjit::guest::Machine& machine, KernelOptions options = {});

        /// Stops the title's threads, then unbinds the kernel from the machine.
        BKRNL_API ~Kernel();
        /// Takes over another kernel's machine; the other is left empty.
        BKRNL_API Kernel(Kernel&&) noexcept;
        /// Detaches this kernel, as its destructor does, then takes over another's machine.
        ///
        /// @param other The kernel to take over, left empty.
        /// @return This kernel.
        BKRNL_API Kernel& operator=(Kernel&&) noexcept;
        Kernel(const Kernel&) = delete;
        Kernel& operator=(const Kernel&) = delete;

        /// Starts the image's entry point on the title's first thread, as the Xbox does once
        /// it has loaded the title, after the thread that runs DPCs.
        ///
        /// The thread's stack is the image's stack commit, at least 64 KiB, and its TLS takes
        /// the image's TLS data, rounded up to 16 bytes, and a further 4 bytes for XAPI.
        /// Wait for the title with guest::Machine::WaitForStop.
        ///
        /// @return Nothing, or the error of starting either thread.
        BKRNL_API Result<void> Start();

        /// Allocates contiguous title memory for the embedder's replacements of the title's
        /// libraries, such as the frame buffers of a graphics library, taken from the
        /// console's memory as the title's own allocations are.
        ///
        /// It sits in the physical window, at 0x80000000 plus its physical address, and is
        /// readable and writable.
        ///
        /// @param size The bytes wanted.
        /// @param alignment Its alignment: a power of two of at least a page.
        /// @return Its guest address, or 0 where @p alignment is no power of two or the
        ///         console's memory is exhausted.
        /// @note Safe to call from any thread.
        BKRNL_API bjit::guest::Address AllocateContiguous(std::uint32_t size, std::uint32_t alignment = 0x1000);
        /// Frees memory AllocateContiguous returned.
        ///
        /// @param address Its guest address.
        /// @note Safe to call from any thread.
        BKRNL_API void FreeContiguous(bjit::guest::Address address) noexcept;
        /// Allocates pool memory, for small objects the title reads, such as resource
        /// headers.
        ///
        /// @param size The bytes wanted.
        /// @return Its guest address, or 0 where the pool is exhausted.
        /// @note Safe to call from any thread.
        BKRNL_API bjit::guest::Address AllocatePool(std::uint32_t size);
        /// Frees memory AllocatePool returned.
        ///
        /// @param address Its guest address.
        /// @note Safe to call from any thread.
        BKRNL_API void FreePool(bjit::guest::Address address) noexcept;

        /// Signals the event the title's handle names, as NtSetEvent does, for replacements
        /// that complete the title's requests, such as an audio library's packets.
        ///
        /// @param handle The title's handle to the event.
        /// @return Whether it was signalled: false when the handle names no event.
        /// @note Safe to call from any thread.
        BKRNL_API bool SetEvent(std::uint32_t handle);
        /// Sets a KEVENT the title or its libraries laid out in title memory without a
        /// handle, as KeSetEvent does: for replacements that stand in for an interrupt, such
        /// as a display's vertical blank.
        ///
        /// @param event The KEVENT's guest address.
        /// @note Safe to call from any thread.
        BKRNL_API void SetEventObject(bjit::guest::Address event);

        /// Sends the lines of the categories given to the log, KernelOptions::Log, and no
        /// others, from now on.
        ///
        /// @param categories The categories; for those not built in, see
        ///        GetBuiltLogCategories.
        /// @note Safe to call from any thread.
        BKRNL_API void SetLogCategories(LogCategories categories) noexcept;

        /// Changes the console's audio setting, as its dashboard would.
        ///
        /// @param speakers The new setting.
        /// @note Titles read it as they choose how to mix, most only once as they start.
        ///       Safe to call from any thread.
        BKRNL_API void SetSpeakers(SpeakerLayout speakers) noexcept;

    private:
        struct State;

        /// Wraps the state Attach made.
        ///
        /// @param kernelState The attached kernel's state.
        explicit Kernel(std::unique_ptr<State> kernelState) noexcept;
        /// Requests a stop, waits for the title's threads, gives the machine's execution
        /// callbacks back and destroys the state; does nothing where there is none.
        void Detach() noexcept;

        /// The kernel's parts, or null once moved from.
        std::unique_ptr<State> state;
    };
}

#include "Check.hpp"
#include "TemporaryDirectory.hpp"
#include "TitleImage.hpp"

#include <bkrnl/memory/Allocation.hpp>

#include <bjit/guest/Machine.hpp>
#include <bkrnl/Kernel.hpp>
#include <bkrnl/threads/EntryPoints.hpp>

#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <print>
#include <string_view>
#include <thread>
#include <vector>

namespace bkrnl::tests
{
    namespace
    {
        /// Where the test titles record what they saw, 32 bits each, for Marker.
        constexpr bjit::guest::Address Markers = TitleImage::DataAddress + 0x100;

        /// WaitForStop returns the last normal stop. A short title can exit and stop
        /// the DPC thread before that thread even enters its start routine.
        ///
        /// @param stop Outcome reported by the guest dispatcher.
        /// @return True for an exit or a stop at the kernel's DPC entry point only.
        bool IsNormalStop(const bjit::guest::StopInfo& stop)
        {
            return stop.Reason == bjit::guest::StopReason::ThreadExit ||
                   (stop.Reason == bjit::guest::StopReason::Terminated && stop.Registers.EIP == DPCThreadAddress);
        }

        /// Runs a title on the kernel until it stops, its log discarded.
        ///
        /// @param machine The machine, with the title loaded.
        /// @param options What the kernel serves the title; its log is replaced.
        /// @return How the title stopped, or nothing where the kernel did not attach or
        ///         start, or the wait failed.
        std::optional<bjit::guest::StopInfo> Run(bjit::guest::Machine& machine, KernelOptions options = {})
        {
            options.Log = [](LogCategory, std::string_view)
            {
            };
            auto kernel = Kernel::Attach(machine, std::move(options));
            BKRNL_CHECK(kernel);
            if (!kernel || !kernel->Start())
            {
                return std::nullopt;
            }
            auto stop = machine.WaitForStop();
            if (!stop)
                std::println(stderr, "kernel wait: {}", stop.error().Message);
            else if (!IsNormalStop(*stop))
                std::println(stderr, "kernel stop: reason {} thread {} at {:#x}, {}", static_cast<unsigned>(stop->Reason), stop->Thread, stop->Registers.EIP, stop->Instruction);
            return stop ? std::optional(*stop) : std::nullopt;
        }

        /// @param index A marker's index.
        /// @return What the title recorded in it.
        std::uint32_t Marker(std::uint32_t index)
        {
            return bjit::guest::Load<std::uint32_t>(Markers + index * 4);
        }

        /// Checks ExportName against known ordinals and ones without an export.
        const TestCase Names("Export names come from the kernel's ordinal table", []
        {
            BKRNL_CHECK(ExportName(255) == "PsCreateSystemThreadEx");
            BKRNL_CHECK(ExportName(187) == "NtClose");
            BKRNL_CHECK(ExportName(0).empty());
            BKRNL_CHECK(ExportName(1000).empty());
        });

        /// Checks Kernel::Attach fails with NotLoaded on a machine without an image.
        const TestCase NeedsImage("Attaching needs a loaded image", []
        {
            bjit::guest::Machine machine;
            auto kernel = Kernel::Attach(machine);
            BKRNL_CHECK(!kernel && kernel.error().Code == bjit::ErrorCode::NotLoaded);
        });

        /// Checks the embedder's contiguous memory, its write-combined view, pool memory and
        /// events: by handle and laid out inline.
        const TestCase EmbedderMemory("The embedder takes title memory from the kernel", []
        {
            constexpr std::uint8_t Code[] = { 0xC3 }; // ret
            bjit::guest::Machine machine;
            BKRNL_CHECK(machine.LoadXBE(bjit::xbe::File::Parse(TitleImage::Build(Code, {})).value()));
            auto kernel = Kernel::Attach(machine, { .Log = [](LogCategory, std::string_view)
            {
            } });
            BKRNL_CHECK(kernel);
            if (!kernel)
            {
                return;
            }
            const bjit::guest::Address contiguous = kernel->AllocateContiguous(0x5000, 0x10000);
            BKRNL_CHECK(contiguous >= 0x80000000 && contiguous % 0x10000 == 0);
            bjit::guest::Store<std::uint32_t>(contiguous + 0x4FFC, 0x12345678);
            BKRNL_CHECK(bjit::guest::Load<std::uint32_t>(contiguous + 0x4FFC) == 0x12345678);
            // The same memory, write-combined, as the Direct3D library locks it.
            const bjit::guest::Address writeCombined = contiguous - 0x80000000 + 0xF0000000;
            BKRNL_CHECK(bjit::guest::Load<std::uint32_t>(writeCombined + 0x4FFC) == 0x12345678);
            bjit::guest::Store<std::uint32_t>(writeCombined + 0x10, 0xABCD);
            BKRNL_CHECK(bjit::guest::Load<std::uint32_t>(contiguous + 0x10) == 0xABCD);
            BKRNL_CHECK(kernel->AllocateContiguous(0x1000, 0x3000) == 0);
            kernel->FreeContiguous(contiguous);
            BKRNL_CHECK(kernel->AllocateContiguous(0x5000, 0x10000) == contiguous);
            BKRNL_CHECK(bjit::guest::Load<std::uint32_t>(writeCombined + 0x10) == 0);

            const bjit::guest::Address header = kernel->AllocatePool(0x18);
            BKRNL_CHECK(header != 0);
            bjit::guest::Store<std::uint32_t>(header + 0x14, 1);
            kernel->FreePool(header);

            BKRNL_CHECK(!kernel->SetEvent(0));
            BKRNL_CHECK(!kernel->SetEvent(0x1234));

            // An event laid out inline, as a library does: a notification event, not
            // signalled, with an empty wait list.
            const bjit::guest::Address event = kernel->AllocatePool(0x10);
            BKRNL_CHECK(event != 0);
            bjit::guest::Store<std::uint32_t>(event, 0x00040000);
            bjit::guest::Store<std::uint32_t>(event + 4, 0);
            bjit::guest::Store<std::uint32_t>(event + 8, event + 8);
            bjit::guest::Store<std::uint32_t>(event + 12, event + 8);
            kernel->SetEventObject(event);
            BKRNL_CHECK(bjit::guest::Load<std::int32_t>(event + 4) == 1);
            kernel->FreePool(event);
        });

        /// Exercises the shared page budget through the title's memory exports. The GPU
        /// window stays bounded even when a virtual allocation exceeds its capacity.
        const TestCase CommitBudget("Virtual commits can exceed the 64 MiB physical window", []
        {
            // Jump through the three import slots at TitleImage::DataAddress.
            static_assert(TitleImage::DataAddress == 0x12000);
            // clang-format off
            constexpr std::uint8_t Code[] = {
                0xFF, 0x25, 0x00, 0x20, 0x01, 0x00, // MmQueryStatistics
                0xFF, 0x25, 0x04, 0x20, 0x01, 0x00, // NtAllocateVirtualMemory
                0xFF, 0x25, 0x08, 0x20, 0x01, 0x00, // NtFreeVirtualMemory
            };
            // clang-format on
            bjit::guest::Machine machine;
            BKRNL_CHECK(machine.LoadXBE(bjit::xbe::File::Parse(TitleImage::Build(Code, { 181, 184, 199 })).value()));
            auto kernel = Kernel::Attach(machine);
            BKRNL_CHECK(kernel);
            if (!kernel)
            {
                return;
            }
            constexpr bjit::guest::Address Base = Markers + 0x24;
            constexpr bjit::guest::Address Size = Base + 4;
            const auto available = [&machine]
            {
                bjit::guest::Store<std::uint32_t>(Markers, 0x24);
                const auto query = machine.Call(TitleImage::TextAddress, std::array{ Markers });
                BKRNL_CHECK(query.Status == bjit::guest::CallStatus::Returned && query.EAX == 0);
                BKRNL_CHECK(Marker(1) == (1u << 20));
                return Marker(2);
            };
            const std::uint32_t before = available();
            constexpr std::uint32_t Bytes = (64u << 20) + 500 * 1024;
            BKRNL_CHECK(kernel->AllocateContiguous(Bytes) == 0);
            bjit::guest::Store<std::uint32_t>(Base, 0);
            bjit::guest::Store(Size, Bytes);
            const auto commit = machine.Call(TitleImage::TextAddress + 6, std::array{ Base, 0u, Size, memory::Reserve | memory::Commit, memory::ReadWrite });
            const bool committed = commit.Status == bjit::guest::CallStatus::Returned && commit.EAX == 0;
            BKRNL_CHECK(committed);
            if (!committed)
            {
                return;
            }
            BKRNL_CHECK(available() == before - Bytes / 4096);
            bjit::guest::Store<std::uint32_t>(Size, 0);
            const auto release = machine.Call(TitleImage::TextAddress + 12, std::array{ Base, Size, memory::Release });
            BKRNL_CHECK(release.Status == bjit::guest::CallStatus::Returned && release.EAX == 0);
            BKRNL_CHECK(available() == before);
        });

        /// Checks that a host thread calling title code gets an ETHREAD of its own, which it
        /// keeps from call to call.
        const TestCase AttachedThreads("A host thread that calls title code is a kernel thread of its own", []
        {
            // The entry point returns at once; at +1: mov eax, fs:[0x28], the current
            // ETHREAD; ret.
            constexpr std::uint8_t Code[] = { 0xC3, 0x64, 0xA1, 0x28, 0x00, 0x00, 0x00, 0xC3 };
            bjit::guest::Machine machine;
            BKRNL_CHECK(machine.LoadXBE(bjit::xbe::File::Parse(TitleImage::Build(Code, {})).value()));
            auto kernel = Kernel::Attach(machine, { .Log = [](LogCategory, std::string_view)
            {
            } });
            BKRNL_CHECK(kernel);
            if (!kernel)
            {
                return;
            }
            const auto first = machine.Call(TitleImage::TextAddress + 1, {});
            BKRNL_CHECK(first.Status == bjit::guest::CallStatus::Returned && first.EAX >= 0x80000000);
            // The same thread keeps its ETHREAD; another host thread gets its own.
            const auto again = machine.Call(TitleImage::TextAddress + 1, {});
            BKRNL_CHECK(again.Status == bjit::guest::CallStatus::Returned && again.EAX == first.EAX);
            bjit::guest::CallResult other{};
            std::thread([&]
            {
                other = machine.Call(TitleImage::TextAddress + 1, {});
            }).join();
            BKRNL_CHECK(other.Status == bjit::guest::CallStatus::Returned && other.EAX >= 0x80000000 && other.EAX != first.EAX);
        });

        // clang-format off
        /// The code of a title assembled from titles/Exceptions.s: it raises an exception
        /// through two handlers, the outer of which unwinds the inner and resumes past both.
        constexpr std::uint8_t ExceptionsCode[] = {
                0x68, 0x7F, 0x10, 0x01, 0x00, 0x64, 0xFF, 0x35, 0x00, 0x00, 0x00, 0x00,
                0x64, 0x89, 0x25, 0x00, 0x00, 0x00, 0x00, 0x68, 0x62, 0x10, 0x01, 0x00,
                0x64, 0xFF, 0x35, 0x00, 0x00, 0x00, 0x00, 0x64, 0x89, 0x25, 0x00, 0x00,
                0x00, 0x00, 0x83, 0xEC, 0x50, 0xC7, 0x04, 0x24, 0x34, 0x12, 0x00, 0xE0,
                0xC7, 0x44, 0x24, 0x04, 0x01, 0x00, 0x00, 0x00, 0xC7, 0x44, 0x24, 0x08,
                0x00, 0x00, 0x00, 0x00, 0xC7, 0x44, 0x24, 0x0C, 0x00, 0x00, 0x00, 0x00,
                0xC7, 0x44, 0x24, 0x10, 0x00, 0x00, 0x00, 0x00, 0x54, 0xFF, 0x15, 0x00,
                0x20, 0x01, 0x00, 0xC7, 0x05, 0x0C, 0x21, 0x01, 0x00, 0xAD, 0x0B, 0x00,
                0x00, 0xF4, 0x8B, 0x4C, 0x24, 0x04, 0xF7, 0x41, 0x04, 0x06, 0x00, 0x00,
                0x00, 0x74, 0x0A, 0xC7, 0x05, 0x00, 0x21, 0x01, 0x00, 0x03, 0x00, 0x00,
                0x00, 0xB8, 0x01, 0x00, 0x00, 0x00, 0xC3, 0x8B, 0x4C, 0x24, 0x04, 0xF7,
                0x41, 0x04, 0x06, 0x00, 0x00, 0x00, 0x75, 0x3A, 0x8B, 0x01, 0xA3, 0x04,
                0x21, 0x01, 0x00, 0x8B, 0x5C, 0x24, 0x08, 0x6A, 0x00, 0x51, 0x6A, 0x00,
                0x53, 0xFF, 0x15, 0x04, 0x20, 0x01, 0x00, 0x89, 0xDC, 0x64, 0x8F, 0x05,
                0x00, 0x00, 0x00, 0x00, 0x83, 0xC4, 0x04, 0x64, 0xA1, 0x00, 0x00, 0x00,
                0x00, 0xA3, 0x08, 0x21, 0x01, 0x00, 0x68, 0x34, 0x12, 0x00, 0x00, 0xFF,
                0x15, 0x08, 0x20, 0x01, 0x00, 0xF4, 0xB8, 0x01, 0x00, 0x00, 0x00, 0xC3
        };
        // clang-format on

        /// Runs the Exceptions.s title: the inner handler sees the unwind, the outer one the
        /// exception, and the handler chain ends empty.
        const TestCase Exceptions("An exception reaches its handler, which unwinds the frames above it", []
        {
            bjit::guest::Machine machine;
            BKRNL_CHECK(machine.LoadXBE(bjit::xbe::File::Parse(TitleImage::Build(ExceptionsCode, { 302, 312, 258 })).value()));
            const auto stop = Run(machine);
            BKRNL_CHECK(stop && IsNormalStop(*stop));
            // The inner handler saw the unwind, the outer one the exception, and the chain
            // ended empty.
            BKRNL_CHECK(Marker(0) == 3);
            BKRNL_CHECK(Marker(1) == 0xE0001234);
            BKRNL_CHECK(Marker(2) == 0xFFFFFFFF);
            BKRNL_CHECK(Marker(3) == 0);
        });

        // clang-format off
        /// The code of a title assembled from titles/Files.s: it creates a file on partition
        /// 1, writes four bytes, then opens it again under another case and reads them back.
        constexpr std::uint8_t FilesCode[] = {
                0x6A, 0x60, 0x6A, 0x05, 0x6A, 0x00, 0x68, 0x80, 0x00, 0x00, 0x00, 0x6A,
                0x00, 0x68, 0x68, 0x20, 0x01, 0x00, 0x68, 0x40, 0x20, 0x01, 0x00, 0x68,
                0x00, 0x00, 0x10, 0xC0, 0x68, 0x60, 0x20, 0x01, 0x00, 0xFF, 0x15, 0x00,
                0x20, 0x01, 0x00, 0xA3, 0x00, 0x21, 0x01, 0x00, 0x6A, 0x00, 0x6A, 0x04,
                0x68, 0x70, 0x20, 0x01, 0x00, 0x68, 0x68, 0x20, 0x01, 0x00, 0x6A, 0x00,
                0x6A, 0x00, 0x6A, 0x00, 0xFF, 0x35, 0x60, 0x20, 0x01, 0x00, 0xFF, 0x15,
                0x04, 0x20, 0x01, 0x00, 0xA3, 0x04, 0x21, 0x01, 0x00, 0xFF, 0x35, 0x60,
                0x20, 0x01, 0x00, 0xFF, 0x15, 0x0C, 0x20, 0x01, 0x00, 0x6A, 0x60, 0x6A,
                0x01, 0x6A, 0x00, 0x68, 0x80, 0x00, 0x00, 0x00, 0x6A, 0x00, 0x68, 0x68,
                0x20, 0x01, 0x00, 0x68, 0x50, 0x20, 0x01, 0x00, 0x68, 0x00, 0x00, 0x10,
                0x80, 0x68, 0x60, 0x20, 0x01, 0x00, 0xFF, 0x15, 0x00, 0x20, 0x01, 0x00,
                0xA3, 0x08, 0x21, 0x01, 0x00, 0x6A, 0x00, 0x6A, 0x08, 0x68, 0x10, 0x21,
                0x01, 0x00, 0x68, 0x68, 0x20, 0x01, 0x00, 0x6A, 0x00, 0x6A, 0x00, 0x6A,
                0x00, 0xFF, 0x35, 0x60, 0x20, 0x01, 0x00, 0xFF, 0x15, 0x08, 0x20, 0x01,
                0x00, 0xA3, 0x0C, 0x21, 0x01, 0x00, 0xA1, 0x6C, 0x20, 0x01, 0x00, 0xA3,
                0x18, 0x21, 0x01, 0x00, 0x6A, 0x00, 0xFF, 0x15, 0x10, 0x20, 0x01, 0x00,
                0xF4
        };
        // clang-format on

        /// Lays out an OBJECT_ATTRIBUTES that names a file, with its ANSI_STRING and text, in a
        /// title's .data.
        ///
        /// @param data The .data, laid out from TitleImage::DataAddress.
        /// @param attributes Where in it the OBJECT_ATTRIBUTES goes.
        /// @param string Where its ANSI_STRING goes.
        /// @param text Where the name's characters go.
        /// @param name The name.
        void PutName(std::array<std::byte, 0x100>& data, std::size_t attributes, std::size_t string, std::size_t text, std::string_view name)
        {
            const auto put32 = [&](std::size_t offset, std::uint32_t value)
            {
                std::memcpy(data.data() + offset, &value, 4);
            };
            put32(attributes, 0);
            put32(attributes + 4, TitleImage::DataAddress + static_cast<bjit::guest::Address>(string));
            put32(attributes + 8, 0x40);
            const std::uint16_t lengths[2] = { static_cast<std::uint16_t>(name.size()), static_cast<std::uint16_t>(name.size() + 1) };
            std::memcpy(data.data() + string, lengths, 4);
            put32(string + 4, TitleImage::DataAddress + static_cast<bjit::guest::Address>(text));
            std::memcpy(data.data() + text, name.data(), name.size());
        }

        /// Runs the Files.s title, which writes Partition1\\Slot.BIN and reads it back, and
        /// checks the file and what the title read.
        ///
        /// @param folder The folder the partition is in, under a new storage root; made first
        ///        where it is not Partition1, which the kernel makes as the title writes.
        void WriteAndReadBack(std::string_view folder)
        {
            const TemporaryDirectory directory;
            const auto& storage = directory.GetPath();
            if (folder != "Partition1")
            {
                std::filesystem::create_directories(storage / folder);
            }
            std::array<std::byte, 0x100> data{};
            PutName(data, 0x40, 0x80, 0x90, "\\Device\\Harddisk0\\Partition1\\Slot.BIN");
            PutName(data, 0x50, 0x88, 0xC0, "\\device\\harddisk0\\partition1\\slot.bin");
            std::memcpy(data.data() + 0x70, "XBOX", 4);
            bjit::guest::Machine machine;
            BKRNL_CHECK(machine.LoadXBE(bjit::xbe::File::Parse(TitleImage::Build(FilesCode, { 190, 236, 219, 187, 258 }, data)).value()));
            // Where the read lands in memory whose writes are tracked, the kernel reports it.
            // The image's own memory is not reserved through bJIT, so it is not tracked.
            const bjit::guest::Address markerPage = Markers & ~0xFFFu;
            const bool tracked = machine.TrackWrites(markerPage, 0x1000).has_value();
            const auto stop = Run(machine, KernelOptions{ .DiscRoot = {}, .StorageRoot = storage, .Log = {}, .Widescreen = true });
            BKRNL_CHECK(stop && IsNormalStop(*stop));
            if (tracked)
            {
                std::vector<bjit::guest::AddressRange> written;
                BKRNL_CHECK(machine.TakeWrites(markerPage, 0x1000, written));
                BKRNL_CHECK(!written.empty());
            }
            BKRNL_CHECK(Marker(0) == 0);
            BKRNL_CHECK(Marker(1) == 0);
            BKRNL_CHECK(Marker(2) == 0);
            BKRNL_CHECK(Marker(3) == 0);
            BKRNL_CHECK(std::memcmp(bjit::guest::ToPointer<const void>(Markers + 0x10), "XBOX", 4) == 0);
            BKRNL_CHECK(Marker(6) == 4);
            {
                // Closed before the storage goes: Windows deletes no file that is open.
                std::ifstream written(storage / folder / "Slot.BIN", std::ios::binary);
                char contents[5] = {};
                written.read(contents, 4);
                BKRNL_CHECK(std::string_view(contents) == "XBOX");
            }
        }

        /// Runs the Files.s title on a partition in its own folder.
        const TestCase Files("A title writes a file on a partition and reads it back under any case", []
        {
            WriteAndReadBack("Partition1");
        });

        /// Runs the Files.s title on a partition in the folder of its drive letter, E.
        const TestCase LetteredFiles("A partition without its folder uses the one named for its drive letter", []
        {
            WriteAndReadBack("E");
        });
    }
}

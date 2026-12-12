#include "Check.hpp"
#include "TitleImage.hpp"

#include <bjit/guest/Machine.hpp>
#include <bkrnl/Kernel.hpp>

#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string_view>
#include <thread>
#include <vector>

namespace bkrnl::tests
{
    namespace
    {
        constexpr bjit::guest::Address s_Markers = TitleImage::DataAddress + 0x100;

        // Runs a title on the kernel until it stops, then returns how it stopped.
        std::optional<bjit::guest::StopInfo> run(bjit::guest::Machine& recompiler, KernelOptions options = {})
        {
            options.Log = [](LogCategory, std::string_view)
            {
            };
            auto kernel = Kernel::attach(recompiler, std::move(options));
            BKRNL_CHECK(kernel);
            if (!kernel || !kernel->start())
            {
                return std::nullopt;
            }
            auto stop = recompiler.WaitForStop();
            return stop ? std::optional(*stop) : std::nullopt;
        }

        std::uint32_t marker(std::uint32_t index)
        {
            return bjit::guest::Load<std::uint32_t>(s_Markers + index * 4);
        }

        const TestCase s_Names("Export names come from the kernel's ordinal table", []
        {
            BKRNL_CHECK(exportName(255) == "PsCreateSystemThreadEx");
            BKRNL_CHECK(exportName(187) == "NtClose");
            BKRNL_CHECK(exportName(0).empty());
            BKRNL_CHECK(exportName(1000).empty());
        });

        const TestCase s_NeedsImage("Attaching needs a loaded image", []
        {
            bjit::guest::Machine recompiler;
            auto kernel = Kernel::attach(recompiler);
            BKRNL_CHECK(!kernel && kernel.error().Code == bjit::ErrorCode::NotLoaded);
        });

        const TestCase s_EmbedderMemory("The embedder takes title memory from the kernel", []
        {
            constexpr std::uint8_t code[] = { 0xC3 }; // ret
            bjit::guest::Machine recompiler;
            BKRNL_CHECK(recompiler.LoadXBE(bjit::xbe::File::Parse(TitleImage::build(code, {})).value()));
            auto kernel = Kernel::attach(recompiler, { .Log = [](LogCategory, std::string_view)
            {
            } });
            BKRNL_CHECK(kernel);
            if (!kernel)
            {
                return;
            }
            const bjit::guest::Address contiguous = kernel->allocateContiguous(0x5000, 0x10000);
            BKRNL_CHECK(contiguous >= 0x80000000 && contiguous % 0x10000 == 0);
            bjit::guest::Store<std::uint32_t>(contiguous + 0x4FFC, 0x12345678);
            BKRNL_CHECK(bjit::guest::Load<std::uint32_t>(contiguous + 0x4FFC) == 0x12345678);
            // The same memory, write-combined, as the Direct3D library locks it.
            const bjit::guest::Address writeCombined = contiguous - 0x80000000 + 0xF0000000;
            BKRNL_CHECK(bjit::guest::Load<std::uint32_t>(writeCombined + 0x4FFC) == 0x12345678);
            bjit::guest::Store<std::uint32_t>(writeCombined + 0x10, 0xABCD);
            BKRNL_CHECK(bjit::guest::Load<std::uint32_t>(contiguous + 0x10) == 0xABCD);
            BKRNL_CHECK(kernel->allocateContiguous(0x1000, 0x3000) == 0);
            kernel->freeContiguous(contiguous);
            BKRNL_CHECK(kernel->allocateContiguous(0x5000, 0x10000) == contiguous);
            BKRNL_CHECK(bjit::guest::Load<std::uint32_t>(writeCombined + 0x10) == 0);

            const bjit::guest::Address header = kernel->allocatePool(0x18);
            BKRNL_CHECK(header != 0);
            bjit::guest::Store<std::uint32_t>(header + 0x14, 1);
            kernel->freePool(header);

            BKRNL_CHECK(!kernel->setEvent(0));
            BKRNL_CHECK(!kernel->setEvent(0x1234));

            // An event laid out inline, as a library does: a notification event, not
            // signalled, with an empty wait list.
            const bjit::guest::Address event = kernel->allocatePool(0x10);
            BKRNL_CHECK(event != 0);
            bjit::guest::Store<std::uint32_t>(event, 0x00040000);
            bjit::guest::Store<std::uint32_t>(event + 4, 0);
            bjit::guest::Store<std::uint32_t>(event + 8, event + 8);
            bjit::guest::Store<std::uint32_t>(event + 12, event + 8);
            kernel->setEventObject(event);
            BKRNL_CHECK(bjit::guest::Load<std::int32_t>(event + 4) == 1);
            kernel->freePool(event);
        });

        const TestCase s_AttachedThreads("A host thread that calls title code is a kernel thread of its own", []
        {
            // The entry point returns at once; at +1: mov eax, fs:[0x28], the current
            // ETHREAD; ret.
            constexpr std::uint8_t code[] = { 0xC3, 0x64, 0xA1, 0x28, 0x00, 0x00, 0x00, 0xC3 };
            bjit::guest::Machine recompiler;
            BKRNL_CHECK(recompiler.LoadXBE(bjit::xbe::File::Parse(TitleImage::build(code, {})).value()));
            auto kernel = Kernel::attach(recompiler, { .Log = [](LogCategory, std::string_view)
            {
            } });
            BKRNL_CHECK(kernel);
            if (!kernel)
            {
                return;
            }
            const auto first = recompiler.Call(TitleImage::TextAddress + 1, {});
            BKRNL_CHECK(first.Status == bjit::guest::CallStatus::Returned && first.EAX >= 0x80000000);
            // The same thread keeps its ETHREAD; another host thread gets its own.
            const auto again = recompiler.Call(TitleImage::TextAddress + 1, {});
            BKRNL_CHECK(again.Status == bjit::guest::CallStatus::Returned && again.EAX == first.EAX);
            bjit::guest::CallResult other{};
            std::thread([&]
            {
                other = recompiler.Call(TitleImage::TextAddress + 1, {});
            }).join();
            BKRNL_CHECK(other.Status == bjit::guest::CallStatus::Returned && other.EAX >= 0x80000000 && other.EAX != first.EAX);
        });

        // Assembled from titles/Exceptions.s: raises an exception through two handlers, the
        // outer of which unwinds the inner and resumes past both.
        // clang-format off
        constexpr std::uint8_t s_ExceptionsCode[] = {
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

        const TestCase s_Exceptions("An exception reaches its handler, which unwinds the frames above it", []
        {
            bjit::guest::Machine recompiler;
            BKRNL_CHECK(recompiler.LoadXBE(bjit::xbe::File::Parse(TitleImage::build(s_ExceptionsCode, { 302, 312, 258 })).value()));
            const auto stop = run(recompiler);
            BKRNL_CHECK(stop && stop->Reason == bjit::guest::StopReason::ThreadExit);
            // The inner handler saw the unwind, the outer one the exception, and the chain
            // ended empty.
            BKRNL_CHECK(marker(0) == 3);
            BKRNL_CHECK(marker(1) == 0xE0001234);
            BKRNL_CHECK(marker(2) == 0xFFFFFFFF);
            BKRNL_CHECK(marker(3) == 0);
        });

        // Assembled from titles/Files.s: creates a file on partition 1, writes four bytes,
        // then opens it again under another case and reads them back.
        // clang-format off
        constexpr std::uint8_t s_FilesCode[] = {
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

        void putName(std::array<std::byte, 0x100>& data, std::size_t attributes, std::size_t string, std::size_t text, std::string_view name)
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

        // Runs the title that writes Partition1\Slot.BIN and reads it back, on a hard disk
        // whose partition is in folder, made first where it is not Partition1.
        void writeAndReadBack(std::string_view folder)
        {
            const std::filesystem::path storage = std::filesystem::temp_directory_path() / "bkrnl-tests-storage";
            std::filesystem::remove_all(storage);
            if (folder != "Partition1")
            {
                std::filesystem::create_directories(storage / folder);
            }
            std::array<std::byte, 0x100> data{};
            putName(data, 0x40, 0x80, 0x90, "\\Device\\Harddisk0\\Partition1\\Slot.BIN");
            putName(data, 0x50, 0x88, 0xC0, "\\device\\harddisk0\\partition1\\slot.bin");
            std::memcpy(data.data() + 0x70, "XBOX", 4);
            bjit::guest::Machine recompiler;
            BKRNL_CHECK(recompiler.LoadXBE(bjit::xbe::File::Parse(TitleImage::build(s_FilesCode, { 190, 236, 219, 187, 258 }, data)).value()));
            // Where the read lands in memory whose writes are tracked, the kernel reports it.
            // The image's own memory is not reserved through bJIT, so it is not tracked.
            const bjit::guest::Address markerPage = s_Markers & ~0xFFFu;
            const bool tracked = recompiler.TrackWrites(markerPage, 0x1000).has_value();
            const auto stop = run(recompiler, KernelOptions{ .DiscRoot = {}, .StorageRoot = storage, .Log = {}, .Widescreen = true });
            BKRNL_CHECK(stop && stop->Reason == bjit::guest::StopReason::ThreadExit);
            if (tracked)
            {
                std::vector<bjit::guest::AddressRange> written;
                BKRNL_CHECK(recompiler.TakeWrites(markerPage, 0x1000, written));
                BKRNL_CHECK(!written.empty());
            }
            BKRNL_CHECK(marker(0) == 0);
            BKRNL_CHECK(marker(1) == 0);
            BKRNL_CHECK(marker(2) == 0);
            BKRNL_CHECK(marker(3) == 0);
            BKRNL_CHECK(std::memcmp(bjit::guest::ToPointer<const void>(s_Markers + 0x10), "XBOX", 4) == 0);
            BKRNL_CHECK(marker(6) == 4);
            {
                // Closed before the storage goes: Windows deletes no file that is open.
                std::ifstream written(storage / folder / "Slot.BIN", std::ios::binary);
                char contents[5] = {};
                written.read(contents, 4);
                BKRNL_CHECK(std::string_view(contents) == "XBOX");
            }
            std::filesystem::remove_all(storage);
        }

        const TestCase s_Files("A title writes a file on a partition and reads it back under any case", []
        {
            writeAndReadBack("Partition1");
        });

        const TestCase s_LetteredFiles("A partition without its folder uses the one named for its drive letter", []
        {
            writeAndReadBack("E");
        });
    }
}

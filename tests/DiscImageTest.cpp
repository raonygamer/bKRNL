#include "Check.hpp"

#include "io/DiscVolume.hpp"

#include <bkrnl/DiscImage.hpp>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace bkrnl::tests
{
    namespace
    {
        constexpr std::uint32_t Sector = 2048;
        // Where a whole XGD3 disc's game volume starts.
        constexpr std::uint64_t DiscVolumeOffset = 0x2080000;
        constexpr std::uint32_t IntroSize = 3000;

        void put16(std::vector<std::uint8_t>& image, std::size_t offset, std::uint16_t value)
        {
            std::memcpy(image.data() + offset, &value, sizeof(value));
        }

        void put32(std::vector<std::uint8_t>& image, std::size_t offset, std::uint32_t value)
        {
            std::memcpy(image.data() + offset, &value, sizeof(value));
        }

        // Writes a directory entry at offset in a directory's sector; returns the next free
        // offset, 4-byte aligned.
        std::size_t putEntry(std::vector<std::uint8_t>& image, std::size_t offset, std::uint16_t left, std::uint16_t right, std::uint32_t sector, std::uint32_t size, bool directory, std::string_view name)
        {
            put16(image, offset, left);
            put16(image, offset + 2, right);
            put32(image, offset + 4, sector);
            put32(image, offset + 8, size);
            image[offset + 12] = directory ? 0x10 : 0x20;
            image[offset + 13] = static_cast<std::uint8_t>(name.size());
            std::memcpy(image.data() + offset + 14, name.data(), name.size());
            return (offset + 14 + name.size() + 3) & ~std::size_t{ 3 };
        }

        std::uint8_t introByte(std::size_t index)
        {
            return static_cast<std::uint8_t>(index * 7 + 3);
        }

        // An XDVDFS volume: the root holds b.txt, default.xbe and Media, whose tree is rooted
        // at default.xbe, and Media holds Intro.xmv, which spans two sectors.
        std::vector<std::uint8_t> buildVolume()
        {
            std::vector<std::uint8_t> image(40 * Sector, 0);
            const std::size_t descriptor = 32 * Sector;
            std::memcpy(image.data() + descriptor, "MICROSOFT*XBOX*MEDIA", 20);
            std::memcpy(image.data() + descriptor + 0x7EC, "MICROSOFT*XBOX*MEDIA", 20);
            put32(image, descriptor + 0x14, 33);
            put32(image, descriptor + 0x18, Sector);
            const std::size_t root = 33 * Sector;
            std::fill(image.begin() + static_cast<std::ptrdiff_t>(root), image.begin() + static_cast<std::ptrdiff_t>(root + Sector), 0xFF);
            // default.xbe at 0, b.txt at 0x20 to its left, Media at 0x40 to its right.
            putEntry(image, root, 0x20 / 4, 0x40 / 4, 35, 4, false, "default.xbe");
            putEntry(image, root + 0x20, 0, 0, 36, 5, false, "b.txt");
            putEntry(image, root + 0x40, 0, 0, 34, Sector, true, "Media");
            const std::size_t media = 34 * Sector;
            std::fill(image.begin() + static_cast<std::ptrdiff_t>(media), image.begin() + static_cast<std::ptrdiff_t>(media + Sector), 0xFF);
            putEntry(image, media, 0, 0, 37, IntroSize, false, "Intro.xmv");
            std::memcpy(image.data() + 35 * Sector, "XBEH", 4);
            std::memcpy(image.data() + 36 * Sector, "hello", 5);
            for (std::size_t i = 0; i < IntroSize; i++)
            {
                image[37 * Sector + i] = introByte(i);
            }
            return image;
        }

        // Writes volume into a new file at offset, the rest of the file left as zeros.
        std::filesystem::path writeImage(std::string_view name, const std::vector<std::uint8_t>& volume, std::uint64_t offset)
        {
            const std::filesystem::path path = std::filesystem::temp_directory_path() / std::format("bkrnl-{}-{}.iso", name, reinterpret_cast<std::uintptr_t>(&volume));
            std::ofstream file(path, std::ios::binary | std::ios::trunc);
            file.seekp(static_cast<std::streamoff>(offset));
            file.write(reinterpret_cast<const char*>(volume.data()), static_cast<std::streamsize>(volume.size()));
            return path;
        }

        void checkImage(const std::filesystem::path& path)
        {
            const auto image = DiscImage::open(path);
            BKRNL_CHECK(image);
            if (!image)
            {
                return;
            }
            const auto executable = (*image)->readFile("DEFAULT.XBE");
            BKRNL_CHECK(executable && executable->size() == 4 && std::memcmp(executable->data(), "XBEH", 4) == 0);
            const auto intro = (*image)->readFile("media/intro.xmv");
            BKRNL_CHECK(intro && intro->size() == IntroSize && std::to_integer<std::uint8_t>((*intro)[2999]) == introByte(2999));
            BKRNL_CHECK(!(*image)->readFile("missing.bin"));
            BKRNL_CHECK(!(*image)->readFile("Media"));

            const DiscVolume volume(*image);
            BKRNL_CHECK(volume.readOnly());
            const auto listing = volume.list({});
            BKRNL_CHECK(listing && listing->size() == 3);
            if (listing && listing->size() == 3)
            {
                BKRNL_CHECK((*listing)[0].Name == "b.txt" && (*listing)[1].Name == "default.xbe" && (*listing)[2].Name == "Media");
                BKRNL_CHECK((*listing)[2].Status.Directory && (*listing)[1].Status.Size == 4);
            }
            const auto status = volume.status("Media\\INTRO.xmv");
            BKRNL_CHECK(status && !status->Directory && status->Size == IntroSize && status->ReadOnly);
            BKRNL_CHECK(volume.status("Media\\none").error() == host::FileError::NotFound);
            BKRNL_CHECK(volume.status("none\\none").error() == host::FileError::PathNotFound);
            BKRNL_CHECK(!volume.open("b.txt", host::OpenMode::Existing, true, false));
            BKRNL_CHECK(!volume.open("new.txt", host::OpenMode::New, false, false));
            BKRNL_CHECK(!volume.createDirectory("New"));
            // Reads cross the sector boundary and stop at the file's end.
            const auto file = volume.open("Media\\Intro.xmv", host::OpenMode::Existing, false, false);
            BKRNL_CHECK(file);
            if (file)
            {
                std::byte buffer[100];
                const auto read = (*file)->read(Sector - 50, buffer);
                BKRNL_CHECK(read && *read == 100 && std::to_integer<std::uint8_t>(buffer[0]) == introByte(Sector - 50) && std::to_integer<std::uint8_t>(buffer[99]) == introByte(Sector + 49));
                const auto tail = (*file)->read(IntroSize - 10, buffer);
                BKRNL_CHECK(tail && *tail == 10);
                const auto past = (*file)->read(IntroSize, buffer);
                BKRNL_CHECK(past && *past == 0);
            }
        }

        const TestCase s_ExtractedImage("A disc image of the game's volume alone reads by any case, streams and is read-only", []
        {
            const std::filesystem::path path = writeImage("xiso", buildVolume(), 0);
            checkImage(path);
            std::filesystem::remove(path);
        });

        const TestCase s_WholeDiscImage("A whole disc's image is read from its game volume", []
        {
            const std::filesystem::path path = writeImage("redump", buildVolume(), DiscVolumeOffset);
            checkImage(path);
            std::filesystem::remove(path);
        });

        const TestCase s_NotAnImage("A file without an Xbox volume is not a disc image", []
        {
            const std::filesystem::path path = writeImage("plain", std::vector<std::uint8_t>(64 * Sector, 0x41), 0);
            const auto image = DiscImage::open(path);
            BKRNL_CHECK(!image && image.error().Code == bjit::ErrorCode::InvalidImage);
            std::filesystem::remove(path);
            BKRNL_CHECK(!DiscImage::open(path));
        });
    }
}

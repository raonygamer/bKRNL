#include "Check.hpp"
#include "TemporaryDirectory.hpp"

#include <bkrnl/io/DiscVolume.hpp>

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
        constexpr std::uint32_t Sector = 2048; ///< The bytes of a disc sector.
        /// Where a whole XGD3 disc's game volume starts.
        constexpr std::uint64_t DiscVolumeOffset = 0x2080000;
        constexpr std::uint32_t IntroSize = 3000; ///< The bytes of Media\\Intro.xmv, more than a sector.

        /// Writes a 16-bit little-endian value into the image.
        ///
        /// @param image The image.
        /// @param offset Where in it.
        /// @param value The value.
        void Put16(std::vector<std::uint8_t>& image, std::size_t offset, std::uint16_t value)
        {
            std::memcpy(image.data() + offset, &value, sizeof(value));
        }

        /// Writes a 32-bit little-endian value into the image.
        ///
        /// @param image The image.
        /// @param offset Where in it.
        /// @param value The value.
        void Put32(std::vector<std::uint8_t>& image, std::size_t offset, std::uint32_t value)
        {
            std::memcpy(image.data() + offset, &value, sizeof(value));
        }

        /// Writes an XDVDFS directory entry into a directory's sector.
        ///
        /// @param image The image.
        /// @param offset Where in it the entry goes.
        /// @param left The entry left of it in the directory's tree, in 4-byte units from
        ///        the sector's start, or 0.
        /// @param right The entry right of it, likewise.
        /// @param sector The sector the file's data or the directory's entries start at.
        /// @param size The file's bytes, or the directory's entries' bytes.
        /// @param directory Whether it is a directory, else a normal file.
        /// @param name Its name.
        /// @return The next free offset, 4-byte aligned.
        std::size_t PutEntry(std::vector<std::uint8_t>& image, std::size_t offset, std::uint16_t left, std::uint16_t right, std::uint32_t sector, std::uint32_t size, bool directory, std::string_view name)
        {
            Put16(image, offset, left);
            Put16(image, offset + 2, right);
            Put32(image, offset + 4, sector);
            Put32(image, offset + 8, size);
            image[offset + 12] = directory ? 0x10 : 0x20;
            image[offset + 13] = static_cast<std::uint8_t>(name.size());
            std::memcpy(image.data() + offset + 14, name.data(), name.size());
            return (offset + 14 + name.size() + 3) & ~std::size_t{ 3 };
        }

        /// @param index A byte's index in Intro.xmv.
        /// @return The byte there, which differs from its neighbours, so a misplaced read
        ///         shows.
        std::uint8_t IntroByte(std::size_t index)
        {
            return static_cast<std::uint8_t>(index * 7 + 3);
        }

        /// Builds an XDVDFS volume: the root holds b.txt, default.xbe and Media, whose tree is
        /// rooted at default.xbe, and Media holds Intro.xmv, which spans two sectors.
        ///
        /// @return The volume's bytes.
        std::vector<std::uint8_t> BuildVolume()
        {
            std::vector<std::uint8_t> image(40 * Sector, 0);
            const std::size_t descriptor = 32 * Sector;
            std::memcpy(image.data() + descriptor, "MICROSOFT*XBOX*MEDIA", 20);
            std::memcpy(image.data() + descriptor + 0x7EC, "MICROSOFT*XBOX*MEDIA", 20);
            Put32(image, descriptor + 0x14, 33);
            Put32(image, descriptor + 0x18, Sector);
            const std::size_t root = 33 * Sector;
            std::fill(image.begin() + static_cast<std::ptrdiff_t>(root), image.begin() + static_cast<std::ptrdiff_t>(root + Sector), 0xFF);
            // default.xbe at 0, b.txt at 0x20 to its left, Media at 0x40 to its right.
            PutEntry(image, root, 0x20 / 4, 0x40 / 4, 35, 4, false, "default.xbe");
            PutEntry(image, root + 0x20, 0, 0, 36, 5, false, "b.txt");
            PutEntry(image, root + 0x40, 0, 0, 34, Sector, true, "Media");
            const std::size_t media = 34 * Sector;
            std::fill(image.begin() + static_cast<std::ptrdiff_t>(media), image.begin() + static_cast<std::ptrdiff_t>(media + Sector), 0xFF);
            PutEntry(image, media, 0, 0, 37, IntroSize, false, "Intro.xmv");
            std::memcpy(image.data() + 35 * Sector, "XBEH", 4);
            std::memcpy(image.data() + 36 * Sector, "hello", 5);
            for (std::size_t i = 0; i < IntroSize; i++)
            {
                image[37 * Sector + i] = IntroByte(i);
            }
            return image;
        }

        /// Writes a volume into a new file in the temporary directory, the rest of the file
        /// left as zeros.
        ///
        /// @param directory Test directory that owns the image.
        /// @param name Part of the file's name.
        /// @param volume The volume's bytes.
        /// @param offset Where in the file the volume starts.
        /// @return The image's path.
        std::filesystem::path WriteImage(const TemporaryDirectory& directory, std::string_view name, const std::vector<std::uint8_t>& volume, std::uint64_t offset)
        {
            const std::filesystem::path path = directory.GetPath() / std::format("{}.iso", name);
            std::ofstream file(path, std::ios::binary | std::ios::trunc);
            file.seekp(static_cast<std::streamoff>(offset));
            file.write(reinterpret_cast<const char*>(volume.data()), static_cast<std::streamsize>(volume.size()));
            return path;
        }

        /// Checks a disc image of BuildVolume's volume: that DiscImage reads its files by any
        /// case, and that DiscVolume lists, describes and reads them across sectors and up to
        /// their end, and refuses writes.
        ///
        /// @param path The image's file.
        void CheckImage(const std::filesystem::path& path)
        {
            const auto image = DiscImage::Open(path);
            BKRNL_CHECK(image);
            if (!image)
            {
                return;
            }
            const std::vector<std::string> files = { "b.txt", "default.xbe", "Media/Intro.xmv" };
            BKRNL_CHECK((*image)->ListFiles() == files);
            const auto executable = (*image)->ReadFile("DEFAULT.XBE");
            BKRNL_CHECK(executable && executable->size() == 4 && std::memcmp(executable->data(), "XBEH", 4) == 0);
            const auto intro = (*image)->ReadFile("media/intro.xmv");
            BKRNL_CHECK(intro && intro->size() == IntroSize && std::to_integer<std::uint8_t>((*intro)[2999]) == IntroByte(2999));
            BKRNL_CHECK(!(*image)->ReadFile("missing.bin"));
            BKRNL_CHECK(!(*image)->ReadFile("Media"));

            const DiscVolume volume(*image);
            BKRNL_CHECK(volume.IsReadOnly());
            const auto listing = volume.List({});
            BKRNL_CHECK(listing && listing->size() == 3);
            if (listing && listing->size() == 3)
            {
                BKRNL_CHECK((*listing)[0].Name == "b.txt" && (*listing)[1].Name == "default.xbe" && (*listing)[2].Name == "Media");
                BKRNL_CHECK((*listing)[2].Status.Directory && (*listing)[1].Status.Size == 4);
            }
            const auto status = volume.Status("Media\\INTRO.xmv");
            BKRNL_CHECK(status && !status->Directory && status->Size == IntroSize && status->ReadOnly);
            BKRNL_CHECK(volume.Status("Media\\none").error() == host::FileError::NotFound);
            BKRNL_CHECK(volume.Status("none\\none").error() == host::FileError::PathNotFound);
            BKRNL_CHECK(!volume.Open("b.txt", host::OpenMode::Existing, true, false));
            BKRNL_CHECK(!volume.Open("new.txt", host::OpenMode::New, false, false));
            BKRNL_CHECK(!volume.MakeDirectory("New"));
            // Reads cross the sector boundary and stop at the file's end.
            const auto file = volume.Open("Media\\Intro.xmv", host::OpenMode::Existing, false, false);
            BKRNL_CHECK(file);
            if (file)
            {
                std::byte buffer[100];
                const auto read = (*file)->Read(Sector - 50, buffer);
                BKRNL_CHECK(read && *read == 100 && std::to_integer<std::uint8_t>(buffer[0]) == IntroByte(Sector - 50) && std::to_integer<std::uint8_t>(buffer[99]) == IntroByte(Sector + 49));
                const auto tail = (*file)->Read(IntroSize - 10, buffer);
                BKRNL_CHECK(tail && *tail == 10);
                const auto past = (*file)->Read(IntroSize, buffer);
                BKRNL_CHECK(past && *past == 0);
            }
        }

        /// Checks an image of the game volume alone, as extract tools write it.
        const TestCase ExtractedImage("A disc image of the game's volume alone reads by any case, streams and is read-only", []
        {
            const TemporaryDirectory directory;
            const std::filesystem::path path = WriteImage(directory, "xiso", BuildVolume(), 0);
            CheckImage(path);
        });

        /// Checks an image of a whole disc, its game volume at DiscVolumeOffset.
        const TestCase WholeDiscImage("A whole disc's image is read from its game volume", []
        {
            const TemporaryDirectory directory;
            const std::filesystem::path path = WriteImage(directory, "redump", BuildVolume(), DiscVolumeOffset);
            CheckImage(path);
        });

        /// Checks that DiscImage::Open refuses a file without an Xbox volume, and a file that
        /// does not exist.
        const TestCase NotAnImage("A file without an Xbox volume is not a disc image", []
        {
            const TemporaryDirectory directory;
            const std::filesystem::path path = WriteImage(directory, "plain", std::vector<std::uint8_t>(64 * Sector, 0x41), 0);
            const auto image = DiscImage::Open(path);
            BKRNL_CHECK(!image && image.error().Code == bjit::ErrorCode::InvalidImage);
            BKRNL_CHECK(!DiscImage::Open(path));
        });
    }
}

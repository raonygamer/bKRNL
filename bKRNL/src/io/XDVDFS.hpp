#pragma once

#include <bkrnl/host/HostFile.hpp>

#include <bjit/Error.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

/// XDVDFS, the file system of Xbox game discs, read from an image of one.
namespace bkrnl::xdvdfs
{
    /// The bytes of a disc sector, the unit entries' data is placed in.
    inline constexpr std::uint32_t SectorSize = 2048;

    /// A file or directory on the disc. Its data is SectorSize-aligned and contiguous.
    struct Entry
    {
        std::string Name;     ///< Its name, as the disc spells it; empty for the root.
        std::uint32_t Sector; ///< The sector its data starts at, from the volume's start.
        std::uint64_t Size;   ///< Its data's size in bytes; a directory's is its entries'.
        bool Directory;       ///< Whether it is a directory.
        /// Where a directory's children start in FileSystem::children, which lists them in
        /// the order the disc sorts them.
        std::uint32_t FirstChild = 0;
        std::uint32_t ChildCount = 0; ///< How many children a directory has.
    };

    /// The file system of an image: either XDVDFS alone, as extract-xiso makes images, or a
    /// whole dual-layer disc, with the video partition before the game's.
    ///
    /// Its directories are read once, as it is mounted, into an index found by path at once;
    /// its files are read where they lie.
    ///
    /// @note Immutable once mounted, so thread-safe.
    class FileSystem
    {
    public:
        /// Opens an image and reads its directories.
        ///
        /// @param path The image's host path.
        /// @return The mounted file system; FileNotReadable where the image cannot be opened or
        ///         read, InvalidImage where no volume descriptor is found at any known volume
        ///         offset or a directory is malformed.
        static bjit::Result<std::unique_ptr<FileSystem>> Mount(const std::filesystem::path& path);

        /// Finds an entry by path.
        ///
        /// @param relative Its components, '\'- or '/'-separated and matched without regard to
        ///        case.
        /// @return The entry, the root for an empty path, or null where there is none.
        const Entry* Find(std::string_view relative) const;

        /// Lists a directory.
        ///
        /// @param directory An entry of this file system.
        /// @return Its children's indices, for EntryAt, in the order the disc sorts them; empty
        ///         for a file.
        std::span<const std::uint32_t> Children(const Entry& directory) const noexcept
        {
            return std::span(children).subspan(directory.FirstChild, directory.ChildCount);
        }

        /// Gives an entry by index.
        ///
        /// @param index The entry's index, as Children gives it, which must be in range; 0 is
        ///        the root.
        /// @return The entry.
        const Entry& EntryAt(std::uint32_t index) const noexcept
        {
            return entries[index];
        }

        /// Reads from a file.
        ///
        /// @param file The file's entry.
        /// @param offset Where in the file to start.
        /// @param buffer Where to put the bytes.
        /// @return The bytes read, fewer than asked at the file's end and 0 past it;
        ///         IsDirectory for a directory, or the host's error reading the image.
        host::FileResult<std::size_t> Read(const Entry& file, std::uint64_t offset, std::span<std::byte> buffer) const;

        /// @return The volume's time, in 100 ns units since 1601, which its files take as
        ///         theirs.
        std::int64_t GetCreationTime() const noexcept
        {
            return creationTime;
        }

        /// @return The bytes the volume spans in the image, from its start to the image's end.
        std::uint64_t GetCapacity() const noexcept
        {
            return capacity;
        }

    private:
        /// Makes a file system with no entries yet, which Mount fills.
        ///
        /// @param imageFile The open image.
        /// @param volumeStart Where the volume starts in the image.
        FileSystem(host::File imageFile, std::uint64_t volumeStart) noexcept :
            image(std::move(imageFile)),
            base(volumeStart)
        {
        }

        /// Reads the tree of entries of a directory, appending them, those below them, and
        /// their paths.
        ///
        /// @param index The directory's index in entries.
        /// @param prefix Its lower-cased path, empty for the root.
        /// @param depth How deep it is below the root.
        /// @return Whether it was read; false where it is malformed, cannot be read, is
        ///         deeper than MaxDepth or larger than MaxDirectorySize.
        bool ReadDirectory(std::uint32_t index, const std::string& prefix, std::uint32_t depth);

        host::File image;              ///< The open image.
        std::uint64_t base;            ///< Where the volume starts in the image.
        std::uint64_t capacity = 0;    ///< The bytes from the volume's start to the image's end.
        std::int64_t creationTime = 0; ///< The volume descriptor's time, in 100 ns units since 1601.
        std::vector<Entry> entries;    ///< Every entry, the root first.
        /// Every directory's children's indices in entries, each directory's together.
        std::vector<std::uint32_t> children;
        /// The index in entries of each lower-cased, '\'-separated path below the root.
        std::unordered_map<std::string, std::uint32_t> paths;
    };

    /// Lower-cases ASCII letters, as XDVDFS compares names.
    ///
    /// @param text The name.
    /// @return It with A to Z lower-cased; other bytes unchanged.
    std::string Lowered(std::string_view text);
}

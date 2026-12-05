#pragma once

#include "host/HostFile.hpp"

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

// XDVDFS, the file system of Xbox game discs, read from an image of one.
namespace bkrnl::xdvdfs
{
    inline constexpr std::uint32_t SectorSize = 2048;

    // A file or directory on the disc. Its data is SectorSize-aligned and contiguous.
    struct Entry
    {
        std::string Name;
        std::uint32_t Sector;
        std::uint64_t Size;
        bool Directory;
        // A directory's children, as FileSystem::children gives them, sorted as the disc
        // sorts them.
        std::uint32_t FirstChild = 0;
        std::uint32_t ChildCount = 0;
    };

    // The file system of an image: either XDVDFS alone, as extract-xiso makes images, or a
    // whole dual-layer disc, with the video partition before the game's. Its directories
    // are read once, as it is mounted, into an index found by path at once; its files are
    // read where they lie. Immutable once mounted, so thread-safe.
    class FileSystem
    {
    public:
        static bjit::Result<std::unique_ptr<FileSystem>> mount(const std::filesystem::path& path);

        // The entry at relative, its components '\'-separated and matched without regard to
        // case; the root for an empty path. Null where there is none.
        const Entry* find(std::string_view relative) const;

        std::span<const std::uint32_t> children(const Entry& directory) const noexcept
        {
            return std::span(m_Children).subspan(directory.FirstChild, directory.ChildCount);
        }

        const Entry& entry(std::uint32_t index) const noexcept
        {
            return m_Entries[index];
        }

        // Reads from file at offset, returning the bytes read: fewer than asked at its end.
        host::FileResult<std::size_t> read(const Entry& file, std::uint64_t offset, std::span<std::byte> buffer) const;

        // The volume's time, in 100 ns units since 1601, which its files take as theirs.
        std::int64_t creationTime() const noexcept
        {
            return m_CreationTime;
        }

        // The bytes the volume spans in the image.
        std::uint64_t capacity() const noexcept
        {
            return m_Capacity;
        }

    private:
        FileSystem(host::File image, std::uint64_t base) noexcept :
            m_Image(std::move(image)),
            m_Base(base)
        {
        }

        // Reads the tree of entries of the directory at index, whose lower-cased path is
        // prefix, appending them and those below; false where it is malformed.
        bool readDirectory(std::uint32_t index, const std::string& prefix, std::uint32_t depth);

        host::File m_Image;
        // Where the volume starts in the image.
        std::uint64_t m_Base;
        std::uint64_t m_Capacity = 0;
        std::int64_t m_CreationTime = 0;
        // The root first.
        std::vector<Entry> m_Entries;
        std::vector<std::uint32_t> m_Children;
        // Lower-cased paths below the root, '\'-separated.
        std::unordered_map<std::string, std::uint32_t> m_Paths;
    };

    // Lower-cases ASCII letters, as XDVDFS compares names.
    std::string lowered(std::string_view text);
}

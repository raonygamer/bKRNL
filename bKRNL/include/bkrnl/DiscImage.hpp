#pragma once

#include <bkrnl/Export.hpp>

#include <bjit/Error.hpp>

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string_view>
#include <vector>

namespace bkrnl
{
    namespace xdvdfs
    {
        class FileSystem;
    }

    // An Xbox game disc read from an image of it: one of the game's volume alone, as
    // extract-xiso makes them, or of the whole disc, as redump's are. The kernel reads the
    // title's files from it as \Device\CdRom0, where KernelOptions::Disc gives it; an
    // embedder reads files from it as well, such as the title's executable. Read-only and
    // thread-safe.
    class DiscImage
    {
    public:
        // Reads the image's directories; its files are read as they are asked for.
        BKRNL_API static bjit::Result<std::shared_ptr<const DiscImage>> open(const std::filesystem::path& path);

        BKRNL_API ~DiscImage();
        DiscImage(const DiscImage&) = delete;
        DiscImage& operator=(const DiscImage&) = delete;

        // The file at path, whole: its components '\'- or '/'-separated and matched without
        // regard to case, as "default.xbe".
        BKRNL_API bjit::Result<std::vector<std::byte>> readFile(std::string_view path) const;

        // Whether a file is at path, named as readFile names it; without reading it.
        BKRNL_API bool contains(std::string_view path) const;

        // For the kernel.
        const xdvdfs::FileSystem& fileSystem() const noexcept
        {
            return *m_FileSystem;
        }

    private:
        explicit DiscImage(std::unique_ptr<xdvdfs::FileSystem> fileSystem) noexcept;

        std::unique_ptr<xdvdfs::FileSystem> m_FileSystem;
    };
}

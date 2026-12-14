#pragma once

#include <bkrnl/Export.hpp>

#include <bjit/Error.hpp>

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace bkrnl
{
    namespace xdvdfs
    {
        class FileSystem;
    }

    /// An Xbox game disc read from an image of it: one of the game's volume alone, as
    /// extract-xiso makes them, or of the whole disc, as redump's are.
    ///
    /// The kernel reads the title's files from it as \\Device\\CdRom0, where
    /// KernelOptions::Disc gives it; an embedder reads files from it as well, such as the
    /// title's executable.
    ///
    /// @note Read-only and thread-safe.
    class DiscImage
    {
    public:
        /// Opens an image and reads its directories; its files are read as they are asked for.
        ///
        /// @param path The image's host path.
        /// @return The image; FileNotReadable where it cannot be opened or read, InvalidImage
        ///         where it holds no Xbox volume or a malformed directory.
        BKRNL_API static bjit::Result<std::shared_ptr<const DiscImage>> Open(const std::filesystem::path& path);

        /// Closes the image file.
        BKRNL_API ~DiscImage();
        DiscImage(const DiscImage&) = delete;
        DiscImage& operator=(const DiscImage&) = delete;

        /// Reads a file whole.
        ///
        /// @param path Its path on the disc, its components '\'- or '/'-separated and matched
        ///        without regard to case, as "default.xbe".
        /// @return Its contents; NotFound where no file is at @p path (a directory included),
        ///         FileNotReadable where it cannot be read whole.
        BKRNL_API bjit::Result<std::vector<std::byte>> ReadFile(std::string_view path) const;

        /// Tells whether a file is on the disc, without reading it.
        ///
        /// @param path Its path, as ReadFile takes it.
        /// @return Whether a file, not a directory, is at @p path.
        BKRNL_API bool Contains(std::string_view path) const;

        /// Lists regular files without reading their contents.
        ///
        /// @return Disc-relative paths in directory order with original spelling and slash separators.
        BKRNL_API std::vector<std::string> ListFiles() const;

        /// @return The disc's file system, which the kernel's \\Device\\CdRom0 reads.
        const xdvdfs::FileSystem& GetFileSystem() const noexcept
        {
            return *fileSystem;
        }

    private:
        /// Wraps a mounted file system.
        ///
        /// @param mountedFileSystem The disc's file system.
        explicit DiscImage(std::unique_ptr<xdvdfs::FileSystem> mountedFileSystem) noexcept;

        std::unique_ptr<xdvdfs::FileSystem> fileSystem; ///< The disc's file system, never null.
    };
}

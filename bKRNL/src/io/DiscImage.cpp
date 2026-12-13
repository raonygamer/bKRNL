#include <bkrnl/DiscImage.hpp>

#include "io/XDVDFS.hpp"

#include <format>

namespace bkrnl
{
    bjit::Result<std::shared_ptr<const DiscImage>> DiscImage::Open(const std::filesystem::path& path)
    {
        auto fileSystem = xdvdfs::FileSystem::Mount(path);
        if (!fileSystem)
        {
            return std::unexpected(std::move(fileSystem.error()));
        }
        return std::shared_ptr<const DiscImage>(new DiscImage(std::move(*fileSystem)));
    }

    DiscImage::DiscImage(std::unique_ptr<xdvdfs::FileSystem> mountedFileSystem) noexcept :
        fileSystem(std::move(mountedFileSystem))
    {
    }

    DiscImage::~DiscImage() = default;

    bjit::Result<std::vector<std::byte>> DiscImage::ReadFile(std::string_view path) const
    {
        const xdvdfs::Entry* const file = fileSystem->Find(path);
        if (!file || file->Directory)
        {
            return bjit::Fail(bjit::ErrorCode::NotFound, std::format("the disc has no file {}", path));
        }
        std::vector<std::byte> contents(file->Size);
        const auto read = fileSystem->Read(*file, 0, contents);
        if (!read || *read != contents.size())
        {
            return bjit::Fail(bjit::ErrorCode::FileNotReadable, std::format("cannot read {} from the disc", path));
        }
        return contents;
    }

    bool DiscImage::Contains(std::string_view path) const
    {
        const xdvdfs::Entry* const file = fileSystem->Find(path);
        return file && !file->Directory;
    }
}

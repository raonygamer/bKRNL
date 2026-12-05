#include <bkrnl/DiscImage.hpp>

#include "io/XDVDFS.hpp"

#include <format>

namespace bkrnl
{
    bjit::Result<std::shared_ptr<const DiscImage>> DiscImage::open(const std::filesystem::path& path)
    {
        auto fileSystem = xdvdfs::FileSystem::mount(path);
        if (!fileSystem)
        {
            return std::unexpected(std::move(fileSystem.error()));
        }
        return std::shared_ptr<const DiscImage>(new DiscImage(std::move(*fileSystem)));
    }

    DiscImage::DiscImage(std::unique_ptr<xdvdfs::FileSystem> fileSystem) noexcept :
        m_FileSystem(std::move(fileSystem))
    {
    }

    DiscImage::~DiscImage() = default;

    bjit::Result<std::vector<std::byte>> DiscImage::readFile(std::string_view path) const
    {
        const xdvdfs::Entry* const file = m_FileSystem->find(path);
        if (!file || file->Directory)
        {
            return bjit::fail(bjit::ErrorCode::NotFound, std::format("the disc has no file {}", path));
        }
        std::vector<std::byte> contents(file->Size);
        const auto read = m_FileSystem->read(*file, 0, contents);
        if (!read || *read != contents.size())
        {
            return bjit::fail(bjit::ErrorCode::FileNotReadable, std::format("cannot read {} from the disc", path));
        }
        return contents;
    }

    bool DiscImage::contains(std::string_view path) const
    {
        const xdvdfs::Entry* const file = m_FileSystem->find(path);
        return file && !file->Directory;
    }
}

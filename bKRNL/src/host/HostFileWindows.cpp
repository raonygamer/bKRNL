#include "host/HostFile.hpp"

#include <utility>

// Not implemented on Windows yet: every primitive fails, which the kernel reports to the
// title as STATUS_NOT_IMPLEMENTED.
namespace bkrnl::host
{
    namespace
    {
        constexpr auto s_NotImplemented = std::unexpected(FileError::NotImplemented);
    }

    FileResult<File> File::open(const std::filesystem::path&, OpenMode, bool, bool)
    {
        return s_NotImplemented;
    }

    File::File(File&& other) noexcept :
        m_Handle(std::exchange(other.m_Handle, -1))
    {
    }

    File& File::operator=(File&& other) noexcept
    {
        m_Handle = std::exchange(other.m_Handle, -1);
        return *this;
    }

    File::~File() = default;

    FileResult<std::size_t> File::read(std::uint64_t, std::span<std::byte>) const
    {
        return s_NotImplemented;
    }

    FileResult<std::size_t> File::write(std::uint64_t, std::span<const std::byte>) const
    {
        return s_NotImplemented;
    }

    FileResult<FileStatus> File::status() const
    {
        return s_NotImplemented;
    }

    FileResult<void> File::resize(std::uint64_t) const
    {
        return s_NotImplemented;
    }

    FileResult<void> File::flush() const
    {
        return s_NotImplemented;
    }

    FileResult<FileStatus> statusOf(const std::filesystem::path&)
    {
        return s_NotImplemented;
    }

    FileResult<std::vector<DirectoryEntry>> listDirectory(const std::filesystem::path&)
    {
        return s_NotImplemented;
    }

    FileResult<void> createDirectory(const std::filesystem::path&)
    {
        return s_NotImplemented;
    }

    FileResult<void> remove(const std::filesystem::path&)
    {
        return s_NotImplemented;
    }

    FileResult<void> rename(const std::filesystem::path&, const std::filesystem::path&, bool)
    {
        return s_NotImplemented;
    }

    FileResult<VolumeSpace> volumeSpace(const std::filesystem::path&)
    {
        return s_NotImplemented;
    }

    std::filesystem::path resolve(const std::filesystem::path& root, std::string_view relative)
    {
        std::filesystem::path path = root;
        for (std::size_t start = 0; start < relative.size();)
        {
            const std::size_t end = std::min(relative.find('\\', start), relative.size());
            if (end > start)
            {
                path /= relative.substr(start, end - start);
            }
            start = end + 1;
        }
        return path;
    }
}

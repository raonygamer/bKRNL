#include "io/HostVolume.hpp"

#include <algorithm>
#include <system_error>

namespace bkrnl
{
    namespace
    {
        class HostVolumeFile final : public VolumeFile
        {
        public:
            explicit HostVolumeFile(host::File file) noexcept :
                m_File(std::move(file))
            {
            }

            host::FileResult<std::size_t> read(std::uint64_t offset, std::span<std::byte> buffer) const override
            {
                return m_File.read(offset, buffer);
            }

            host::FileResult<std::size_t> write(std::uint64_t offset, std::span<const std::byte> data) const override
            {
                return m_File.write(offset, data);
            }

            host::FileResult<host::FileStatus> status() const override
            {
                return m_File.status();
            }

            host::FileResult<void> resize(std::uint64_t size) const override
            {
                return m_File.resize(size);
            }

            host::FileResult<void> flush() const override
            {
                return m_File.flush();
            }

        private:
            host::File m_File;
        };

        std::string lowered(std::string_view text)
        {
            std::string result(text);
            std::ranges::transform(result, result.begin(), [](unsigned char c)
            {
                return static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
            });
            return result;
        }
    }

    std::filesystem::path HostVolume::hostPath(std::string_view relative) const
    {
        if (m_Layout != Layout::ReadOnlyFolder)
        {
            std::call_once(m_RootCreated, [&]
            {
                std::error_code error;
                std::filesystem::create_directories(m_Layout == Layout::SectorFile ? m_Root.parent_path() : m_Root, error);
            });
        }
        if (m_Layout == Layout::SectorFile)
        {
            return m_Root;
        }
        const std::string key = lowered(relative);
        {
            std::scoped_lock lock(m_Mutex);
            if (const auto it = m_Resolved.find(key); it != m_Resolved.end())
            {
                return it->second;
            }
        }
        std::filesystem::path resolved = host::resolve(m_Root, relative);
        // Only names that exist stay the same until the volume's names change.
        if (host::statusOf(resolved))
        {
            std::scoped_lock lock(m_Mutex);
            m_Resolved.emplace(key, resolved);
        }
        return resolved;
    }

    void HostVolume::forget() const
    {
        std::scoped_lock lock(m_Mutex);
        m_Resolved.clear();
    }

    host::FileResult<host::FileStatus> HostVolume::status(std::string_view relative) const
    {
        return host::statusOf(hostPath(relative));
    }

    host::FileResult<std::unique_ptr<VolumeFile>> HostVolume::open(std::string_view relative, host::OpenMode mode, bool write, bool truncate) const
    {
        auto file = host::File::open(hostPath(relative), mode, write, truncate);
        if (!file)
        {
            return std::unexpected(file.error());
        }
        return std::make_unique<HostVolumeFile>(std::move(*file));
    }

    host::FileResult<void> HostVolume::createDirectory(std::string_view relative) const
    {
        return host::createDirectory(hostPath(relative));
    }

    host::FileResult<std::vector<host::DirectoryEntry>> HostVolume::list(std::string_view relative) const
    {
        return host::listDirectory(hostPath(relative));
    }

    host::FileResult<void> HostVolume::remove(std::string_view relative) const
    {
        auto removed = host::remove(hostPath(relative));
        forget();
        return removed;
    }

    host::FileResult<void> HostVolume::rename(std::string_view from, std::string_view to, bool replace) const
    {
        auto renamed = host::rename(hostPath(from), hostPath(to), replace);
        forget();
        return renamed;
    }

    host::FileResult<host::VolumeSpace> HostVolume::space() const
    {
        return host::volumeSpace(m_Root);
    }

    host::FileResult<void> HostVolume::format() const
    {
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator(hostPath({}), error))
        {
            std::filesystem::remove_all(entry.path(), error);
        }
        forget();
        if (error)
        {
            return std::unexpected(host::FileError::Other);
        }
        return {};
    }

    std::string HostVolume::describe(std::string_view relative) const
    {
        return hostPath(relative).string();
    }
}

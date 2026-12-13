#include "io/HostVolume.hpp"

#include <algorithm>
#include <system_error>

namespace bkrnl
{
    namespace
    {
        /// A file open on a HostVolume: the host file itself.
        class HostVolumeFile final : public VolumeFile
        {
        public:
            /// Takes over an open host file.
            ///
            /// @param hostFile The host file.
            explicit HostVolumeFile(host::File hostFile) noexcept :
                file(std::move(hostFile))
            {
            }

            host::FileResult<std::size_t> Read(std::uint64_t offset, std::span<std::byte> buffer) const override
            {
                return file.Read(offset, buffer);
            }

            host::FileResult<std::size_t> Write(std::uint64_t offset, std::span<const std::byte> data) const override
            {
                return file.Write(offset, data);
            }

            host::FileResult<host::FileStatus> GetStatus() const override
            {
                return file.GetStatus();
            }

            host::FileResult<void> Resize(std::uint64_t size) const override
            {
                return file.Resize(size);
            }

            host::FileResult<void> Flush() const override
            {
                return file.Flush();
            }

        private:
            host::File file; ///< The host file.
        };

        /// Lower-cases ASCII letters, to key the paths a HostVolume has found.
        ///
        /// @param text The path.
        /// @return It with A to Z lower-cased; other bytes unchanged.
        std::string Lowered(std::string_view text)
        {
            std::string result(text);
            std::ranges::transform(result, result.begin(), [](unsigned char c)
            {
                return static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
            });
            return result;
        }
    }

    std::filesystem::path HostVolume::HostPath(std::string_view relative) const
    {
        if (layout != Layout::ReadOnlyFolder)
        {
            std::call_once(rootCreated, [&]
            {
                std::error_code error;
                std::filesystem::create_directories(layout == Layout::SectorFile ? root.parent_path() : root, error);
            });
        }
        if (layout == Layout::SectorFile)
        {
            return root;
        }
        const std::string key = Lowered(relative);
        {
            std::scoped_lock lock(mutex);
            if (const auto it = resolved.find(key); it != resolved.end())
            {
                return it->second;
            }
        }
        std::filesystem::path resolvedPath = host::Resolve(root, relative);
        // Only names that exist stay the same until the volume's names change.
        if (host::StatusOf(resolvedPath))
        {
            std::scoped_lock lock(mutex);
            resolved.emplace(key, resolvedPath);
        }
        return resolvedPath;
    }

    void HostVolume::Forget() const
    {
        std::scoped_lock lock(mutex);
        resolved.clear();
    }

    host::FileResult<host::FileStatus> HostVolume::Status(std::string_view relative) const
    {
        return host::StatusOf(HostPath(relative));
    }

    host::FileResult<std::unique_ptr<VolumeFile>> HostVolume::Open(std::string_view relative, host::OpenMode mode, bool write, bool truncate) const
    {
        auto file = host::File::Open(HostPath(relative), mode, write, truncate);
        if (!file)
        {
            return std::unexpected(file.error());
        }
        return std::make_unique<HostVolumeFile>(std::move(*file));
    }

    host::FileResult<void> HostVolume::MakeDirectory(std::string_view relative) const
    {
        return host::MakeDirectory(HostPath(relative));
    }

    host::FileResult<std::vector<host::DirectoryEntry>> HostVolume::List(std::string_view relative) const
    {
        return host::ListDirectory(HostPath(relative));
    }

    host::FileResult<void> HostVolume::Remove(std::string_view relative) const
    {
        auto removed = host::Remove(HostPath(relative));
        Forget();
        return removed;
    }

    host::FileResult<void> HostVolume::Rename(std::string_view from, std::string_view to, bool replace) const
    {
        auto renamed = host::Rename(HostPath(from), HostPath(to), replace);
        Forget();
        return renamed;
    }

    host::FileResult<host::VolumeSpace> HostVolume::GetSpace() const
    {
        return host::GetVolumeSpace(root);
    }

    host::FileResult<void> HostVolume::Format() const
    {
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator(HostPath({}), error))
        {
            std::filesystem::remove_all(entry.path(), error);
        }
        Forget();
        if (error)
        {
            return std::unexpected(host::FileError::Other);
        }
        return {};
    }

    std::string HostVolume::Describe(std::string_view relative) const
    {
        return HostPath(relative).string();
    }
}

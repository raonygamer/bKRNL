#pragma once

#include <bkrnl/Export.hpp>

#include <bkrnl/io/ProvidedFiles.hpp>
#include <bkrnl/io/Volume.hpp>

#include <memory>

namespace bkrnl
{
    /// A read-only volume with the host's files over what it holds: every change fails as
    /// AccessDenied.
    class BKRNL_API OverlayVolume final : public Volume
    {
    public:
        /// @param baseVolume The volume under the files.
        /// @param providedFiles The files, which may change while the title runs.
        OverlayVolume(std::unique_ptr<Volume> baseVolume, std::shared_ptr<const ProvidedFiles> providedFiles) noexcept :
            base(std::move(baseVolume)),
            files(std::move(providedFiles))
        {
        }

        /// @return True: only read-only volumes take provided files.
        bool IsReadOnly() const noexcept override
        {
            return true;
        }

        host::FileResult<host::FileStatus> Status(std::string_view relative) const override;
        host::FileResult<std::unique_ptr<VolumeFile>> Open(std::string_view relative, host::OpenMode mode, bool write, bool truncate) const override;
        host::FileResult<void> MakeDirectory(std::string_view relative) const override;
        host::FileResult<std::vector<host::DirectoryEntry>> List(std::string_view relative) const override;
        host::FileResult<void> Remove(std::string_view relative) const override;
        host::FileResult<void> Rename(std::string_view from, std::string_view to, bool replace) const override;
        host::FileResult<host::VolumeSpace> GetSpace() const override;
        host::FileResult<void> Format() const override;
        std::string Describe(std::string_view relative) const override;

    private:
        std::unique_ptr<Volume> base;               ///< What the files are over.
        std::shared_ptr<const ProvidedFiles> files; ///< The host's files.
    };
}

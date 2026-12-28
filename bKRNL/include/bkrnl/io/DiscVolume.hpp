#pragma once

#include <bkrnl/Export.hpp>

#include <bkrnl/io/Volume.hpp>

#include <bkrnl/DiscImage.hpp>

#include <memory>

namespace bkrnl
{
    /// The volume of a disc image, which is read-only: every change fails as AccessDenied.
    class BKRNL_API DiscVolume final : public Volume
    {
    public:
        /// Makes the volume of an image.
        ///
        /// @param discImage The image, which the volume and its open files keep open.
        explicit DiscVolume(std::shared_ptr<const DiscImage> discImage) noexcept :
            image(std::move(discImage))
        {
        }

        /// @return True: a disc is read-only.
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
        std::shared_ptr<const DiscImage> image; ///< The image.
    };
}

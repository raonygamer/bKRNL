#pragma once

#include "io/Volume.hpp"

#include <bkrnl/DiscImage.hpp>

#include <memory>

namespace bkrnl
{
    // The volume of a disc image, which is read-only.
    class DiscVolume final : public Volume
    {
    public:
        explicit DiscVolume(std::shared_ptr<const DiscImage> image) noexcept :
            m_Image(std::move(image))
        {
        }

        bool readOnly() const noexcept override
        {
            return true;
        }

        host::FileResult<host::FileStatus> status(std::string_view relative) const override;
        host::FileResult<std::unique_ptr<VolumeFile>> open(std::string_view relative, host::OpenMode mode, bool write, bool truncate) const override;
        host::FileResult<void> createDirectory(std::string_view relative) const override;
        host::FileResult<std::vector<host::DirectoryEntry>> list(std::string_view relative) const override;
        host::FileResult<void> remove(std::string_view relative) const override;
        host::FileResult<void> rename(std::string_view from, std::string_view to, bool replace) const override;
        host::FileResult<host::VolumeSpace> space() const override;
        host::FileResult<void> format() const override;
        std::string describe(std::string_view relative) const override;

    private:
        std::shared_ptr<const DiscImage> m_Image;
    };
}

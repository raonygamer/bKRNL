#pragma once

#include <chrono>
#include <filesystem>
#include <format>

namespace bkrnl::tests
{
    /// Owns one new directory, including during parallel tests of both addressing modes.
    class TemporaryDirectory
    {
    public:
        /// Claims the directory before any image or saved file is opened.
        TemporaryDirectory()
        {
            const auto root = std::filesystem::temp_directory_path();
            const auto time = std::chrono::steady_clock::now().time_since_epoch().count();
            for (unsigned attempt = 0;; ++attempt)
            {
                path = root / std::format("bkrnl-tests-{}-{}", time, attempt);
                if (std::filesystem::create_directory(path))
                    break;
            }
        }

        TemporaryDirectory(const TemporaryDirectory&) = delete;
        TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;

        /// Removes only files belonging to this test, even when it fails.
        ~TemporaryDirectory()
        {
            std::error_code error;
            std::filesystem::remove_all(path, error);
        }

        /// @return The isolated test root.
        const std::filesystem::path& GetPath() const noexcept
        {
            return path;
        }

    private:
        std::filesystem::path path; ///< Exclusively claimed by this instance.
    };
}

#pragma once

#include "io/Device.hpp"
#include "memory/KernelData.hpp"

#include <filesystem>
#include <memory>
#include <optional>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

namespace bkrnl
{
    class FileObject;

    // The part of the object namespace that names files: the devices under \Device, and the
    // symbolic links under \??, such as D:, that point into them. Matching ignores case.
    // Thread-safe.
    class ObjectNamespace
    {
    public:
        // A path on a device: its components below the device's root, '\'-separated, as the
        // title spelled them.
        struct DevicePath
        {
            const Device* Drive;
            std::string Relative;
            // Whether the name ends at the device itself, without even a separator: the
            // volume, opened for its sectors rather than its root directory.
            bool Volume = false;
        };

        // Creates the disc, the hard disk and its partitions, with their device objects in
        // kernel data.
        void initialize(KernelData& data, const std::filesystem::path& discRoot, const std::filesystem::path& storageRoot);

        // Resolves an object name, relative to root when given, to a device path, or
        // returns the NTSTATUS that says why it names no file.
        std::variant<DevicePath, std::uint32_t> resolve(std::string_view name, const FileObject* root) const;

        // The host path of a device path, matching existing names without regard to case.
        std::filesystem::path hostPath(const DevicePath& path) const;
        // Forgets host paths found on a device, after names on it change.
        static void forgetHostPaths(const Device& device);

        std::uint32_t createLink(std::string_view name, std::string_view target);
        std::uint32_t deleteLink(std::string_view name);
        std::optional<std::string> linkTarget(std::string_view name) const;

    private:
        const Device* findDevice(std::string_view lowered, std::size_t& consumed) const;

        std::vector<std::unique_ptr<Device>> m_Devices;
        mutable std::shared_mutex m_LinksMutex;
        // Lower-cased link name, to its target as given.
        std::unordered_map<std::string, std::string> m_Links;
    };
}

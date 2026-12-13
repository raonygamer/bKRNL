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

    /// The part of the object namespace that names files: the devices under \\Device, and the
    /// symbolic links under \\??, such as D:, that point into them. Matching ignores case.
    ///
    /// @note Thread-safe once initialized.
    class ObjectNamespace
    {
    public:
        /// A path on a device: its components below the device's root, '\'-separated, as the
        /// title spelled them.
        struct DevicePath
        {
            const Device* Drive;  ///< The device.
            std::string Relative; ///< The path below its root; empty for the root.
            /// Whether the name ends at the device itself, without even a separator: the
            /// volume, opened for its sectors rather than its root directory.
            bool Volume = false;
        };

        /// Creates the disc, where there is one, and where @p storageRoot is given, the hard
        /// disk and its partitions, with their device objects in kernel data.
        ///
        /// @param data Kernel data, where the devices' DEVICE_OBJECTs are allocated.
        /// @param disc The disc's files, \\Device\\CdRom0; null for no disc.
        /// @param storageRoot The host folder that holds the hard disk: Partition0.bin, its
        ///        sectors before the first partition, and a folder for each of partitions 1 to
        ///        7, PartitionN or, where only it exists, its drive letter. Empty for no hard
        ///        disk.
        /// @note Call once, before any other member.
        void Initialize(KernelData& data, std::unique_ptr<Volume> disc, const std::filesystem::path& storageRoot);

        /// Resolves an object name to a device path, following symbolic links under \\??.
        ///
        /// @param name The object name, or with @p root, a path relative to that directory.
        /// @param root The directory @p name is relative to, or null for an absolute name.
        /// @return The device path, or the NTSTATUS that says why it names no file:
        ///         ObjectNameInvalid for a "." or ".." component, a '/' in one, or links nested
        ///         too deep; ObjectNameNotFound for a link that does not exist;
        ///         ObjectPathNotFound for a path through a link or device that does not exist.
        std::variant<DevicePath, std::uint32_t> Resolve(std::string_view name, const FileObject* root) const;

        /// Creates a symbolic link, as IoCreateSymbolicLink does.
        ///
        /// @param name The link's full name, such as \\??\\D:; matched without regard to case.
        /// @param target The object name it points at, kept as given.
        /// @return Success, or ObjectNameCollision where the link exists.
        std::uint32_t CreateLink(std::string_view name, std::string_view target);
        /// Deletes a symbolic link, as IoDeleteSymbolicLink does.
        ///
        /// @param name The link's full name.
        /// @return Success, or ObjectNameNotFound where there is no such link.
        std::uint32_t DeleteLink(std::string_view name);
        /// Reads a symbolic link's target.
        ///
        /// @param name The link's full name.
        /// @return Its target as given, or nothing where there is no such link.
        std::optional<std::string> LinkTarget(std::string_view name) const;

    private:
        /// Finds the device a lower-cased name starts with, whole components only.
        ///
        /// @param lowered The lower-cased object name.
        /// @param consumed Set to the characters of the device's name, where one is found.
        /// @return The device, or null where none matches.
        const Device* FindDevice(std::string_view lowered, std::size_t& consumed) const;

        std::vector<std::unique_ptr<Device>> devices; ///< The devices, set by Initialize.
        mutable std::shared_mutex linksMutex;         ///< Guards links.
        /// Each lower-cased link name, to its target as given.
        std::unordered_map<std::string, std::string> links;
    };
}

#include "io/ObjectNamespace.hpp"

#include "Status.hpp"
#include "io/FileObject.hpp"
#include "io/HostVolume.hpp"
#include "io/IOLayout.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <mutex>
#include <system_error>

namespace bkrnl
{
    namespace
    {
        /// The hard disk's partitions, numbered from 1.
        constexpr std::uint32_t Partitions = 7;
        /// DEVICE_OBJECT::DeviceType of the disc, FILE_DEVICE_CD_ROM.
        constexpr std::uint8_t FileDeviceCDROM = 0x02;
        /// DEVICE_OBJECT::DeviceType of the hard disk, FILE_DEVICE_DISK.
        constexpr std::uint8_t FileDeviceDisk = 0x07;
        /// The disc's object name, lower-cased.
        constexpr std::string_view DiscName = "\\device\\cdrom0";
        /// The directory symbolic links are under.
        constexpr std::string_view LinkPrefix = "\\??\\";
        /// The most links one name is resolved through, so that a cycle of links ends.
        constexpr std::size_t MaximumLinkDepth = 8;
        /// The drive letters the XDK gives partitions 1 to 7.
        constexpr std::array<char, Partitions> DriveLetters{ 'E', 'C', 'X', 'Y', 'Z', 'F', 'G' };

        /// Finds a partition's folder: PartitionN, or where only it exists, the folder named
        /// for its drive letter, as hard disks were laid out before.
        ///
        /// @param storageRoot The host folder that holds the hard disk.
        /// @param partition The partition's number, 1 to 7.
        /// @return The folder's host path, which need not exist.
        std::filesystem::path PartitionFolder(const std::filesystem::path& storageRoot, std::uint32_t partition)
        {
            std::filesystem::path folder = storageRoot / std::format("Partition{}", partition);
            std::filesystem::path lettered = storageRoot / std::string(1, DriveLetters[partition - 1]);
            std::error_code error;
            if (!std::filesystem::exists(folder, error) && std::filesystem::is_directory(lettered, error))
            {
                return lettered;
            }
            return folder;
        }

        /// Lower-cases ASCII letters, as object names are matched.
        ///
        /// @param text The name.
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

        /// Tells whether text starts with a prefix.
        ///
        /// @param text The text.
        /// @param prefix The prefix, matched exactly.
        /// @return Whether @p text starts with @p prefix.
        bool StartsWith(std::string_view text, std::string_view prefix)
        {
            return text.size() >= prefix.size() && text.substr(0, prefix.size()) == prefix;
        }

        /// Normalizes the components below a device root, rejecting those that would leave it.
        ///
        /// @param relative The '\'-separated components.
        /// @return Them without empty components, or nothing where one is "." or "..", or
        ///         holds a '/'.
        std::optional<std::string> Normalized(std::string_view relative)
        {
            std::string result;
            while (!relative.empty())
            {
                const std::size_t separator = relative.find('\\');
                const std::string_view component = relative.substr(0, separator);
                relative = separator == std::string_view::npos ? std::string_view() : relative.substr(separator + 1);
                if (component.empty())
                {
                    continue;
                }
                if (component == "." || component == ".." || component.find('/') != std::string_view::npos)
                {
                    return std::nullopt;
                }
                if (!result.empty())
                {
                    result.push_back('\\');
                }
                result += component;
            }
            return result;
        }
    }

    void ObjectNamespace::Initialize(KernelData& data, std::unique_ptr<Volume> disc, const std::filesystem::path& storageRoot)
    {
        const auto add = [&](std::string name, DeviceKind kind, std::uint32_t partition, std::unique_ptr<Volume> files)
        {
            auto device = std::make_unique<Device>();
            device->Name = std::move(name);
            device->Kind = kind;
            device->Partition = partition;
            device->Files = std::move(files);
            device->Object = data.Allocate(sizeof(layout::DEVICE_OBJECT), 8);
            layout::DEVICE_OBJECT object{};
            object.Type = layout::DeviceObjectType;
            object.Size = sizeof(layout::DEVICE_OBJECT);
            object.ReferenceCount = 1;
            object.MountedOrSelfDevice = device->Object;
            object.DeviceType = kind == DeviceKind::Disc ? FileDeviceCDROM : FileDeviceDisk;
            object.StackSize = 1;
            object.SectorSize = device->GetSectorSize();
            bjit::guest::Store(device->Object, object);
            devices.push_back(std::move(device));
        };
        if (disc)
        {
            add(std::string(DiscName), DeviceKind::Disc, 0, std::move(disc));
        }
        if (!storageRoot.empty())
        {
            add("\\device\\harddisk0\\partition0", DeviceKind::Disk, 0, std::make_unique<HostVolume>(storageRoot / "Partition0.bin", HostVolume::Layout::SectorFile));
            for (std::uint32_t partition = 1; partition <= Partitions; partition++)
            {
                add(std::format("\\device\\harddisk0\\partition{}", partition), DeviceKind::Partition, partition, std::make_unique<HostVolume>(PartitionFolder(storageRoot, partition), HostVolume::Layout::Folder));
            }
        }
    }

    const Device* ObjectNamespace::FindDevice(std::string_view lowered, std::size_t& consumed) const
    {
        for (const auto& device : devices)
        {
            if (StartsWith(lowered, device->Name) && (lowered.size() == device->Name.size() || lowered[device->Name.size()] == '\\'))
            {
                consumed = device->Name.size();
                return device.get();
            }
        }
        return nullptr;
    }

    std::variant<ObjectNamespace::DevicePath, std::uint32_t> ObjectNamespace::Resolve(std::string_view name, const FileObject* root) const
    {
        if (root)
        {
            const auto relative = Normalized(name);
            if (!relative)
            {
                return status::ObjectNameInvalid;
            }
            std::string path = root->GetRelativePath();
            if (!path.empty() && !relative->empty())
            {
                path.push_back('\\');
            }
            path += *relative;
            return DevicePath{ &root->GetDevice(), std::move(path) };
        }

        std::string path(name);
        for (std::size_t depth = 0;; depth++)
        {
            const std::string lower = Lowered(path);
            if (StartsWith(lower, LinkPrefix))
            {
                if (depth == MaximumLinkDepth)
                {
                    return status::ObjectNameInvalid;
                }
                const std::size_t end = std::min(lower.find('\\', LinkPrefix.size()), lower.size());
                std::shared_lock lock(linksMutex);
                const auto link = links.find(lower.substr(0, end));
                if (link == links.end())
                {
                    return end == lower.size() ? status::ObjectNameNotFound : status::ObjectPathNotFound;
                }
                path = link->second + path.substr(end);
                continue;
            }
            std::size_t consumed = 0;
            const Device* const device = FindDevice(lower, consumed);
            if (!device)
            {
                return status::ObjectPathNotFound;
            }
            auto relative = Normalized(std::string_view(path).substr(consumed));
            if (!relative)
            {
                return status::ObjectNameInvalid;
            }
            return DevicePath{ device, std::move(*relative), consumed == path.size() };
        }
    }

    std::uint32_t ObjectNamespace::CreateLink(std::string_view name, std::string_view target)
    {
        std::unique_lock lock(linksMutex);
        if (!links.emplace(Lowered(name), std::string(target)).second)
        {
            return status::ObjectNameCollision;
        }
        return status::Success;
    }

    std::uint32_t ObjectNamespace::DeleteLink(std::string_view name)
    {
        std::unique_lock lock(linksMutex);
        return links.erase(Lowered(name)) != 0 ? status::Success : status::ObjectNameNotFound;
    }

    std::optional<std::string> ObjectNamespace::LinkTarget(std::string_view name) const
    {
        std::shared_lock lock(linksMutex);
        const auto it = links.find(Lowered(name));
        return it == links.end() ? std::nullopt : std::optional(it->second);
    }
}

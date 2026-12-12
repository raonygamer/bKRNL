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
        constexpr std::uint32_t s_Partitions = 7;
        constexpr std::uint8_t s_FileDeviceCDROM = 0x02;
        constexpr std::uint8_t s_FileDeviceDisk = 0x07;
        constexpr std::string_view s_DiscName = "\\device\\cdrom0";
        constexpr std::string_view s_LinkPrefix = "\\??\\";
        constexpr std::size_t s_MaximumLinkDepth = 8;
        // The drive letters the XDK gives partitions 1 to 7.
        constexpr std::array<char, s_Partitions> s_DriveLetters{ 'E', 'C', 'X', 'Y', 'Z', 'F', 'G' };

        // Partition's folder in storageRoot: PartitionN, or where only it exists, the folder
        // named for its drive letter, as hard disks were laid out before.
        std::filesystem::path partitionFolder(const std::filesystem::path& storageRoot, std::uint32_t partition)
        {
            std::filesystem::path folder = storageRoot / std::format("Partition{}", partition);
            std::filesystem::path lettered = storageRoot / std::string(1, s_DriveLetters[partition - 1]);
            std::error_code error;
            if (!std::filesystem::exists(folder, error) && std::filesystem::is_directory(lettered, error))
            {
                return lettered;
            }
            return folder;
        }

        std::string lowered(std::string_view text)
        {
            std::string result(text);
            std::ranges::transform(result, result.begin(), [](unsigned char c)
            {
                return static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
            });
            return result;
        }

        bool startsWith(std::string_view text, std::string_view prefix)
        {
            return text.size() >= prefix.size() && text.substr(0, prefix.size()) == prefix;
        }

        // Normalizes the components below a device root, rejecting those that would leave it.
        std::optional<std::string> normalized(std::string_view relative)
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

    void ObjectNamespace::initialize(KernelData& data, std::unique_ptr<Volume> disc, const std::filesystem::path& storageRoot)
    {
        const auto add = [&](std::string name, DeviceKind kind, std::uint32_t partition, std::unique_ptr<Volume> files)
        {
            auto device = std::make_unique<Device>();
            device->Name = std::move(name);
            device->Kind = kind;
            device->Partition = partition;
            device->Files = std::move(files);
            device->Object = data.allocate(sizeof(layout::DEVICE_OBJECT), 8);
            layout::DEVICE_OBJECT object{};
            object.Type = layout::DeviceObjectType;
            object.Size = sizeof(layout::DEVICE_OBJECT);
            object.ReferenceCount = 1;
            object.MountedOrSelfDevice = device->Object;
            object.DeviceType = kind == DeviceKind::Disc ? s_FileDeviceCDROM : s_FileDeviceDisk;
            object.StackSize = 1;
            object.SectorSize = device->sectorSize();
            bjit::guest::Store(device->Object, object);
            m_Devices.push_back(std::move(device));
        };
        if (disc)
        {
            add(std::string(s_DiscName), DeviceKind::Disc, 0, std::move(disc));
        }
        if (!storageRoot.empty())
        {
            add("\\device\\harddisk0\\partition0", DeviceKind::Disk, 0, std::make_unique<HostVolume>(storageRoot / "Partition0.bin", HostVolume::Layout::SectorFile));
            for (std::uint32_t partition = 1; partition <= s_Partitions; partition++)
            {
                add(std::format("\\device\\harddisk0\\partition{}", partition), DeviceKind::Partition, partition, std::make_unique<HostVolume>(partitionFolder(storageRoot, partition), HostVolume::Layout::Folder));
            }
        }
    }

    const Device* ObjectNamespace::findDevice(std::string_view lowered, std::size_t& consumed) const
    {
        for (const auto& device : m_Devices)
        {
            if (startsWith(lowered, device->Name) && (lowered.size() == device->Name.size() || lowered[device->Name.size()] == '\\'))
            {
                consumed = device->Name.size();
                return device.get();
            }
        }
        return nullptr;
    }

    std::variant<ObjectNamespace::DevicePath, std::uint32_t> ObjectNamespace::resolve(std::string_view name, const FileObject* root) const
    {
        if (root)
        {
            const auto relative = normalized(name);
            if (!relative)
            {
                return status::ObjectNameInvalid;
            }
            std::string path = root->relativePath();
            if (!path.empty() && !relative->empty())
            {
                path.push_back('\\');
            }
            path += *relative;
            return DevicePath{ &root->device(), std::move(path) };
        }

        std::string path(name);
        for (std::size_t depth = 0;; depth++)
        {
            const std::string lower = lowered(path);
            if (startsWith(lower, s_LinkPrefix))
            {
                if (depth == s_MaximumLinkDepth)
                {
                    return status::ObjectNameInvalid;
                }
                const std::size_t end = std::min(lower.find('\\', s_LinkPrefix.size()), lower.size());
                std::shared_lock lock(m_LinksMutex);
                const auto link = m_Links.find(lower.substr(0, end));
                if (link == m_Links.end())
                {
                    return end == lower.size() ? status::ObjectNameNotFound : status::ObjectPathNotFound;
                }
                path = link->second + path.substr(end);
                continue;
            }
            std::size_t consumed = 0;
            const Device* const device = findDevice(lower, consumed);
            if (!device)
            {
                return status::ObjectPathNotFound;
            }
            auto relative = normalized(std::string_view(path).substr(consumed));
            if (!relative)
            {
                return status::ObjectNameInvalid;
            }
            return DevicePath{ device, std::move(*relative), consumed == path.size() };
        }
    }

    std::uint32_t ObjectNamespace::createLink(std::string_view name, std::string_view target)
    {
        std::unique_lock lock(m_LinksMutex);
        if (!m_Links.emplace(lowered(name), std::string(target)).second)
        {
            return status::ObjectNameCollision;
        }
        return status::Success;
    }

    std::uint32_t ObjectNamespace::deleteLink(std::string_view name)
    {
        std::unique_lock lock(m_LinksMutex);
        return m_Links.erase(lowered(name)) != 0 ? status::Success : status::ObjectNameNotFound;
    }

    std::optional<std::string> ObjectNamespace::linkTarget(std::string_view name) const
    {
        std::shared_lock lock(m_LinksMutex);
        const auto it = m_Links.find(lowered(name));
        return it == m_Links.end() ? std::nullopt : std::optional(it->second);
    }
}

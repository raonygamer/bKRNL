#include "io/FileObject.hpp"

#include "io/IOLayout.hpp"

namespace bkrnl
{
    namespace
    {
        bjit::guest::Address fieldOf(bjit::guest::Address body, std::size_t offset)
        {
            return body + static_cast<bjit::guest::Address>(offset);
        }

        layout::KEVENT notificationEvent(bjit::guest::Address address, std::int32_t signalState)
        {
            const bjit::guest::Address waitList = fieldOf(address, offsetof(layout::DispatcherHeader, WaitListHead));
            return layout::KEVENT{ { static_cast<std::uint8_t>(layout::DispatcherType::NotificationEvent), 0, sizeof(layout::KEVENT) / 4, 0, signalState, { waitList, waitList } } };
        }
    }

    FileObject::FileObject(Pool& pool, bjit::guest::Address body, const Device& device, std::string relativePath, std::unique_ptr<VolumeFile> file, bool volume, bool write, bool synchronous) noexcept :
        KernelObject(ObjectType::File, body),
        m_Pool(pool),
        m_Device(device),
        m_RelativePath(std::move(relativePath)),
        m_File(std::move(file)),
        m_Volume(volume),
        m_Write(write),
        m_Synchronous(synchronous)
    {
        layout::FILE_OBJECT object{};
        object.Type = layout::FileObjectType;
        object.DeviceObject = device.Object;
        object.Lock = notificationEvent(fieldOf(body, offsetof(layout::FILE_OBJECT, Lock)), 1);
        // Signaled while no request is in flight.
        object.Event = notificationEvent(fieldOf(body, offsetof(layout::FILE_OBJECT, Event)), 1);
        bjit::guest::Store(body, object);
    }

    FileObject::~FileObject()
    {
        if (DeletePending)
        {
            m_File.reset();
            static_cast<void>(m_Device.Files->remove(m_RelativePath));
        }
        m_Pool.free(body());
    }

    bjit::guest::Address FileObject::waitObject() const noexcept
    {
        return fieldOf(body(), offsetof(layout::FILE_OBJECT, Event));
    }

    std::int64_t FileObject::position() const noexcept
    {
        return bjit::guest::Load<std::int64_t>(fieldOf(body(), offsetof(layout::FILE_OBJECT, CurrentByteOffset)));
    }

    void FileObject::setPosition(std::int64_t position) noexcept
    {
        bjit::guest::Store(fieldOf(body(), offsetof(layout::FILE_OBJECT, CurrentByteOffset)), position);
    }

    void FileObject::moved(std::string relativePath)
    {
        m_RelativePath = std::move(relativePath);
    }
}

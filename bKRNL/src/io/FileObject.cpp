#include "io/FileObject.hpp"

#include "io/IOLayout.hpp"

namespace bkrnl
{
    namespace
    {
        /// Gives the address of a field of a body.
        ///
        /// @param body The body's guest address.
        /// @param offset The field's offset in it.
        /// @return The field's guest address.
        bjit::guest::Address FieldOf(bjit::guest::Address body, std::size_t offset)
        {
            return body + static_cast<bjit::guest::Address>(offset);
        }

        /// Makes a notification event to store at an address, its wait list empty.
        ///
        /// @param address Where the event will be, which its empty wait list points at.
        /// @param signalState Its signal state: 1 signaled, 0 not.
        /// @return The event.
        layout::KEVENT NotificationEvent(bjit::guest::Address address, std::int32_t signalState)
        {
            const bjit::guest::Address waitList = FieldOf(address, offsetof(layout::DispatcherHeader, WaitListHead));
            return layout::KEVENT{ { static_cast<std::uint8_t>(layout::DispatcherType::NotificationEvent), 0, sizeof(layout::KEVENT) / 4, 0, signalState, { waitList, waitList } } };
        }
    }

    FileObject::FileObject(Pool& kernelPool, bjit::guest::Address bodyAddress, const Device& owningDevice, std::string devicePath, std::unique_ptr<VolumeFile> volumeFile, bool wholeVolume, bool writable, bool synchronousIO) noexcept :
        KernelObject(ObjectType::File, bodyAddress),
        pool(kernelPool),
        device(owningDevice),
        relativePath(std::move(devicePath)),
        file(std::move(volumeFile)),
        volume(wholeVolume),
        write(writable),
        synchronous(synchronousIO)
    {
        layout::FILE_OBJECT object{};
        object.Type = layout::FileObjectType;
        object.DeviceObject = owningDevice.Object;
        object.Lock = NotificationEvent(FieldOf(bodyAddress, offsetof(layout::FILE_OBJECT, Lock)), 1);
        // Signaled while no request is in flight.
        object.Event = NotificationEvent(FieldOf(bodyAddress, offsetof(layout::FILE_OBJECT, Event)), 1);
        bjit::guest::Store(bodyAddress, object);
    }

    FileObject::~FileObject()
    {
        if (DeletePending)
        {
            file.reset();
            static_cast<void>(device.Files->Remove(relativePath));
        }
        pool.Free(GetBody());
    }

    bjit::guest::Address FileObject::GetWaitObject() const noexcept
    {
        return FieldOf(GetBody(), offsetof(layout::FILE_OBJECT, Event));
    }

    std::int64_t FileObject::GetPosition() const noexcept
    {
        return bjit::guest::Load<std::int64_t>(FieldOf(GetBody(), offsetof(layout::FILE_OBJECT, CurrentByteOffset)));
    }

    void FileObject::SetPosition(std::int64_t position) noexcept
    {
        bjit::guest::Store(FieldOf(GetBody(), offsetof(layout::FILE_OBJECT, CurrentByteOffset)), position);
    }

    void FileObject::Moved(std::string renamedPath)
    {
        relativePath = std::move(renamedPath);
    }
}

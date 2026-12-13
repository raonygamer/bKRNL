#include "objects/ObjectManager.hpp"

#include "Status.hpp"

#include <algorithm>
#include <cctype>

namespace bkrnl
{
    namespace
    {
        /// The ordinals of the exports the object manager binds, each named after its export.
        namespace ordinal
        {
            constexpr std::uint32_t ExEventObjectType = 16;          ///< Data: the event type object.
            constexpr std::uint32_t ExMutantObjectType = 22;         ///< Data: the mutant type object.
            constexpr std::uint32_t ExSemaphoreObjectType = 30;      ///< Data: the semaphore type object.
            constexpr std::uint32_t ExTimerObjectType = 31;          ///< Data: the timer type object.
            constexpr std::uint32_t IoDeviceObjectType = 70;         ///< Data: the device type object.
            constexpr std::uint32_t IoFileObjectType = 71;           ///< Data: the file type object.
            constexpr std::uint32_t NtClose = 187;                   ///< Closes a handle.
            constexpr std::uint32_t NtDuplicateObject = 197;         ///< Opens a second handle to an object.
            constexpr std::uint32_t ObDirectoryObjectType = 240;     ///< Data: the directory type object.
            constexpr std::uint32_t ObReferenceObjectByHandle = 246; ///< Takes a pointer reference to a handle's object.
            constexpr std::uint32_t ObSymbolicLinkObjectType = 249;  ///< Data: the symbolic link type object.
            constexpr std::uint32_t ObfDereferenceObject = 250;      ///< Drops a pointer reference.
            constexpr std::uint32_t PsThreadObjectType = 259;        ///< Data: the thread type object.
        }

        /// DUPLICATE_CLOSE_SOURCE: NtDuplicateObject closes the source handle.
        constexpr std::uint32_t DuplicateCloseSource = 1;

        /// An OBJECT_TYPE: the procedures, which titles never call and stay 0, and the pool tag.
        struct ObjectTypeLayout
        {
            bjit::guest::Address AllocateProcedure; ///< Allocates an object's memory.
            bjit::guest::Address FreeProcedure;     ///< Frees an object's memory.
            bjit::guest::Address CloseProcedure;    ///< Runs when a handle is closed.
            bjit::guest::Address DeleteProcedure;   ///< Runs when the object is deleted.
            bjit::guest::Address ParseProcedure;    ///< Resolves names below the object.
            bjit::guest::Address DefaultObject;     ///< What a wait on the object waits for.
            std::uint32_t PoolTag;                  ///< The tag of the pool blocks objects of the type take.
        };

        static_assert(sizeof(ObjectTypeLayout) == 0x1C);

        /// Packs four characters into a pool tag, the first in the lowest byte.
        ///
        /// @param name The four characters, with their terminator.
        /// @return The tag.
        constexpr std::uint32_t Tag(const char (&name)[5])
        {
            return std::uint32_t(std::uint8_t(name[0])) | std::uint32_t(std::uint8_t(name[1])) << 8 | std::uint32_t(std::uint8_t(name[2])) << 16 | std::uint32_t(std::uint8_t(name[3])) << 24;
        }

        /// The pool tag of each kind of object, in ObjectType's order.
        constexpr std::array<std::uint32_t, static_cast<std::size_t>(ObjectType::Count)> PoolTags = {
            Tag("Even"),
            Tag("Sema"),
            Tag("Muta"),
            Tag("Time"),
            Tag("Thre"),
            Tag("File"),
            Tag("Symb"),
            Tag("Devi"),
            Tag("Dire"),
        };

        /// Lower-cases a name, ASCII only, as names are compared.
        ///
        /// @param name The name.
        /// @return The name, lower-cased.
        std::string Lowered(std::string name)
        {
            std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c)
            {
                return static_cast<char>(std::tolower(c));
            });
            return name;
        }
    }

    void ObjectManager::Initialize(KernelData& data)
    {
        for (std::size_t i = 0; i < typeObjects.size(); i++)
        {
            typeObjects[i] = data.Allocate(sizeof(ObjectTypeLayout), 4);
            ObjectTypeLayout layout{};
            layout.PoolTag = PoolTags[i];
            bjit::guest::Store(typeObjects[i], layout);
        }
    }

    std::shared_ptr<KernelObject> ObjectManager::Reference(std::uint32_t handle) const
    {
        if (handle == CurrentThreadHandle)
        {
            return currentThread();
        }
        return handles.Find(handle);
    }

    std::shared_ptr<KernelObject> ObjectManager::FindNamed(const std::string& name) const
    {
        std::scoped_lock lock(mutex);
        const auto it = names.find(Lowered(name));
        return it == names.end() ? nullptr : it->second.lock();
    }

    void ObjectManager::InsertNamed(const std::string& name, const std::shared_ptr<KernelObject>& object)
    {
        std::scoped_lock lock(mutex);
        names[Lowered(name)] = object;
    }

    void ObjectManager::BindExports(ExportTable& exports)
    {
        using bjit::guest::CallFrame;
        using bjit::guest::CallingConvention;

        exports.BindData(ordinal::ExEventObjectType, TypeObject(ObjectType::Event));
        exports.BindData(ordinal::ExMutantObjectType, TypeObject(ObjectType::Mutant));
        exports.BindData(ordinal::ExSemaphoreObjectType, TypeObject(ObjectType::Semaphore));
        exports.BindData(ordinal::ExTimerObjectType, TypeObject(ObjectType::Timer));
        exports.BindData(ordinal::IoDeviceObjectType, TypeObject(ObjectType::Device));
        exports.BindData(ordinal::IoFileObjectType, TypeObject(ObjectType::File));
        exports.BindData(ordinal::ObDirectoryObjectType, TypeObject(ObjectType::Directory));
        exports.BindData(ordinal::ObSymbolicLinkObjectType, TypeObject(ObjectType::SymbolicLink));
        exports.BindData(ordinal::PsThreadObjectType, TypeObject(ObjectType::Thread));

        // NTSTATUS NtClose(HANDLE Handle)
        exports.Bind(ordinal::NtClose, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            frame.SetResult(handles.Close(frame.GetArgument(0)) ? status::Success : status::InvalidHandle);
        });
        // NTSTATUS NtDuplicateObject(HANDLE SourceHandle, PHANDLE TargetHandle, ULONG Options)
        exports.Bind(ordinal::NtDuplicateObject, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            const std::uint32_t source = frame.GetArgument(0);
            auto object = Reference(source);
            if (!object)
            {
                frame.SetResult(status::InvalidHandle);
                return;
            }
            const std::uint32_t handle = handles.Insert(std::move(object));
            if (frame.GetArgument(2) & DuplicateCloseSource)
            {
                handles.Close(source);
            }
            if (const bjit::guest::Address out = frame.GetArgument(1))
            {
                bjit::guest::Store(out, handle);
            }
            frame.SetResult(status::Success);
        });
        // NTSTATUS ObReferenceObjectByHandle(HANDLE Handle, POBJECT_TYPE ObjectType, PVOID* ReturnedObject)
        exports.Bind(ordinal::ObReferenceObjectByHandle, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            auto object = Reference(frame.GetArgument(0));
            const bjit::guest::Address out = frame.GetArgument(2);
            if (!object)
            {
                bjit::guest::Store<bjit::guest::Address>(out, 0);
                frame.SetResult(status::InvalidHandle);
                return;
            }
            const bjit::guest::Address expected = frame.GetArgument(1);
            if (expected != 0 && expected != TypeObject(object->GetType()))
            {
                bjit::guest::Store<bjit::guest::Address>(out, 0);
                frame.SetResult(status::ObjectTypeMismatch);
                return;
            }
            const bjit::guest::Address body = object->GetBody();
            {
                std::scoped_lock lock(mutex);
                auto& entry = pointerReferences[body];
                entry.first = std::move(object);
                entry.second++;
            }
            bjit::guest::Store(out, body);
            frame.SetResult(status::Success);
        });
        // VOID FASTCALL ObfDereferenceObject(PVOID Object)
        exports.Bind(ordinal::ObfDereferenceObject, CallingConvention::Fastcall, 1, [this](CallFrame& frame)
        {
            std::shared_ptr<KernelObject> released;
            std::scoped_lock lock(mutex);
            const auto it = pointerReferences.find(frame.GetArgument(0));
            if (it != pointerReferences.end() && --it->second.second == 0)
            {
                // Destroyed after the lock: an object may release title memory.
                released = std::move(it->second.first);
                pointerReferences.erase(it);
            }
        });
    }
}

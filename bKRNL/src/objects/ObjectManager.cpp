#include "objects/ObjectManager.hpp"

#include "Status.hpp"

#include <algorithm>
#include <cctype>

namespace bkrnl
{
    namespace
    {
        namespace ordinal
        {
            constexpr std::uint32_t ExEventObjectType = 16;
            constexpr std::uint32_t ExMutantObjectType = 22;
            constexpr std::uint32_t ExSemaphoreObjectType = 30;
            constexpr std::uint32_t ExTimerObjectType = 31;
            constexpr std::uint32_t IoDeviceObjectType = 70;
            constexpr std::uint32_t IoFileObjectType = 71;
            constexpr std::uint32_t NtClose = 187;
            constexpr std::uint32_t NtDuplicateObject = 197;
            constexpr std::uint32_t ObDirectoryObjectType = 240;
            constexpr std::uint32_t ObReferenceObjectByHandle = 246;
            constexpr std::uint32_t ObSymbolicLinkObjectType = 249;
            constexpr std::uint32_t ObfDereferenceObject = 250;
            constexpr std::uint32_t PsThreadObjectType = 259;
        }

        constexpr std::uint32_t s_DuplicateCloseSource = 1;

        // OBJECT_TYPE: the procedures, which titles never call, and the pool tag.
        struct ObjectTypeLayout
        {
            bjit::guest::Address AllocateProcedure;
            bjit::guest::Address FreeProcedure;
            bjit::guest::Address CloseProcedure;
            bjit::guest::Address DeleteProcedure;
            bjit::guest::Address ParseProcedure;
            bjit::guest::Address DefaultObject;
            std::uint32_t PoolTag;
        };

        static_assert(sizeof(ObjectTypeLayout) == 0x1C);

        constexpr std::uint32_t tag(const char (&name)[5])
        {
            return std::uint32_t(std::uint8_t(name[0])) | std::uint32_t(std::uint8_t(name[1])) << 8 | std::uint32_t(std::uint8_t(name[2])) << 16 | std::uint32_t(std::uint8_t(name[3])) << 24;
        }

        constexpr std::array<std::uint32_t, static_cast<std::size_t>(ObjectType::Count)> s_PoolTags = {
            tag("Even"),
            tag("Sema"),
            tag("Muta"),
            tag("Time"),
            tag("Thre"),
            tag("File"),
            tag("Symb"),
            tag("Devi"),
            tag("Dire"),
        };

        std::string lowered(std::string name)
        {
            std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c)
            {
                return static_cast<char>(std::tolower(c));
            });
            return name;
        }
    }

    void ObjectManager::initialize(KernelData& data)
    {
        for (std::size_t i = 0; i < m_TypeObjects.size(); i++)
        {
            m_TypeObjects[i] = data.allocate(sizeof(ObjectTypeLayout), 4);
            ObjectTypeLayout layout{};
            layout.PoolTag = s_PoolTags[i];
            bjit::guest::Store(m_TypeObjects[i], layout);
        }
    }

    std::shared_ptr<KernelObject> ObjectManager::reference(std::uint32_t handle) const
    {
        if (handle == CurrentThreadHandle)
        {
            return m_CurrentThread();
        }
        return m_Handles.find(handle);
    }

    std::shared_ptr<KernelObject> ObjectManager::findNamed(const std::string& name) const
    {
        std::scoped_lock lock(m_Mutex);
        const auto it = m_Names.find(lowered(name));
        return it == m_Names.end() ? nullptr : it->second.lock();
    }

    void ObjectManager::insertNamed(const std::string& name, const std::shared_ptr<KernelObject>& object)
    {
        std::scoped_lock lock(m_Mutex);
        m_Names[lowered(name)] = object;
    }

    void ObjectManager::bindExports(ExportTable& exports)
    {
        using bjit::guest::CallFrame;
        using bjit::guest::CallingConvention;

        exports.bindData(ordinal::ExEventObjectType, typeObject(ObjectType::Event));
        exports.bindData(ordinal::ExMutantObjectType, typeObject(ObjectType::Mutant));
        exports.bindData(ordinal::ExSemaphoreObjectType, typeObject(ObjectType::Semaphore));
        exports.bindData(ordinal::ExTimerObjectType, typeObject(ObjectType::Timer));
        exports.bindData(ordinal::IoDeviceObjectType, typeObject(ObjectType::Device));
        exports.bindData(ordinal::IoFileObjectType, typeObject(ObjectType::File));
        exports.bindData(ordinal::ObDirectoryObjectType, typeObject(ObjectType::Directory));
        exports.bindData(ordinal::ObSymbolicLinkObjectType, typeObject(ObjectType::SymbolicLink));
        exports.bindData(ordinal::PsThreadObjectType, typeObject(ObjectType::Thread));

        // NTSTATUS NtClose(HANDLE Handle)
        exports.bind(ordinal::NtClose, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            frame.SetResult(m_Handles.close(frame.GetArgument(0)) ? status::Success : status::InvalidHandle);
        });
        // NTSTATUS NtDuplicateObject(HANDLE SourceHandle, PHANDLE TargetHandle, ULONG Options)
        exports.bind(ordinal::NtDuplicateObject, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            const std::uint32_t source = frame.GetArgument(0);
            auto object = reference(source);
            if (!object)
            {
                frame.SetResult(status::InvalidHandle);
                return;
            }
            const std::uint32_t handle = m_Handles.insert(std::move(object));
            if (frame.GetArgument(2) & s_DuplicateCloseSource)
            {
                m_Handles.close(source);
            }
            if (const bjit::guest::Address out = frame.GetArgument(1))
            {
                bjit::guest::Store(out, handle);
            }
            frame.SetResult(status::Success);
        });
        // NTSTATUS ObReferenceObjectByHandle(HANDLE Handle, POBJECT_TYPE ObjectType, PVOID* ReturnedObject)
        exports.bind(ordinal::ObReferenceObjectByHandle, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            auto object = reference(frame.GetArgument(0));
            const bjit::guest::Address out = frame.GetArgument(2);
            if (!object)
            {
                bjit::guest::Store<bjit::guest::Address>(out, 0);
                frame.SetResult(status::InvalidHandle);
                return;
            }
            const bjit::guest::Address expected = frame.GetArgument(1);
            if (expected != 0 && expected != typeObject(object->type()))
            {
                bjit::guest::Store<bjit::guest::Address>(out, 0);
                frame.SetResult(status::ObjectTypeMismatch);
                return;
            }
            const bjit::guest::Address body = object->body();
            {
                std::scoped_lock lock(m_Mutex);
                auto& entry = m_PointerReferences[body];
                entry.first = std::move(object);
                entry.second++;
            }
            bjit::guest::Store(out, body);
            frame.SetResult(status::Success);
        });
        // VOID FASTCALL ObfDereferenceObject(PVOID Object)
        exports.bind(ordinal::ObfDereferenceObject, CallingConvention::Fastcall, 1, [this](CallFrame& frame)
        {
            std::shared_ptr<KernelObject> released;
            std::scoped_lock lock(m_Mutex);
            const auto it = m_PointerReferences.find(frame.GetArgument(0));
            if (it != m_PointerReferences.end() && --it->second.second == 0)
            {
                // Destroyed after the lock: an object may release title memory.
                released = std::move(it->second.first);
                m_PointerReferences.erase(it);
            }
        });
    }
}

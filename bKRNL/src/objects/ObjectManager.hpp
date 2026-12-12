#pragma once

#include "exports/ExportTable.hpp"
#include "memory/KernelData.hpp"
#include "objects/HandleTable.hpp"
#include "objects/KernelObject.hpp"

#include <array>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace bkrnl
{
    // Pseudo handles that name the current thread and process.
    constexpr std::uint32_t CurrentThreadHandle = 0xFFFFFFFE;
    constexpr std::uint32_t CurrentProcessHandle = 0xFFFFFFFF;

    // The object manager: handles, pointer references, names, and the object type objects
    // titles compare against. Thread-safe.
    class ObjectManager
    {
    public:
        // Resolves the current thread's object, for the CurrentThreadHandle pseudo handle.
        using CurrentThreadResolver = std::function<std::shared_ptr<KernelObject>()>;

        explicit ObjectManager(CurrentThreadResolver currentThread) noexcept :
            m_CurrentThread(std::move(currentThread))
        {
        }

        // Creates the type objects in kernel data, once the memory manager has reserved it.
        void initialize(KernelData& data);

        void bindExports(ExportTable& exports);

        // The OBJECT_TYPE in title memory for a type.
        bjit::guest::Address typeObject(ObjectType type) const noexcept
        {
            return m_TypeObjects[static_cast<std::size_t>(type)];
        }

        std::uint32_t insert(std::shared_ptr<KernelObject> object)
        {
            return m_Handles.insert(std::move(object));
        }

        // The object a handle refers to, including the current thread pseudo handle.
        std::shared_ptr<KernelObject> reference(std::uint32_t handle) const;

        bool close(std::uint32_t handle)
        {
            return m_Handles.close(handle);
        }

        // Named objects. A name lasts as long as its object.
        std::shared_ptr<KernelObject> findNamed(const std::string& name) const;
        void insertNamed(const std::string& name, const std::shared_ptr<KernelObject>& object);

    private:
        HandleTable m_Handles;
        CurrentThreadResolver m_CurrentThread;
        std::array<bjit::guest::Address, static_cast<std::size_t>(ObjectType::Count)> m_TypeObjects{};

        mutable std::mutex m_Mutex;
        // Pointer references by body: the object and how many references the title holds.
        std::unordered_map<bjit::guest::Address, std::pair<std::shared_ptr<KernelObject>, std::uint32_t>> m_PointerReferences;
        // Case-insensitive names, lower-cased.
        std::unordered_map<std::string, std::weak_ptr<KernelObject>> m_Names;
    };
}

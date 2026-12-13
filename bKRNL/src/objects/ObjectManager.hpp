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
    constexpr std::uint32_t CurrentThreadHandle = 0xFFFFFFFE;  ///< The pseudo handle that names the current thread.
    constexpr std::uint32_t CurrentProcessHandle = 0xFFFFFFFF; ///< The pseudo handle that names the current process.

    /// The object manager: handles, pointer references, names, and the object type objects
    /// titles compare against.
    ///
    /// @note Thread-safe.
    class ObjectManager
    {
    public:
        /// Resolves the current thread's object, for the CurrentThreadHandle pseudo handle.
        using CurrentThreadResolver = std::function<std::shared_ptr<KernelObject>()>;

        /// Makes an object manager with no handles, names or type objects.
        ///
        /// @param currentThreadResolver Resolves the calling thread's object; called on the
        ///        thread that references CurrentThreadHandle.
        explicit ObjectManager(CurrentThreadResolver currentThreadResolver) noexcept :
            currentThread(std::move(currentThreadResolver))
        {
        }

        /// Creates the type objects in kernel data, once the memory manager has reserved it.
        ///
        /// @param data The kernel data the OBJECT_TYPEs are allocated in.
        void Initialize(KernelData& data);

        /// Binds the type object data exports and NtClose, NtDuplicateObject,
        /// ObReferenceObjectByHandle and ObfDereferenceObject.
        ///
        /// @param exports The table to bind them in.
        /// @note Call after Initialize, whose type objects the data exports resolve to.
        void BindExports(ExportTable& exports);

        /// Finds the type object of a kind of object.
        ///
        /// @param type The kind; not ObjectType::Count.
        /// @return The OBJECT_TYPE in title memory, or 0 before Initialize.
        bjit::guest::Address TypeObject(ObjectType type) const noexcept
        {
            return typeObjects[static_cast<std::size_t>(type)];
        }

        /// Opens a handle to an object.
        ///
        /// @param object The object, which the handle holds alive.
        /// @return The handle.
        std::uint32_t Insert(std::shared_ptr<KernelObject> object)
        {
            return handles.Insert(std::move(object));
        }

        /// Finds the object a handle refers to, the CurrentThreadHandle pseudo handle included.
        ///
        /// @param handle The handle.
        /// @return The object, or null when @p handle is not open.
        std::shared_ptr<KernelObject> Reference(std::uint32_t handle) const;

        /// Closes a handle.
        ///
        /// @param handle The handle.
        /// @return Whether @p handle was open.
        bool Close(std::uint32_t handle)
        {
            return handles.Close(handle);
        }

        /// Finds a named object.
        ///
        /// @param name The name, compared without case.
        /// @return The object, or null when no living object has @p name.
        std::shared_ptr<KernelObject> FindNamed(const std::string& name) const;
        /// Names an object, replacing any object the name had. A name lasts as long as its
        /// object: the manager does not hold the object alive.
        ///
        /// @param name The name, compared without case.
        /// @param object The object.
        void InsertNamed(const std::string& name, const std::shared_ptr<KernelObject>& object);

    private:
        HandleTable handles;                 ///< The title's handles.
        CurrentThreadResolver currentThread; ///< Resolves CurrentThreadHandle.
        /// The OBJECT_TYPE of each kind of object, in kernel data.
        std::array<bjit::guest::Address, static_cast<std::size_t>(ObjectType::Count)> typeObjects{};

        mutable std::mutex mutex; ///< Guards pointerReferences and names.
        /// Pointer references by body: the object and how many references the title holds.
        std::unordered_map<bjit::guest::Address, std::pair<std::shared_ptr<KernelObject>, std::uint32_t>> pointerReferences;
        /// Case-insensitive names, lower-cased.
        std::unordered_map<std::string, std::weak_ptr<KernelObject>> names;
    };
}

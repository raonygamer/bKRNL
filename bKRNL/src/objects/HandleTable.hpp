#pragma once

#include "objects/KernelObject.hpp"

#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace bkrnl
{
    /// The title's handles.
    ///
    /// Like the Xbox kernel's, handles are nonzero multiples of four, so they never collide with
    /// the pseudo handles -1 and -2.
    ///
    /// @note Thread-safe.
    class HandleTable
    {
    public:
        /// Opens a handle to an object.
        ///
        /// @param object The object, which the handle holds alive.
        /// @return The handle: the next free multiple of four, wrapping below 0xFFFFFFF0.
        std::uint32_t Insert(std::shared_ptr<KernelObject> object);
        /// Finds the object a handle refers to.
        ///
        /// @param handle The handle.
        /// @return The object, or null when @p handle is not open.
        std::shared_ptr<KernelObject> Find(std::uint32_t handle) const;
        /// Closes a handle; the object is destroyed outside the lock where it was the last
        /// reference.
        ///
        /// @param handle The handle.
        /// @return Whether @p handle was open.
        bool Close(std::uint32_t handle);

    private:
        mutable std::mutex mutex;                                                 ///< Guards objects and next.
        std::unordered_map<std::uint32_t, std::shared_ptr<KernelObject>> objects; ///< The open handles.
        std::uint32_t next = 4;                                                   ///< The handle Insert tries first.
    };
}

#pragma once

#include "objects/KernelObject.hpp"

#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace bkrnl
{
    // The title's handles. Like the Xbox kernel's, handles are nonzero multiples of four, so
    // they never collide with the pseudo handles -1 and -2. Thread-safe.
    class HandleTable
    {
    public:
        std::uint32_t insert(std::shared_ptr<KernelObject> object);
        std::shared_ptr<KernelObject> find(std::uint32_t handle) const;
        // Returns whether the handle was open.
        bool close(std::uint32_t handle);

    private:
        mutable std::mutex m_Mutex;
        std::unordered_map<std::uint32_t, std::shared_ptr<KernelObject>> m_Objects;
        std::uint32_t m_Next = 4;
    };
}

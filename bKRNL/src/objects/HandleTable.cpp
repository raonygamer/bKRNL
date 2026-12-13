#include "objects/HandleTable.hpp"

namespace bkrnl
{
    std::uint32_t HandleTable::Insert(std::shared_ptr<KernelObject> object)
    {
        std::scoped_lock lock(mutex);
        while (next == 0 || next >= 0xFFFFFFF0 || objects.contains(next))
        {
            next = next >= 0xFFFFFFF0 ? 4 : next + 4;
        }
        const std::uint32_t handle = next;
        next += 4;
        objects.emplace(handle, std::move(object));
        return handle;
    }

    std::shared_ptr<KernelObject> HandleTable::Find(std::uint32_t handle) const
    {
        std::scoped_lock lock(mutex);
        const auto it = objects.find(handle);
        return it == objects.end() ? nullptr : it->second;
    }

    bool HandleTable::Close(std::uint32_t handle)
    {
        std::shared_ptr<KernelObject> closed;
        std::scoped_lock lock(mutex);
        const auto it = objects.find(handle);
        if (it == objects.end())
        {
            return false;
        }
        // Destroyed after the lock is released: a thread object releases title memory.
        closed = std::move(it->second);
        objects.erase(it);
        return true;
    }
}

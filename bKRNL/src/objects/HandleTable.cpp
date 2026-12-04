#include "objects/HandleTable.hpp"

namespace bkrnl
{
    std::uint32_t HandleTable::insert(std::shared_ptr<KernelObject> object)
    {
        std::scoped_lock lock(m_Mutex);
        while (m_Next == 0 || m_Next >= 0xFFFFFFF0 || m_Objects.contains(m_Next))
        {
            m_Next = m_Next >= 0xFFFFFFF0 ? 4 : m_Next + 4;
        }
        const std::uint32_t handle = m_Next;
        m_Next += 4;
        m_Objects.emplace(handle, std::move(object));
        return handle;
    }

    std::shared_ptr<KernelObject> HandleTable::find(std::uint32_t handle) const
    {
        std::scoped_lock lock(m_Mutex);
        const auto it = m_Objects.find(handle);
        return it == m_Objects.end() ? nullptr : it->second;
    }

    bool HandleTable::close(std::uint32_t handle)
    {
        std::shared_ptr<KernelObject> closed;
        std::scoped_lock lock(m_Mutex);
        const auto it = m_Objects.find(handle);
        if (it == m_Objects.end())
        {
            return false;
        }
        // Destroyed after the lock is released: a thread object releases title memory.
        closed = std::move(it->second);
        m_Objects.erase(it);
        return true;
    }
}

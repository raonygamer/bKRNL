#include "dispatch/DPCQueue.hpp"

#include "dispatch/DispatcherLayout.hpp"

#include <algorithm>
#include <cstddef>

namespace bkrnl
{
    namespace
    {
        bjit::Address insertedOf(bjit::Address dpc)
        {
            return dpc + static_cast<bjit::Address>(offsetof(layout::KDPC, Inserted));
        }
    }

    bool DPCQueue::insert(bjit::Address dpc, std::uint32_t argument1, std::uint32_t argument2)
    {
        {
            std::scoped_lock lock(m_Mutex);
            if (bjit::load<std::uint8_t>(insertedOf(dpc)) != 0)
            {
                return false;
            }
            bjit::store<std::uint8_t>(insertedOf(dpc), 1);
            bjit::store(dpc + static_cast<bjit::Address>(offsetof(layout::KDPC, SystemArgument1)), argument1);
            bjit::store(dpc + static_cast<bjit::Address>(offsetof(layout::KDPC, SystemArgument2)), argument2);
            m_Queue.push_back(dpc);
        }
        m_Queued.notify_one();
        return true;
    }

    bool DPCQueue::remove(bjit::Address dpc)
    {
        std::scoped_lock lock(m_Mutex);
        const auto it = std::find(m_Queue.begin(), m_Queue.end(), dpc);
        if (it == m_Queue.end())
        {
            return false;
        }
        m_Queue.erase(it);
        bjit::store<std::uint8_t>(insertedOf(dpc), 0);
        return true;
    }

    std::optional<DPCQueue::Entry> DPCQueue::next()
    {
        std::unique_lock lock(m_Mutex);
        m_Queued.wait(lock, [this]
        {
            return m_Stopped || !m_Queue.empty();
        });
        if (m_Stopped)
        {
            return std::nullopt;
        }
        const bjit::Address dpc = m_Queue.front();
        m_Queue.pop_front();
        const auto fields = bjit::load<layout::KDPC>(dpc);
        bjit::store<std::uint8_t>(insertedOf(dpc), 0);
        return Entry{ fields.DeferredRoutine, dpc, fields.DeferredContext, fields.SystemArgument1, fields.SystemArgument2 };
    }

    void DPCQueue::stop()
    {
        {
            std::scoped_lock lock(m_Mutex);
            m_Stopped = true;
        }
        m_Queued.notify_all();
    }
}

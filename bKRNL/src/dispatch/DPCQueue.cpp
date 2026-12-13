#include "dispatch/DPCQueue.hpp"

#include "dispatch/DispatcherLayout.hpp"

#include <algorithm>
#include <cstddef>

namespace bkrnl
{
    namespace
    {
        /// Finds a DPC's Inserted field, which records whether it is queued.
        ///
        /// @param dpc The KDPC's guest address.
        /// @return The field's guest address.
        bjit::guest::Address InsertedOf(bjit::guest::Address dpc)
        {
            return dpc + static_cast<bjit::guest::Address>(offsetof(layout::KDPC, Inserted));
        }
    }

    bool DPCQueue::Insert(bjit::guest::Address dpc, std::uint32_t argument1, std::uint32_t argument2)
    {
        {
            std::scoped_lock lock(mutex);
            if (bjit::guest::Load<std::uint8_t>(InsertedOf(dpc)) != 0)
            {
                return false;
            }
            bjit::guest::Store<std::uint8_t>(InsertedOf(dpc), 1);
            bjit::guest::Store(dpc + static_cast<bjit::guest::Address>(offsetof(layout::KDPC, SystemArgument1)), argument1);
            bjit::guest::Store(dpc + static_cast<bjit::guest::Address>(offsetof(layout::KDPC, SystemArgument2)), argument2);
            queue.push_back(dpc);
        }
        queued.notify_one();
        return true;
    }

    bool DPCQueue::Remove(bjit::guest::Address dpc)
    {
        std::scoped_lock lock(mutex);
        const auto it = std::find(queue.begin(), queue.end(), dpc);
        if (it == queue.end())
        {
            return false;
        }
        queue.erase(it);
        bjit::guest::Store<std::uint8_t>(InsertedOf(dpc), 0);
        return true;
    }

    std::optional<DPCQueue::Entry> DPCQueue::Next()
    {
        std::unique_lock lock(mutex);
        queued.wait(lock, [this]
        {
            return stopped || !queue.empty();
        });
        if (stopped)
        {
            return std::nullopt;
        }
        const bjit::guest::Address dpc = queue.front();
        queue.pop_front();
        const auto fields = bjit::guest::Load<layout::KDPC>(dpc);
        bjit::guest::Store<std::uint8_t>(InsertedOf(dpc), 0);
        return Entry{ fields.DeferredRoutine, dpc, fields.DeferredContext, fields.SystemArgument1, fields.SystemArgument2 };
    }

    void DPCQueue::Stop()
    {
        {
            std::scoped_lock lock(mutex);
            stopped = true;
        }
        queued.notify_all();
    }
}

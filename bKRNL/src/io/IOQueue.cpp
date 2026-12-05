#include "io/IOQueue.hpp"

#include "host/ThreadName.hpp"

#include <format>

namespace bkrnl
{
    IOQueue::IOQueue(unsigned workers)
    {
        m_Workers.reserve(workers);
        for (unsigned i = 0; i < workers; i++)
        {
            m_Workers.emplace_back([this, i](std::stop_token stop)
            {
                host::nameThisThread(std::format("Kernel IO {}", i + 1));
                run(stop);
            });
        }
    }

    IOQueue::~IOQueue()
    {
        for (std::jthread& worker : m_Workers)
        {
            worker.request_stop();
        }
        m_Workers.clear();
    }

    void IOQueue::submit(Request request)
    {
        {
            std::scoped_lock lock(m_Mutex);
            m_Requests.push_back(std::move(request));
        }
        m_Queued.notify_one();
    }

    void IOQueue::run(std::stop_token stop)
    {
        std::unique_lock lock(m_Mutex);
        for (;;)
        {
            m_Queued.wait(lock, stop, [this]
            {
                return !m_Requests.empty();
            });
            if (m_Requests.empty())
            {
                return;
            }
            Request request = std::move(m_Requests.front());
            m_Requests.pop_front();
            lock.unlock();
            request();
            lock.lock();
        }
    }
}

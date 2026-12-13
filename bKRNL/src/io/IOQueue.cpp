#include "io/IOQueue.hpp"

#include "host/ThreadName.hpp"

#include <format>

namespace bkrnl
{
    IOQueue::IOQueue(unsigned workerCount)
    {
        workers.reserve(workerCount);
        for (unsigned i = 0; i < workerCount; i++)
        {
            workers.emplace_back([this, i](std::stop_token stop)
            {
                host::NameThisThread(std::format("Kernel IO {}", i + 1));
                Run(stop);
            });
        }
    }

    IOQueue::~IOQueue()
    {
        for (std::jthread& worker : workers)
        {
            worker.request_stop();
        }
        workers.clear();
    }

    void IOQueue::Submit(Request request)
    {
        {
            std::scoped_lock lock(mutex);
            requests.push_back(std::move(request));
        }
        queued.notify_one();
    }

    void IOQueue::Run(std::stop_token stop)
    {
        std::unique_lock lock(mutex);
        for (;;)
        {
            queued.wait(lock, stop, [this]
            {
                return !requests.empty();
            });
            if (requests.empty())
            {
                return;
            }
            Request request = std::move(requests.front());
            requests.pop_front();
            lock.unlock();
            request();
            lock.lock();
        }
    }
}

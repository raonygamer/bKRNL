#pragma once

#include <condition_variable>
#include <mutex>

namespace bkrnl
{
    // What raising IRQL to DISPATCH_LEVEL guarantees on the Xbox's single processor: no other
    // thread at that level, including the DPC thread, runs at the same time. Unlike a mutex,
    // any thread may release it, so that a thread that ends while raised does not keep it.
    class DispatchLevelLock
    {
    public:
        void acquire()
        {
            std::unique_lock lock(m_Mutex);
            m_Released.wait(lock, [this]
            {
                return !m_Held;
            });
            m_Held = true;
        }

        void release()
        {
            {
                std::scoped_lock lock(m_Mutex);
                m_Held = false;
            }
            m_Released.notify_one();
        }

    private:
        std::mutex m_Mutex;
        std::condition_variable m_Released;
        bool m_Held = false;
    };
}

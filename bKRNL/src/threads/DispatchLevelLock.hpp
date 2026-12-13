#pragma once

#include <condition_variable>
#include <mutex>

namespace bkrnl
{
    /// What raising IRQL to DISPATCH_LEVEL guarantees on the Xbox's single processor: no other
    /// thread at that level, including the DPC thread, runs at the same time.
    ///
    /// Unlike a mutex, any thread may release it, so that a thread that ends while raised does
    /// not keep it.
    class DispatchLevelLock
    {
    public:
        /// Waits until no thread holds the lock, and takes it.
        void Acquire()
        {
            std::unique_lock lock(mutex);
            released.wait(lock, [this]
            {
                return !held;
            });
            held = true;
        }

        /// Releases the lock and wakes one thread waiting for it; any thread may call it.
        void Release()
        {
            {
                std::scoped_lock lock(mutex);
                held = false;
            }
            released.notify_one();
        }

    private:
        std::mutex mutex;                 ///< Guards held.
        std::condition_variable released; ///< Notified when the lock is released.
        bool held = false;                ///< Whether a thread holds the lock.
    };
}

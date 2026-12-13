#pragma once

#include <bjit/MoveOnlyFunction.hpp>

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

namespace bkrnl
{
    /// Host threads that carry out the title's asynchronous IO requests, so that a title
    /// thread that issues one goes on running.
    ///
    /// Requests run in the order they were queued when one worker is free.
    class IOQueue
    {
    public:
        /// An IO request, which runs on a worker.
        using Request = bjit::MoveOnlyFunction<void()>;

        /// Starts the workers, named "Kernel IO 1" and on.
        ///
        /// @param workerCount How many requests may run at once.
        explicit IOQueue(unsigned workerCount);
        IOQueue(const IOQueue&) = delete;
        IOQueue& operator=(const IOQueue&) = delete;
        /// Stops the workers, once they have run every queued request, and waits for them.
        ~IOQueue();

        /// Queues a request for the next free worker.
        ///
        /// @param request The request.
        /// @note Thread-safe.
        void Submit(Request request);

    private:
        /// Runs queued requests until a stop is requested and none is left.
        ///
        /// @param stop The worker's stop token.
        void Run(std::stop_token stop);

        std::mutex mutex;                   ///< Guards requests.
        std::condition_variable_any queued; ///< Signaled when a request is queued.
        std::deque<Request> requests;       ///< The requests no worker has taken, oldest first.
        std::vector<std::jthread> workers;  ///< The worker threads.
    };
}

#pragma once

#include <bjit/MoveOnlyFunction.hpp>

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

namespace bkrnl
{
    // Host threads that carry out the title's asynchronous IO requests, so that a title
    // thread that issues one goes on running. Requests run in the order they were queued
    // when one worker is free; the workers stop, finishing queued requests, when the queue
    // is destroyed.
    class IOQueue
    {
    public:
        using Request = bjit::MoveOnlyFunction<void()>;

        explicit IOQueue(unsigned workers);
        IOQueue(const IOQueue&) = delete;
        IOQueue& operator=(const IOQueue&) = delete;
        ~IOQueue();

        void submit(Request request);

    private:
        void run(std::stop_token stop);

        std::mutex m_Mutex;
        std::condition_variable_any m_Queued;
        std::deque<Request> m_Requests;
        std::vector<std::jthread> m_Workers;
    };
}

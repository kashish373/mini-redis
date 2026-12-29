#pragma once

#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>

// A fixed number of worker threads that run submitted tasks.
class ThreadPool {
public:
    explicit ThreadPool(std::size_t threadCount);
    ~ThreadPool();

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    // Runs the task if a worker is free. Returns false when all of them are busy,
    // so the caller can refuse a client instead of leaving it waiting in a queue.
    bool trySubmit(std::function<void()> task);

    // Finishes the running tasks and joins every thread.
    void stop();

private:
    void work();

    std::mutex mutex_;
    std::condition_variable wakeWorker_;
    std::queue<std::function<void()>> tasks_;
    std::size_t unfinished_ = 0;  // waiting + running tasks
    bool stopping_ = false;
    std::vector<std::thread> workers_;
};

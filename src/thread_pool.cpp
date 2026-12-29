#include "thread_pool.hpp"

#include <exception>
#include <iostream>

ThreadPool::ThreadPool(std::size_t threadCount) {
    workers_.reserve(threadCount);
    for (std::size_t i = 0; i < threadCount; ++i) {
        workers_.emplace_back([this] { work(); });
    }
}

ThreadPool::~ThreadPool() { stop(); }

bool ThreadPool::trySubmit(std::function<void()> task) {
    {
        std::lock_guard lock(mutex_);
        if (stopping_ || unfinished_ == workers_.size()) {
            return false;
        }
        ++unfinished_;
        tasks_.push(std::move(task));
    }
    wakeWorker_.notify_one();
    return true;
}

void ThreadPool::stop() {
    {
        std::lock_guard lock(mutex_);
        stopping_ = true;
    }
    wakeWorker_.notify_all();
    for (std::thread& worker : workers_) {
        if (worker.joinable()) {
            worker.join();
        }
    }
}

void ThreadPool::work() {
    while (true) {
        std::function<void()> task;
        {
            std::unique_lock lock(mutex_);
            wakeWorker_.wait(lock, [this] { return stopping_ || !tasks_.empty(); });
            if (tasks_.empty()) {
                return;  // stopping, and nothing is left to do
            }
            task = std::move(tasks_.front());
            tasks_.pop();
        }
        try {
            task();
        } catch (const std::exception& e) {
            std::cerr << "Task failed: " << e.what() << '\n';
        }
        std::lock_guard lock(mutex_);
        --unfinished_;
    }
}

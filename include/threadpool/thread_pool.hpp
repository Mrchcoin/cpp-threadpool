// thread_pool.hpp — a small, header-only fixed-size thread pool for C++17.
//
// Submit any callable; get back a std::future for its result. A single
// mutex-guarded queue feeds N worker threads, which block on a condition
// variable when idle (no busy-waiting). Shutdown is graceful: queued tasks run
// to completion before the workers exit, and the destructor joins every thread.
//
// Clean-room, original implementation of a well-known concurrency primitive.
#pragma once

#include <atomic>
#include <condition_variable>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <queue>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace tp {

class ThreadPool {
public:
    // Creates a pool with the given number of worker threads. A count of 0 (or
    // an unknown hardware concurrency) falls back to a single worker.
    explicit ThreadPool(std::size_t threads = std::thread::hardware_concurrency()) {
        if (threads == 0) {
            threads = 1;
        }
        workers_.reserve(threads);
        for (std::size_t i = 0; i < threads; ++i) {
            workers_.emplace_back([this] { worker_loop(); });
        }
    }

    ~ThreadPool() { shutdown(); }

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    // Submits a callable and returns a future for its result. The callable runs
    // on a worker thread; exceptions it throws are delivered through the future.
    template <class F, class... Args>
    auto submit(F&& f, Args&&... args)
        -> std::future<std::invoke_result_t<F, Args...>> {
        using result_t = std::invoke_result_t<F, Args...>;

        // packaged_task is move-only, so wrap it in a shared_ptr to store the
        // type-erased job in a std::function.
        auto job = std::make_shared<std::packaged_task<result_t()>>(
            std::bind(std::forward<F>(f), std::forward<Args>(args)...));
        std::future<result_t> result = job->get_future();

        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_) {
                throw std::runtime_error("ThreadPool::submit called after shutdown");
            }
            tasks_.emplace([job] { (*job)(); });
        }
        cv_.notify_one();
        return result;
    }

    // Stops accepting work, lets the queued tasks drain, and joins all workers.
    // Idempotent and called automatically by the destructor.
    void shutdown() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_) {
                return;
            }
            stopping_ = true;
        }
        cv_.notify_all();
        for (auto& w : workers_) {
            if (w.joinable()) {
                w.join();
            }
        }
    }

    std::size_t size() const noexcept { return workers_.size(); }

    // Approximate number of tasks waiting in the queue.
    std::size_t pending() {
        std::lock_guard<std::mutex> lock(mutex_);
        return tasks_.size();
    }

private:
    void worker_loop() {
        for (;;) {
            std::function<void()> task;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                cv_.wait(lock, [this] { return stopping_ || !tasks_.empty(); });
                if (stopping_ && tasks_.empty()) {
                    return;
                }
                task = std::move(tasks_.front());
                tasks_.pop();
            }
            task();
        }
    }

    std::vector<std::thread> workers_;
    std::queue<std::function<void()>> tasks_;
    std::mutex mutex_;
    std::condition_variable cv_;
    bool stopping_ = false;
};

}  // namespace tp

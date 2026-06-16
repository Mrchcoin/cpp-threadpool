// Minimal dependency-free test harness for ThreadPool. Returns non-zero on any
// failed CHECK so ctest reports the result. Run under ThreadSanitizer to assert
// the absence of data races (see README).
#include "threadpool/thread_pool.hpp"

#include <atomic>
#include <chrono>
#include <iostream>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>
#include <vector>

static int g_failures = 0;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::cerr << "FAIL: " #cond " (" << __FILE__ << ":"           \
                      << __LINE__ << ")\n";                               \
            ++g_failures;                                                 \
        }                                                                 \
    } while (0)

static void returns_result() {
    tp::ThreadPool pool(2);
    auto f = pool.submit([] { return 42; });
    CHECK(f.get() == 42);
}

static void passes_arguments() {
    tp::ThreadPool pool(2);
    auto f = pool.submit([](int a, int b) { return a + b; }, 20, 22);
    CHECK(f.get() == 42);
}

static void runs_all_tasks() {
    tp::ThreadPool pool(4);
    std::atomic<int> counter{0};
    constexpr int n = 1000;

    std::vector<std::future<void>> futures;
    futures.reserve(n);
    for (int i = 0; i < n; ++i) {
        futures.push_back(pool.submit([&counter] { counter.fetch_add(1); }));
    }
    for (auto& f : futures) {
        f.get();
    }
    CHECK(counter.load() == n);
}

static void exception_propagates_through_future() {
    tp::ThreadPool pool(2);
    auto f = pool.submit([]() -> int { throw std::runtime_error("boom"); });
    bool threw = false;
    try {
        f.get();
    } catch (const std::runtime_error& e) {
        threw = std::string(e.what()) == "boom";
    }
    CHECK(threw);
}

static void graceful_shutdown_drains_queue() {
    std::atomic<int> done{0};
    constexpr int n = 200;
    {
        tp::ThreadPool pool(4);
        for (int i = 0; i < n; ++i) {
            pool.submit([&done] {
                std::this_thread::sleep_for(std::chrono::microseconds(50));
                done.fetch_add(1);
            });
        }
        pool.shutdown();  // must let every queued task finish first
    }
    CHECK(done.load() == n);
}

static void submit_after_shutdown_throws() {
    tp::ThreadPool pool(2);
    pool.shutdown();
    bool threw = false;
    try {
        pool.submit([] { return 1; });
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
}

static void uses_multiple_threads() {
    constexpr std::size_t threads = 4;
    tp::ThreadPool pool(threads);
    CHECK(pool.size() == threads);

    std::mutex m;
    std::set<std::thread::id> ids;
    std::vector<std::future<void>> futures;
    for (int i = 0; i < 16; ++i) {
        futures.push_back(pool.submit([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            std::lock_guard<std::mutex> lock(m);
            ids.insert(std::this_thread::get_id());
        }));
    }
    for (auto& f : futures) {
        f.get();
    }
    // With four workers and short sleeps, work must land on more than one thread.
    CHECK(ids.size() >= 2);
}

int main() {
    returns_result();
    passes_arguments();
    runs_all_tasks();
    exception_propagates_through_future();
    graceful_shutdown_drains_queue();
    submit_after_shutdown_throws();
    uses_multiple_threads();

    if (g_failures == 0) {
        std::cout << "all thread_pool tests passed\n";
        return 0;
    }
    std::cerr << g_failures << " check(s) failed\n";
    return 1;
}

// Demonstrates the thread pool: fan a batch of independent jobs across workers
// and collect their results through futures.
//
//   cmake -S . -B build && cmake --build build && ./build/demo
#include "threadpool/thread_pool.hpp"

#include <chrono>
#include <cstdint>
#include <iostream>
#include <thread>
#include <vector>

// A deliberately slow "job": sum of squares up to n.
static std::uint64_t work(int n) {
    std::uint64_t acc = 0;
    for (int i = 1; i <= n; ++i) {
        acc += static_cast<std::uint64_t>(i) * i;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));  // simulate I/O
    return acc;
}

int main() {
    tp::ThreadPool pool(4);
    std::cout << "pool size: " << pool.size() << " workers\n";

    const std::vector<int> inputs = {1000, 2000, 3000, 4000, 5000, 6000, 7000, 8000};

    auto start = std::chrono::steady_clock::now();

    std::vector<std::future<std::uint64_t>> futures;
    for (int n : inputs) {
        futures.push_back(pool.submit(work, n));
    }

    for (std::size_t i = 0; i < futures.size(); ++i) {
        std::cout << "  work(" << inputs[i] << ") = " << futures[i].get() << "\n";
    }

    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                       std::chrono::steady_clock::now() - start)
                       .count();
    std::cout << inputs.size() << " jobs (50ms each) finished in " << elapsed
              << "ms across " << pool.size() << " workers "
              << "(serial would be ~" << inputs.size() * 50 << "ms)\n";
    return 0;
}

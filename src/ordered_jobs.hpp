#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <exception>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <vector>

namespace nbl::detail {

inline void check_workers(std::uint32_t workers) {
    if (workers == 0 || workers > 64) {
        throw std::invalid_argument("workers must be in [1, 64]");
    }
}

template<class Evaluate>
auto evaluate_ordered(std::uint32_t count, std::uint32_t workers, Evaluate evaluate) {
    std::vector<std::invoke_result_t<Evaluate, std::uint32_t>> results(count);
    if (workers == 1 || count <= 1) {
        for (std::uint32_t i = 0; i < count; ++i) {
            results[i] = evaluate(i);
        }
        return results;
    }
    std::vector<std::exception_ptr> failures(count);
    std::atomic<std::uint32_t> cursor{0};
    {
        std::vector<std::jthread> threads;
        for (std::uint32_t worker = 0; worker < std::min(count, workers); ++worker) {
            threads.emplace_back([&] {
                for (;;) {
                    const auto i = cursor.fetch_add(1, std::memory_order_relaxed);
                    if (i >= count) {
                        return;
                    }
                    try {
                        results[i] = evaluate(i);
                    } catch (...) {
                        failures[i] = std::current_exception();
                    }
                }
            });
        }
    }
    for (const auto& error : failures) {
        if (error) {
            std::rethrow_exception(error);
        }
    }
    return results;
}

} // namespace nbl::detail

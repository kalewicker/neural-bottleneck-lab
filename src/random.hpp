#pragma once

#include <cstdint>

namespace nbl::detail {

inline constexpr std::uint64_t seed_stride = 0x9e3779b97f4a7c15ULL;

// SplitMix64 finalizer.
constexpr std::uint64_t mix(std::uint64_t word) {
    word = (word ^ (word >> 30U)) * 0xbf58476d1ce4e5b9ULL;
    word = (word ^ (word >> 27U)) * 0x94d049bb133111ebULL;
    return word ^ (word >> 31U);
}

class Random {
public:
    explicit Random(std::uint64_t key) : state_(key) {}

    std::uint64_t next() {
        state_ += seed_stride;
        return mix(state_);
    }

    // The caller supplies a positive bound.
    std::uint32_t bounded(std::uint32_t bound) {
        const auto threshold = (std::uint64_t{0} - bound) % bound;
        for (;;) {
            if (const auto draw = next(); draw >= threshold) {
                return static_cast<std::uint32_t>(draw % bound);
            }
        }
    }

    double unit_open() {
        return (static_cast<double>(next() >> 12U) + 0.5) * 0x1.0p-52;
    }

private:
    std::uint64_t state_;
};

} // namespace nbl::detail

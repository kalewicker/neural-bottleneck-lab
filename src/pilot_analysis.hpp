#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <span>
#include <string_view>

namespace nbl::detail {

inline constexpr std::uint64_t e03_bootstrap_seed = 0x4530332d50414952ULL;
inline constexpr std::size_t e03_bootstrap_draws = 10000;

struct PairedSummary {
    std::optional<double> mean, median;
    std::optional<std::array<double, 2>> interval, missing_bounds;
};

PairedSummary summarize_pairs(std::span<const double> differences, std::size_t missing, double limit);

struct PilotPair {
    std::uint64_t seed;
    std::string_view status;
    bool established;
    std::optional<std::array<double, 4>> differences;
};

void write_paired_csv(std::ostream& out, std::span<const PilotPair> pairs);
void write_paired_report(std::ostream& out, std::span<const PilotPair> pairs);

} // namespace nbl::detail

#include "pilot_analysis.hpp"

#include "random.hpp"

#include <algorithm>
#include <iomanip>
#include <numeric>
#include <ostream>
#include <stdexcept>
#include <vector>

namespace nbl::detail {
namespace {

struct Contrast {
    const char* label;
    const char* metric;
    double limit;
    double margin;
};

constexpr std::array contrasts{
    Contrast{"Reward minus sham", "reward_minus_sham", 1.0, 0.05},
    Contrast{"Reward minus static", "reward_minus_static", 1.0, 0.05},
    Contrast{"Reward intact minus frozen", "reward_intact_minus_frozen", 1.0, 0.05},
    Contrast{"Reward stable minus ancestor", "reward_stable_minus_ancestor", 0.6, -0.03}
};

double percentile(std::span<const double> sorted, double probability) {
    const double rank = probability * static_cast<double>(sorted.size() - 1);
    const auto lower = static_cast<std::size_t>(rank);
    const auto upper = std::min(lower + 1, sorted.size() - 1);
    return sorted[lower] + (rank - static_cast<double>(lower)) * (sorted[upper] - sorted[lower]);
}

} // namespace

PairedSummary summarize_pairs(std::span<const double> differences, std::size_t missing, double limit) {
    if (!(limit > 0.0 && limit <= 1.0) ||
        !std::ranges::all_of(differences, [limit](double d) { return d >= -limit && d <= limit; })) {
        throw std::invalid_argument("paired difference outside endpoint range");
    }
    PairedSummary summary{};
    const auto sum = std::accumulate(differences.begin(), differences.end(), 0.0);
    if (const auto n = differences.size() + missing; n != 0) {
        const auto unobserved = limit * static_cast<double>(missing);
        summary.missing_bounds = std::array{(sum - unobserved) / static_cast<double>(n),
                                            (sum + unobserved) / static_cast<double>(n)};
    }
    if (differences.empty()) {
        return summary;
    }
    const auto n = static_cast<double>(differences.size());
    summary.mean = sum / n;
    std::vector<double> sorted(differences.begin(), differences.end());
    std::ranges::sort(sorted);
    summary.median = percentile(sorted, 0.5);
    if (differences.size() >= 2) {
        Random rng(e03_bootstrap_seed);
        std::vector<double> resampled(e03_bootstrap_draws);
        const auto count = static_cast<std::uint32_t>(differences.size());
        for (auto& estimate : resampled) {
            double sample = 0.0;
            for (std::uint32_t i = 0; i < count; ++i) {
                sample += differences[rng.bounded(count)];
            }
            estimate = sample / n;
        }
        std::ranges::sort(resampled);
        summary.interval = std::array{percentile(resampled, 0.025), percentile(resampled, 0.975)};
    }
    return summary;
}

void write_paired_csv(std::ostream& out, std::span<const PilotPair> pairs) {
    out << "case,seed,status,established";
    for (const auto& contrast : contrasts) {
        out << ',' << contrast.metric;
    }
    out << '\n' << std::setprecision(17);
    for (std::size_t i = 0; i < pairs.size(); ++i) {
        const auto& pair = pairs[i];
        out << i << ',' << pair.seed << ',' << pair.status << ',' << pair.established;
        for (std::size_t j = 0; j < contrasts.size(); ++j) {
            out << ',';
            if (pair.differences) {
                out << (*pair.differences)[j];
            }
        }
        out << '\n';
    }
}

void write_paired_report(std::ostream& out, std::span<const PilotPair> pairs) {
    const auto established = static_cast<std::size_t>(std::ranges::count_if(pairs, &PilotPair::established));
    const auto complete = static_cast<std::size_t>(std::ranges::count_if(pairs, [](const auto& pair) {
        return pair.differences.has_value();
    }));
    if (complete > established) {
        throw std::invalid_argument("complete E03 contrasts exceed established ancestors");
    }
    out << "# E03 paired development analysis\n\n"
        << "Planned ancestors " << pairs.size() << ", established " << established
        << ", complete four-arm pairs " << complete << ". See paired_effects.csv for every registered seed.\n\n"
        << "The primary contrast is reward minus sham. The first three contrasts use the fraction of choices "
           "of the better arm. The stability contrast uses expected reward on a fresh fixed-context panel. "
           "Intervals use 10,000 paired resamples of complete ancestors. Missing bounds assign each established "
           "ancestor with an incomplete case the full possible range of the contrast.\n\n"
        << "| Contrast | Mean | Median | 95% interval | Missing bounds | Development margin |\n"
           "|---|---:|---:|---:|---:|---:|\n" << std::fixed << std::setprecision(5);
    const auto number = [&](const std::optional<double>& value) {
        if (value) {
            out << *value;
        } else {
            out << "—";
        }
    };
    const auto range = [&](const std::optional<std::array<double, 2>>& value) {
        if (value) {
            out << '[' << (*value)[0] << ", " << (*value)[1] << ']';
        } else {
            out << "—";
        }
    };
    for (std::size_t j = 0; j < contrasts.size(); ++j) {
        const auto& contrast = contrasts[j];
        std::vector<double> differences;
        for (const auto& pair : pairs) {
            if (pair.differences) {
                differences.push_back((*pair.differences)[j]);
            }
        }
        const auto summary = summarize_pairs(differences, established - complete, contrast.limit);
        out << "| " << contrast.label << " | ";
        number(summary.mean);
        out << " | ";
        number(summary.median);
        out << " | ";
        range(summary.interval);
        out << " | ";
        range(summary.missing_bounds);
        out << " | " << contrast.margin << " |\n";
    }
}

} // namespace nbl::detail

#pragma once

#include "nbl/n02.hpp"

#include <cstdint>
#include <vector>

namespace nbl::detail {

struct SearchSpec {
    std::uint64_t seed;
    std::uint32_t hidden, population, generations, training_lifetimes, assessment_lifetimes;
    BanditShape bandit;
};

struct SearchWork {
    std::uint64_t env_steps{}, syn_ops{}, neuron_ops{};
    SearchWork& operator+=(const SearchWork& other);
    bool operator==(const SearchWork&) const = default;
};

struct Generation {
    std::uint32_t index, evaluated;
    std::uint64_t panel, winner, winner_parent, winner_rewards, total_rewards;
    std::uint32_t mutations, clipped, noops;
    std::uint64_t trajectory;
};

struct SearchTrace {
    std::vector<Generation> generations;
    Tally initial, final;
    std::uint64_t initial_trajectory{}, final_trajectory{};
    SearchWork training, assessment;
};

SearchWork planned_work(const SearchSpec& spec);
SearchTrace search(const SearchSpec& spec);

} // namespace nbl::detail

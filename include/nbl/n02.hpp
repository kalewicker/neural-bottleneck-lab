#pragma once

#include "nbl/bandit.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace nbl {

struct FixtureConfig {
    std::uint64_t seed{};
    std::uint32_t lifetimes{};
    BanditShape bandit;
    std::uint32_t donor_choices{};
    std::uint32_t batch_lifetimes{};
    std::uint64_t max_env_steps{};

    void validate() const;
    std::uint64_t env_steps_per_case() const;
    std::uint32_t affordable_lifetimes() const;
    bool operator==(const FixtureConfig&) const = default;
};

struct Work {
    std::uint64_t env_steps{};
    std::uint64_t syn_ops{};
    std::uint64_t neuron_ops{};
    std::uint64_t plastic_ops{};
    std::uint64_t tabular_updates{};
    std::uint64_t probe_steps{};
    bool operator==(const Work&) const = default;
};

inline constexpr std::array rollout_names{"constant", "tabular", "recurrent", "synaptic", "synaptic_frozen"};
inline constexpr std::array solver_names{"recurrent", "synaptic"};
enum class Probe : std::size_t { intact, reset, weights, activations, restored, count };
inline constexpr std::array probe_names{"intact", "reset", "weights", "activations", "restored"};
static_assert(probe_names.size() == static_cast<std::size_t>(Probe::count));

struct Tally {
    std::uint64_t choices{};
    std::uint64_t suboptimal{};
    std::uint64_t rewards{};
    bool operator==(const Tally&) const = default;
};

struct Rollout {
    Tally overall, first, early, late, switch_late;
    std::uint64_t trajectory{};
    bool operator==(const Rollout&) const = default;
};

struct Transplant {
    // One column per opposite-mapping donor. A bit is the first arm chosen before feedback.
    std::array<std::array<std::uint32_t, 2>, probe_names.size()> first_choice{};
    std::array<std::uint32_t, 2> restore_exact{};
    std::array<std::uint64_t, 2> donor_trajectory{};
    bool operator==(const Transplant&) const = default;
};

struct CaseResult {
    std::array<Rollout, rollout_names.size()> rollouts;
    std::array<Transplant, solver_names.size()> transplants;
    Work work;
    bool operator==(const CaseResult&) const = default;
};

CaseResult evaluate_lifetime(const FixtureConfig& config, std::uint32_t lifetime);

} // namespace nbl

#pragma once

#include "nbl/n02.hpp"
#include "nbl/rate.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace nbl::detail {

struct SearchSpec {
    std::uint64_t seed;
    std::uint32_t hidden, population, generations, training_lifetimes, assessment_lifetimes;
    BanditShape bandit;
    bool operator==(const SearchSpec&) const = default;
};

struct SearchWork {
    std::uint64_t env_steps{}, syn_ops{}, neuron_ops{}, plastic_ops{}, sham_draws{};
    SearchWork& operator+=(const SearchWork& other);
    bool operator==(const SearchWork&) const = default;
};

struct Generation {
    std::uint32_t index, evaluated;
    std::uint64_t panel, winner, winner_parent, winner_rewards, total_rewards;
    std::uint32_t mutations, clipped, noops;
    std::uint64_t trajectory;
};

enum class Treatment : std::uint32_t { static_policy, hebbian, reward_modulated, sham };

struct Evaluation {
    std::uint64_t panel;
    std::uint32_t lifetimes;
    std::optional<Arm> fixed_mapping{};
    Treatment treatment{Treatment::static_policy};
    bool learn{true};
    bool profile_blocks{};
};

struct Score {
    Tally tally{};
    std::uint64_t trajectory{}, changed_weights{}, sign_trajectory{};
    Tally early{}, late{};
};

inline constexpr std::array block_feedback{Treatment::static_policy, Treatment::reward_modulated, Treatment::sham};
inline constexpr std::array block_context_names{"initial", "repeat", "switch"};

struct BlockTotals {
    std::uint64_t blocks{}, first_suboptimal{}, reset_edges{}, trajectory{};
    Tally tally{}, early{}, late{};
    SearchWork work;
};

struct BlockAssessment {
    Score donor;
    // Order is retained or reset plastic state, feedback rule, then block context.
    std::array<std::array<std::array<BlockTotals, block_context_names.size()>, block_feedback.size()>, 2> probes;
};

enum class ResetPolicy : std::size_t { continuous, observable, yoked, oracle, frozen, early_plastic, early_recurrence };
inline constexpr std::array reset_policy_names{"continuous", "observable", "yoked", "oracle", "frozen"};
inline constexpr std::array recurrence_policy_names{
    "continuous", "observable", "yoked", "oracle", "frozen", "early_plastic", "early_recurrence"
};
inline constexpr std::array attenuation_policy_names{
    "continuous", "confirmed_joint", "yoked", "oracle", "frozen", "early_joint", "soft_confirmed", "soft_early"
};
inline constexpr BanditShape reset_shape{8, 24};
inline constexpr std::uint32_t reset_lifetimes = 64;

struct ResetTrial {
    Score score;
    SearchWork work;
    std::uint64_t reset_edges{}, activation_writes{}, attenuation_ops{};
    std::uint32_t detector_observations{}, schedule_draws{}, yoke_offset{};
    std::vector<std::uint32_t> reset_steps;
    std::string feedback_tape, attenuation_tape;
};

using ResetLifetime = std::array<ResetTrial, reset_policy_names.size()>;
using RecurrenceLifetime = std::array<ResetTrial, recurrence_policy_names.size()>;
using AttenuationLifetime = std::array<ResetTrial, attenuation_policy_names.size()>;
inline constexpr std::array timing_policy_names{
    "early_recurrence", "advanced", "matched", "matched_advanced", "oracle"
};
using ResetTimingLifetime = std::array<ResetTrial, timing_policy_names.size()>;

inline constexpr std::array readout_policy_names{"frozen", "reward", "sham", "fixed"};

struct ReadoutTrial {
    Score score;
    SearchWork work;
    std::uint64_t first_two{}, first_three{}, gate_trajectory{};
    std::uint32_t gate_bits{}, initial_gate_bits{};
    std::uint32_t muted_choices{}, conflict_checks{}, schedule_draws{}, mute_offset{};
    std::string feedback_tape, mute_tape;
};

using ReadoutLifetime = std::array<ReadoutTrial, readout_policy_names.size()>;

inline constexpr std::array gate_transfer_policy_names{
    "zero_frozen", "zero_learning", "reward_frozen", "reward_learning", "sham_frozen", "fixed", "continuous"
};

struct GateTransferLifetime {
    std::array<ReadoutTrial, 2> donors;
    std::array<std::array<ReadoutTrial, gate_transfer_policy_names.size()>, 2> targets;
};

inline constexpr std::array gate_routing_policy_names{
    "zero_frozen", "always", "conflict", "yoked", "oracle", "continuous"
};

struct GateRoutingLifetime {
    ReadoutTrial donor;
    std::array<std::array<ReadoutTrial, gate_routing_policy_names.size()>, 2> targets;
};

inline constexpr std::array gate_localization_policy_names{"always", "all", "first_six", "outside"};
using GateLocalizationLifetime = std::array<ReadoutTrial, gate_localization_policy_names.size()>;

inline constexpr std::uint32_t state_probe_choices = reset_shape.choices / 4;
inline constexpr std::size_t reset_plastic = 1, clear_recurrence = 2, clear_observation = 4;
inline constexpr std::array state_probe_names{
    "retained", "plastic", "recurrent", "plastic_recurrent", "observation", "plastic_observation",
    "recurrent_observation", "plastic_recurrent_observation"
};

struct StateProbe {
    Score score;
    SearchWork work;
    std::uint64_t reset_edges{}, activation_writes{};
    std::uint32_t detector_reset_mask{};
    std::array<char, state_probe_choices> feedback_tape{};
};

using StateProbes = std::array<StateProbe, state_probe_names.size()>;
using StateBlocks = std::array<StateProbes, reset_shape.blocks>;

struct StateLifetime {
    ResetTrial donor;
    StateBlocks blocks;
};

struct Candidate {
    std::uint64_t id, parent;
    Genome genome;
};

struct Mutations {
    std::uint32_t proposals{}, clipped{}, noops{};
};

struct Population {
    std::uint32_t generation{};
    std::uint64_t next_id{};
    Mutations incoming;
    std::vector<Candidate> candidates;
};

struct Ranked {
    std::size_t index;
    std::uint64_t id, reward, tie;
};

struct Selection {
    Generation summary;
    std::vector<Ranked> rank;
};

struct SearchTrace {
    std::vector<Generation> generations;
    Tally initial, final;
    std::uint64_t initial_trajectory{}, final_trajectory{};
    SearchWork training, assessment;
};

std::uint32_t fan_in(const SearchSpec& spec);
Population initialize_population(const SearchSpec& spec);
Score evaluate_genome(const Genome& genome, const SearchSpec& spec, Evaluation evaluation, SearchWork& work);
BlockAssessment assess_blocks(const Genome& genome, const SearchSpec& spec, Evaluation evaluation);
std::vector<ResetLifetime> assess_resets(const Genome& genome, std::uint64_t seed, std::uint64_t panel,
                                         std::optional<Arm> fixed_mapping);
std::vector<RecurrenceLifetime> assess_recurrence(const Genome& genome, std::uint64_t seed, std::uint64_t panel,
                                                  std::optional<Arm> fixed_mapping);
std::vector<AttenuationLifetime> assess_attenuation(const Genome& genome, std::uint64_t seed, std::uint64_t panel,
                                                    std::optional<Arm> fixed_mapping);
std::vector<ResetTimingLifetime> assess_reset_timing(const Genome& genome, std::uint64_t seed, std::uint64_t panel,
                                                     std::optional<Arm> fixed_mapping);
std::vector<ReadoutLifetime> assess_evidence_readout(const Genome& genome, std::uint64_t seed, std::uint64_t panel,
                                                     std::optional<Arm> fixed_mapping);
std::vector<GateTransferLifetime> assess_gate_transfer(const Genome& genome, std::uint64_t seed,
                                                      std::uint64_t donor_panel, Arm donor_arm,
                                                      const std::array<std::uint64_t, 2>& target_panels);
std::vector<GateRoutingLifetime> assess_gate_routing(const Genome& genome, std::uint64_t seed,
                                                    std::uint64_t donor_panel, Arm donor_arm,
                                                    const std::array<std::uint64_t, 2>& target_panels);
GateLocalizationLifetime assess_gate_localization(const Genome& genome, BanditKey key, float gain,
                                                 std::string_view conflict, std::string_view switch_window);
std::vector<StateLifetime> assess_switch_state(const Genome& genome, std::uint64_t seed, std::uint64_t panel,
                                              std::optional<Arm> fixed_mapping);
Selection evaluate_population(const Population& population, const SearchSpec& spec,
                              Evaluation evaluation, SearchWork& work);
void breed(Population& population, const SearchSpec& spec, const Selection& selection);
SearchWork planned_work(const SearchSpec& spec);
SearchTrace search(const SearchSpec& spec);

} // namespace nbl::detail

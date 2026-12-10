#include "nbl/n02.hpp"

#include "nbl/rate.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>

namespace nbl {
namespace {

enum class Policy : std::size_t { constant, tabular, recurrent, synaptic, synaptic_frozen };
constexpr Unit linear{0.0F, 1.0F, Activation::linear};
constexpr std::uint64_t changing_panel = 1;
constexpr std::uint64_t donor_panel = 2;
constexpr std::uint64_t trajectory_start = 14695981039346656037ULL;

Genome make_recurrent() {
    // Fixed recurrence accumulates past action/reward evidence in motor 0.
    const auto evidence = static_cast<float>(0.05F * std::tanh(0.5));
    return Genome{5, {linear, linear},
                  {{0, 1, 5, -evidence}, {1, 2, 5, evidence}, {2, 3, 5, evidence},
                   {3, 4, 5, -evidence}, {4, 5, 5, 0.9F}}, {5, 6}};
}

Genome make_synaptic() {
    // Directional action credit is an authored positive control. Its only learned information
    // affecting the next choice is the current weight on the constant input.
    const Rule rule{.eta = 0.05F, .weight_decay = 0.1F, .modulation = Modulation::signed_choice_reward};
    return Genome{5, {linear, linear}, {{0, 0, 5, 0.0F, rule}}, {5, 6}};
}

class WindowCounts {
public:
    Arm act() const { return evidence_ < 0 ? Arm::right : Arm::left; }
    void feedback(Arm arm, bool reward) {
        const int sign = (arm == Arm::left) == reward ? 1 : -1;
        evidence_ += sign - window_[cursor_];
        window_[cursor_] = sign;
        cursor_ = (cursor_ + 1) % window_.size();
    }

private:
    std::array<int, 8> window_{};
    std::size_t cursor_{};
    int evidence_{};
};

void hash_word(std::uint64_t& hash, std::uint64_t word) {
    hash = (hash ^ word) * 1099511628211ULL;
}

void record_step(std::uint64_t& hash, Arm arm, bool reward, Arm best) {
    hash_word(hash, static_cast<std::uint64_t>(arm));
    hash_word(hash, static_cast<std::uint64_t>(reward));
    hash_word(hash, static_cast<std::uint64_t>(best));
}

auto output_bits(const RateNetwork& net) {
    const auto output = net.output();
    return std::array{std::bit_cast<std::uint32_t>(output[0]), std::bit_cast<std::uint32_t>(output[1])};
}

void charge_forward(Work& work, const RateNetwork& net) {
    work.syn_ops += net.synapse_count();
    work.neuron_ops += net.unit_count();
}

void add_choice(Tally& tally, bool suboptimal, bool reward) {
    ++tally.choices;
    tally.suboptimal += static_cast<std::uint64_t>(suboptimal);
    tally.rewards += static_cast<std::uint64_t>(reward);
}

Rollout run_rollout(const FixtureConfig& config, std::uint32_t lifetime, Policy policy, Work& work) {
    Bandit env({config.seed, changing_panel, lifetime}, config.bandit);
    WindowCounts tabular;
    std::optional<RateNetwork> rate;
    if (policy == Policy::recurrent) {
        rate.emplace(make_recurrent());
    } else if (policy == Policy::synaptic || policy == Policy::synaptic_frozen) {
        rate.emplace(make_synaptic());
    }
    Rollout result{.overall = {}, .first = {}, .early = {}, .late = {}, .switch_late = {},
                   .trajectory = trajectory_start};
    auto previous_mapping = env.best_arm();
    const auto window = config.bandit.choices / 4;
    for (std::uint32_t block = 0; block < config.bandit.blocks; ++block) {
        const auto best = env.best_arm();
        const bool switched = best != previous_mapping;
        previous_mapping = best;
        for (std::uint32_t choice = 0; choice < config.bandit.choices; ++choice) {
            Arm arm = Arm::left;
            if (rate) {
                arm = rate->act(env.observation());
                charge_forward(work, *rate);
            } else if (policy == Policy::tabular) {
                arm = tabular.act();
            }
            const bool reward = env.step(arm);
            ++work.env_steps;
            if (rate) {
                const bool learn = policy != Policy::synaptic_frozen;
                rate->feedback(reward, learn);
                if (learn) {
                    work.plastic_ops += rate->plastic_count();
                }
                for (const auto bits : output_bits(*rate)) {
                    hash_word(result.trajectory, bits);
                }
            } else if (policy == Policy::tabular) {
                tabular.feedback(arm, reward);
                ++work.tabular_updates;
            }
            record_step(result.trajectory, arm, reward, best);
            add_choice(result.overall, arm != best, reward);
            if (choice == 0) {
                add_choice(result.first, arm != best, reward);
            }
            if (choice < window) {
                add_choice(result.early, arm != best, reward);
            }
            if (choice >= config.bandit.choices - window) {
                add_choice(result.late, arm != best, reward);
                if (switched) {
                    add_choice(result.switch_late, arm != best, reward);
                }
            }
        }
    }
    return result;
}

struct FirstChoice {
    std::uint32_t arm;
    std::array<std::uint32_t, 2> outputs;
    bool operator==(const FirstChoice&) const = default;
};

FirstChoice probe(RateNetwork net, Work& work) {
    const auto arm = net.act(neutral_observation);
    charge_forward(work, net);
    ++work.probe_steps;
    return {static_cast<std::uint32_t>(arm), output_bits(net)};
}

Transplant run_transplant(const FixtureConfig& config, std::uint32_t lifetime, const Genome& genome, Work& work) {
    Transplant result;
    for (const auto best : {Arm::left, Arm::right}) {
        Bandit env({config.seed, donor_panel, lifetime}, {1, config.donor_choices}, best);
        RateNetwork donor(genome);
        auto trajectory = trajectory_start;
        while (!env.done()) {
            const auto arm = donor.act(env.observation());
            charge_forward(work, donor);
            const bool reward = env.step(arm);
            donor.feedback(reward);
            ++work.env_steps;
            work.plastic_ops += donor.plastic_count();
            record_step(trajectory, arm, reward, best);
            for (const auto bits : output_bits(donor)) {
                hash_word(trajectory, bits);
            }
        }

        RateNetwork reset = donor;
        reset.reset_lifetime();
        RateNetwork weights = reset;
        weights.set_weights(donor.weights());
        RateNetwork activations = reset;
        activations.set_activations(donor.activations());
        RateNetwork restored = weights;
        restored.set_activations(donor.activations());

        // Each readout is one action on the same neutral input, with no feedback or update.
        const auto intact_choice = probe(donor, work);
        const auto restored_choice = probe(restored, work);
        const auto column = static_cast<std::size_t>(best);
        result.first_choice[static_cast<std::size_t>(Probe::intact)][column] = intact_choice.arm;
        result.first_choice[static_cast<std::size_t>(Probe::reset)][column] = probe(reset, work).arm;
        result.first_choice[static_cast<std::size_t>(Probe::weights)][column] = probe(weights, work).arm;
        result.first_choice[static_cast<std::size_t>(Probe::activations)][column] = probe(activations, work).arm;
        result.first_choice[static_cast<std::size_t>(Probe::restored)][column] = restored_choice.arm;
        result.restore_exact[column] = static_cast<std::uint32_t>(intact_choice == restored_choice);
        result.donor_trajectory[column] = trajectory;
    }
    return result;
}

} // namespace

void FixtureConfig::validate() const {
    if (lifetimes == 0 || lifetimes > 4096 || bandit.blocks == 0 || bandit.blocks > 64 ||
        bandit.choices < 4 || bandit.choices > 1024 || donor_choices == 0 || donor_choices > 16384 ||
        batch_lifetimes == 0 || batch_lifetimes > 64) {
        throw std::invalid_argument("fixture dimensions outside supported bounds");
    }
}

std::uint64_t FixtureConfig::env_steps_per_case() const {
    return rollout_names.size() * std::uint64_t{bandit.blocks} * bandit.choices +
           2 * solver_names.size() * std::uint64_t{donor_choices};
}

std::uint32_t FixtureConfig::affordable_lifetimes() const {
    return static_cast<std::uint32_t>(std::min<std::uint64_t>(lifetimes, max_env_steps / env_steps_per_case()));
}

CaseResult evaluate_lifetime(const FixtureConfig& config, std::uint32_t lifetime) {
    config.validate();
    if (lifetime >= config.lifetimes) {
        throw std::invalid_argument("lifetime outside the fixture panel");
    }
    CaseResult result{};
    for (std::size_t i = 0; i < result.rollouts.size(); ++i) {
        result.rollouts[i] = run_rollout(config, lifetime, static_cast<Policy>(i), result.work);
    }
    result.transplants[0] = run_transplant(config, lifetime, make_recurrent(), result.work);
    result.transplants[1] = run_transplant(config, lifetime, make_synaptic(), result.work);
    return result;
}

} // namespace nbl

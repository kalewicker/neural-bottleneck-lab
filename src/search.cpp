#include "search.hpp"

#include "nbl/rate.hpp"
#include "random.hpp"
#include "reset_detector.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <numbers>
#include <span>
#include <string_view>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace nbl::detail {
namespace {

// Keep environment panels separate from E00 and from one another.
constexpr std::uint64_t training_panel = 4096;
constexpr std::uint64_t assessment_panel = 8192;
constexpr auto inputs = static_cast<std::uint32_t>(Observation{}.size());
constexpr double mutation_sigma = 0.2;
enum class Stream : std::uint64_t { initialize = 1, tie, select, mutate };

void hash_word(std::uint64_t& hash, std::uint64_t value) {
    hash = mix(hash + value + seed_stride);
}

std::uint64_t key(const SearchSpec& spec, Stream stream, std::uint32_t generation, std::uint64_t id) {
    auto hash = mix(spec.seed ^ static_cast<std::uint64_t>(stream));
    hash_word(hash, spec.hidden);
    hash_word(hash, generation);
    hash_word(hash, id);
    return hash;
}

Genome initialize(const SearchSpec& spec, std::uint64_t id) {
    Random rng(key(spec, Stream::initialize, 0, id));
    const auto nodes = spec.hidden + 2;
    const auto connections = fan_in(spec);
    Genome genome{inputs, std::vector<Unit>(nodes), {}, {inputs + spec.hidden, inputs + spec.hidden + 1}};
    genome.synapses.reserve(nodes * connections);

    for (std::uint32_t i = 0; i < nodes; ++i) {
        const auto target = inputs + i;
        genome.units[i].bias = static_cast<float>(0.2 * rng.unit_open() - 0.1);
        // Require one observation edge and recurrence for every unit. Sample the remaining sources.
        std::vector sources{rng.bounded(inputs), target};
        while (sources.size() < connections) {
            const auto source = rng.bounded(inputs + nodes);
            if (std::ranges::find(sources, source) == sources.end()) {
                sources.push_back(source);
            }
        }
        std::ranges::sort(sources);
        for (const auto source : sources) {
            const auto weight = static_cast<float>(2.0 * rng.unit_open() - 1.0);
            genome.synapses.push_back({static_cast<std::uint32_t>(genome.synapses.size()), source, target, weight});
        }
    }
    return genome;
}

void mutate(Genome& genome, Random& rng, Mutations& counts) {
    const auto units = static_cast<std::uint32_t>(genome.units.size());
    const auto edges = static_cast<std::uint32_t>(genome.synapses.size());
    const auto index = rng.bounded(units + edges);
    auto& parameter = index < units ? genome.units[index].bias : genome.synapses[index - units].initial_weight;
    const double radius = std::sqrt(-2.0 * std::log(rng.unit_open()));
    const double angle = 2.0 * std::numbers::pi * rng.unit_open();
    const double proposal = parameter + mutation_sigma * radius * std::cos(angle);
    const auto updated = static_cast<float>(std::clamp(proposal, -4.0, 4.0));
    ++counts.proposals;
    counts.clipped += static_cast<std::uint32_t>(proposal < -4.0 || proposal > 4.0);
    counts.noops += static_cast<std::uint32_t>(updated == parameter);
    parameter = updated;
}

Genome with_treatment(Genome genome, Treatment treatment) {
    if (treatment != Treatment::static_policy) {
        const auto modulation = treatment == Treatment::hebbian ? Modulation::constant : Modulation::reward_baseline;
        const Rule rule{.eta = 0.02F, .trace_decay = 0.75F, .pre_post = 1.0F, .offset = 0.0F,
                        .modulation = modulation};
        for (auto& synapse : genome.synapses) {
            synapse.rule = rule;
        }
        genome.baseline_rate = 0.0F;
    }
    return genome;
}

bool uses_sign_draw(Treatment treatment, bool learn) {
    return learn && (treatment == Treatment::reward_modulated || treatment == Treatment::sham);
}

Random sign_stream(std::uint64_t seed, std::uint64_t panel, std::uint32_t lifetime) {
    auto key = mix(seed ^ 0xf6a7692eb81e4a13ULL);
    hash_word(key, panel);
    hash_word(key, lifetime);
    return Random(key);
}

struct Decision {
    Arm arm{};
    std::array<std::uint32_t, 2> motors{};
    bool operator==(const Decision&) const = default;
};

struct Choice {
    Decision decision;
    bool suboptimal, reward, sign_flip;
};

Choice take_choice(RateNetwork& net, Bandit& env, Random& signs, Treatment treatment, bool learn,
                   bool neutral_input = false, std::optional<std::size_t> omitted_synapse = {}) {
    const auto& input = neutral_input ? neutral_observation : env.observation();
    const auto arm = omitted_synapse ? net.act_without_synapse(input, *omitted_synapse) : net.act(input);
    const bool suboptimal = arm != env.best_arm();
    const bool reward = env.step(arm);
    // Both reward arms consume the same sign stream. Observations use the true reward.
    const bool flip = uses_sign_draw(treatment, learn) && (signs.next() & 1U) != 0;
    net.feedback(reward != (treatment == Treatment::sham && flip), learn);
    const auto output = net.output();
    return {{arm, {std::bit_cast<std::uint32_t>(output[0]), std::bit_cast<std::uint32_t>(output[1])}},
            suboptimal, reward, flip};
}

void record_choice(Score& score, const Choice& choice, std::uint32_t block_choices, bool profile, bool draw_sign) {
    const auto count = [&](Tally& tally) {
        ++tally.choices;
        tally.rewards += static_cast<std::uint64_t>(choice.reward);
        tally.suboptimal += static_cast<std::uint64_t>(choice.suboptimal);
    };
    if (profile) {
        const auto position = score.tally.choices % block_choices;
        const auto quarter = block_choices / 4;
        if (position < quarter) {
            count(score.early);
        } else if (position >= block_choices - quarter) {
            count(score.late);
        }
    }
    count(score.tally);
    if (draw_sign) {
        hash_word(score.sign_trajectory, static_cast<std::uint64_t>(choice.sign_flip));
    }
    hash_word(score.trajectory, (static_cast<std::uint64_t>(choice.decision.arm) << 1U) | choice.reward);
    for (const auto bits : choice.decision.motors) {
        hash_word(score.trajectory, bits);
    }
}

std::uint64_t changed_weights(const Genome& genome, const RateNetwork& net) {
    std::uint64_t count = 0;
    for (std::size_t i = 0; i < genome.synapses.size(); ++i) {
        count += net.weights()[i] != genome.synapses[i].initial_weight;
    }
    return count;
}

SearchWork assessment_work(const RateNetwork& net, std::uint64_t steps, Treatment treatment, bool learn) {
    return {steps, steps * net.synapse_count(), steps * net.unit_count(),
            learn ? steps * net.plastic_count() : 0, uses_sign_draw(treatment, learn) ? steps : 0};
}

constexpr auto reset_treatment = Treatment::reward_modulated;

struct ResetRule {
    ResetSignal trigger{ResetSignal::none};
    bool switch_boundary{}, clear_activations{}, learns{true}, attenuate{};
};

struct ResetSchedule {
    std::span<const std::uint32_t> resets{};
    std::string_view attenuation{};
};

constexpr ResetRule confirmed_reset{.trigger = ResetSignal::reversal};
constexpr ResetRule scheduled_joint{.clear_activations = true};
constexpr ResetRule oracle_joint{.switch_boundary = true, .clear_activations = true};
constexpr ResetRule early_joint{.trigger = ResetSignal::uncertainty, .clear_activations = true};
constexpr std::array reset_rules{
    ResetRule{}, confirmed_reset, ResetRule{}, ResetRule{.switch_boundary = true}, ResetRule{.learns = false}
};
constexpr std::array recurrence_rules{
    ResetRule{}, confirmed_reset, scheduled_joint, oracle_joint, ResetRule{.learns = false},
    ResetRule{.trigger = ResetSignal::uncertainty}, early_joint
};
constexpr std::size_t attenuation_candidate = 6;
constexpr std::array attenuation_rules{
    ResetRule{}, ResetRule{.trigger = ResetSignal::reversal, .clear_activations = true},
    scheduled_joint, oracle_joint, ResetRule{.learns = false}, early_joint,
    ResetRule{.trigger = ResetSignal::reversal, .clear_activations = true, .attenuate = true},
    ResetRule{.trigger = ResetSignal::uncertainty, .clear_activations = true, .attenuate = true}
};
static_assert(reset_rules.size() == reset_policy_names.size());
static_assert(recurrence_rules.size() == recurrence_policy_names.size());
static_assert(attenuation_rules.size() == attenuation_policy_names.size());
static_assert(std::string_view(attenuation_policy_names[attenuation_candidate]) == "soft_confirmed");

char feedback_symbol(const Choice& choice) {
    constexpr std::array symbols{'0', '1', '2', '3'};
    return symbols[2 * static_cast<std::size_t>(choice.decision.arm) + choice.reward];
}

Genome add_evidence_readout(Genome genome, float gain) {
    if (genome.inputs != inputs) {
        throw std::invalid_argument("E03 evidence readout requires the bandit observation channels");
    }
    std::ranges::sort(genome.synapses, {}, &Synapse::id);
    if (!genome.synapses.empty() && genome.synapses.back().id > std::numeric_limits<std::uint32_t>::max() - 6U) {
        throw std::invalid_argument("E03 evidence readout requires six available synapse IDs");
    }
    for (auto& synapse : genome.synapses) {
        synapse.rule = {};
    }
    genome.baseline_rate = 0.0F;
    const auto evidence = inputs + static_cast<std::uint32_t>(genome.units.size());
    auto id = genome.synapses.empty() ? 0U : genome.synapses.back().id + 1U;
    genome.units.push_back({.activation = Activation::linear});
    constexpr std::array votes{-0.1F, 0.1F, 0.1F, -0.1F};
    for (std::uint32_t channel = 0; channel < votes.size(); ++channel) {
        genome.synapses.push_back({id++, channel + 1, evidence, votes[channel]});
    }
    genome.synapses.push_back({id++, evidence, evidence, 0.9F});
    constexpr Rule gate{.eta = 0.05F, .pre = 1.0F, .offset = 0.0F,
                        .modulation = Modulation::signed_choice_reward};
    genome.synapses.push_back({id, evidence, genome.motors[0], gain, gate});
    return genome;
}

enum class GateMask { none, conflict, scheduled, oracle };

struct GateRouting {
    GateMask mask{GateMask::none};
    std::string_view tape{};
};

ReadoutTrial run_readout_lifetime(RateNetwork& net, const Genome& genome, BanditKey key,
                                 std::optional<Arm> fixed_mapping, Treatment treatment, bool has_gate = true,
                                 GateRouting routing = {}) {
    net.reset_lifetime();
    Bandit env(key, reset_shape, fixed_mapping);
    auto signs = sign_stream(key.seed, key.panel, key.lifetime);
    const bool learn = treatment != Treatment::static_policy;
    ReadoutTrial trial{};
    if (has_gate) {
        trial.initial_gate_bits = std::bit_cast<std::uint32_t>(genome.synapses.back().initial_weight);
    }
    trial.feedback_tape.reserve(reset_shape.blocks * reset_shape.choices);
    if (routing.mask != GateMask::none) {
        trial.mute_tape.reserve(reset_shape.blocks * reset_shape.choices);
    }
    std::optional<Arm> previous_mapping;
    bool switched = false;
    for (std::uint32_t step = 0; !env.done(); ++step) {
        bool muted = false;
        switch (routing.mask) {
        case GateMask::none:
            break;
        case GateMask::conflict: {
            const auto& observation = env.observation();
            const auto vote = observation[2] + observation[3] - observation[1] - observation[4];
            muted = vote * net.activations().back() < 0.0F;
            ++trial.conflict_checks;
            break;
        }
        case GateMask::scheduled:
            muted = routing.tape[step] == '1';
            break;
        case GateMask::oracle:
            if (step % reset_shape.choices == 0) {
                const auto mapping = env.best_arm();
                switched = previous_mapping && *previous_mapping != mapping;
                previous_mapping = mapping;
            }
            muted = switched && step % reset_shape.choices < state_probe_choices;
            break;
        }
        if (routing.mask != GateMask::none) {
            trial.mute_tape.push_back(muted ? '1' : '0');
            trial.muted_choices += muted;
        }
        const auto omission = muted ? std::optional{genome.synapses.size() - 1} : std::nullopt;
        const auto choice = take_choice(net, env, signs, treatment, learn, false, omission);
        record_choice(trial.score, choice, reset_shape.choices, true, learn);
        if (trial.score.tally.choices == 2) {
            trial.first_two = trial.score.trajectory;
        } else if (trial.score.tally.choices == 3) {
            trial.first_three = trial.score.trajectory;
        }
        trial.feedback_tape.push_back(feedback_symbol(choice));
        if (has_gate) {
            trial.gate_bits = std::bit_cast<std::uint32_t>(net.weights().back());
            hash_word(trial.gate_trajectory, trial.gate_bits);
        }
    }
    trial.score.changed_weights = changed_weights(genome, net);
    if (has_gate) {
        const auto expected_changes = static_cast<std::uint64_t>(net.weights().back() != genome.synapses.back().initial_weight);
        if (trial.score.changed_weights != expected_changes || (!learn && expected_changes != 0)) {
            throw std::logic_error("E03 evidence readout changed weights outside its active gate");
        }
    }
    trial.work = assessment_work(net, trial.score.tally.choices, treatment, learn);
    trial.work.syn_ops -= trial.muted_choices;
    return trial;
}

StateProbes probe_block_start(const RateNetwork& donor_net, const Bandit& donor_env, Random donor_signs,
                              const ResetDetector& donor_detector) {
    StateProbes probes{};
    const std::vector<float> zero_activations(donor_net.activations().size());
    for (std::size_t mode = 0; mode < probes.size(); ++mode) {
        auto net = donor_net;
        auto env = donor_env;
        auto signs = donor_signs;
        auto detector = donor_detector;
        auto& probe = probes[mode];
        if (mode & reset_plastic) {
            net.reset_plastic_state();
            probe.reset_edges += net.plastic_count();
        }
        if (mode & clear_recurrence) {
            net.set_activations(zero_activations);
            probe.activation_writes = zero_activations.size();
        }
        // The donor's scheduled reset at the boundary has already been applied.
        bool reset_next = false;
        for (std::uint32_t i = 0; i < state_probe_choices; ++i) {
            if (reset_next) {
                net.reset_plastic_state();
                probe.reset_edges += net.plastic_count();
                probe.detector_reset_mask |= 1U << i;
            }
            const auto choice = take_choice(net, env, signs, reset_treatment, true,
                                            i == 0 && (mode & clear_observation));
            record_choice(probe.score, choice, state_probe_choices, false, true);
            reset_next = detector.observe(choice.decision.arm, choice.reward) == ResetSignal::reversal;
            probe.feedback_tape[i] = feedback_symbol(choice);
        }
        probe.work = assessment_work(net, state_probe_choices, reset_treatment, true);
    }
    return probes;
}

ResetTrial run_reset_lifetime(RateNetwork& net, const Genome& genome, BanditKey key,
                             std::optional<Arm> fixed_mapping, ResetRule rule,
                             ResetSchedule schedule = {}, StateBlocks* probes = nullptr) {
    net.reset_lifetime();
    Bandit env(key, reset_shape, fixed_mapping);
    auto signs = sign_stream(key.seed, key.panel, key.lifetime);
    const bool observes = rule.trigger != ResetSignal::none;
    const bool records_attenuation = rule.attenuate || !schedule.attenuation.empty();
    const std::vector<float> zero_activations(rule.clear_activations ? net.activations().size() : 0);
    ResetDetector detector;
    ResetTrial trial{};
    trial.feedback_tape.reserve(reset_shape.blocks * reset_shape.choices);
    if (records_attenuation) {
        trial.attenuation_tape.reserve(reset_shape.blocks * reset_shape.choices);
    }
    bool reset_next = false;
    std::optional<Arm> previous_mapping;
    auto scheduled = schedule.resets.begin();
    for (std::uint32_t step = 0; !env.done(); ++step) {
        bool reset = reset_next;
        if (rule.switch_boundary && step % reset_shape.choices == 0) {
            const auto mapping = env.best_arm();
            reset = previous_mapping && *previous_mapping != mapping;
            previous_mapping = mapping;
        }
        if (scheduled != schedule.resets.end() && *scheduled == step) {
            reset = true;
            ++scheduled;
        }
        if (reset) {
            net.reset_plastic_state();
            trial.reset_steps.push_back(step);
            trial.reset_edges += net.plastic_count();
            if (rule.clear_activations) {
                net.set_activations(zero_activations);
                trial.activation_writes += zero_activations.size();
            }
        }
        if (records_attenuation) {
            constexpr auto full_gain = ResetDetector::threshold;
            int numerator = full_gain;
            if (!reset && rule.attenuate && detector.locked()) {
                numerator = std::abs(detector.evidence());
            } else if (!reset && !schedule.attenuation.empty()) {
                numerator = schedule.attenuation[step] - '0';
            }
            if (numerator != full_gain) {
                net.scale_recurrence(static_cast<float>(numerator) / full_gain);
                trial.attenuation_ops += net.unit_count();
            }
            trial.attenuation_tape.push_back(static_cast<char>('0' + numerator));
        }
        if (probes && step % reset_shape.choices == 0) {
            (*probes)[step / reset_shape.choices] = probe_block_start(net, env, signs, detector);
        }
        const auto choice = take_choice(net, env, signs, reset_treatment, rule.learns);
        record_choice(trial.score, choice, reset_shape.choices, true, rule.learns);
        if (observes) {
            ++trial.detector_observations;
            reset_next = detector.observe(choice.decision.arm, choice.reward) == rule.trigger;
        }
        trial.feedback_tape.push_back(feedback_symbol(choice));
    }
    if (rule.learns) {
        trial.score.changed_weights = changed_weights(genome, net);
    }
    trial.work = assessment_work(net, trial.score.tally.choices, reset_treatment, rule.learns);
    return trial;
}

std::uint32_t yoke_offset(std::uint64_t seed, std::uint64_t panel, std::uint32_t lifetime,
                         std::uint32_t eligible_choices) {
    auto word = mix(seed ^ 0x8f37a420d1cb695eULL);
    hash_word(word, panel);
    hash_word(word, lifetime);
    return 1 + Random(word).bounded(eligible_choices - 1);
}

struct BlockTrial {
    Score score;
    Decision first_decision;
    bool first_suboptimal{};
};

BlockTrial run_block(RateNetwork& net, Bandit& env, Random& signs, std::uint32_t choices, Treatment treatment,
                     Score* donor = nullptr) {
    BlockTrial block{};
    const bool learn = treatment != Treatment::static_policy;
    const bool draw_sign = uses_sign_draw(treatment, learn);
    for (std::uint32_t step = 0; step < choices; ++step) {
        const auto choice = take_choice(net, env, signs, treatment, learn);
        if (step == 0) {
            block.first_decision = choice.decision;
            block.first_suboptimal = choice.suboptimal;
        }
        record_choice(block.score, choice, choices, true, draw_sign);
        if (donor) {
            record_choice(*donor, choice, choices, true, draw_sign);
        }
    }
    return block;
}

void accumulate_block(BlockTotals& totals, const BlockTrial& trial, SearchWork work, std::uint64_t reset_edges) {
    const auto add = [](Tally& total, const Tally& part) {
        total.choices += part.choices;
        total.rewards += part.rewards;
        total.suboptimal += part.suboptimal;
    };
    ++totals.blocks;
    totals.first_suboptimal += trial.first_suboptimal;
    totals.reset_edges += reset_edges;
    totals.work += work;
    add(totals.tally, trial.score.tally);
    add(totals.early, trial.score.early);
    add(totals.late, trial.score.late);
    hash_word(totals.trajectory, trial.score.trajectory);
}

void record_candidate(std::uint64_t& hash, const Candidate& candidate, const Score& score) {
    hash_word(hash, candidate.id);
    hash_word(hash, candidate.parent);
    hash_word(hash, score.trajectory);
    if (score.sign_trajectory != 0) {
        hash_word(hash, score.sign_trajectory);
    }
    for (const auto& unit : candidate.genome.units) {
        hash_word(hash, std::bit_cast<std::uint32_t>(unit.bias));
    }
    for (const auto& edge : candidate.genome.synapses) {
        hash_word(hash, edge.source);
        hash_word(hash, edge.target);
        hash_word(hash, std::bit_cast<std::uint32_t>(edge.initial_weight));
    }
}

std::vector<Candidate> next_generation(const SearchSpec& spec, const std::vector<Candidate>& candidates,
                                       const std::vector<Ranked>& rank, std::uint32_t generation,
                                       std::uint64_t& next_id, Mutations& mutations) {
    std::vector<Candidate> next;
    next.reserve(spec.population);
    const auto elites = (spec.population + 19) / 20;
    for (std::uint32_t i = 0; i < elites; ++i) {
        next.push_back(candidates[rank[i].index]);
    }

    while (next.size() < spec.population) {
        const auto id = next_id++;
        Random selection(key(spec, Stream::select, generation, id));
        auto winner = selection.bounded(spec.population);
        for (int i = 1; i < 3; ++i) {
            winner = std::min(winner, selection.bounded(spec.population));
        }
        const auto& parent = candidates[rank[winner].index];
        Candidate child{id, parent.id, parent.genome};
        Random mutation(key(spec, Stream::mutate, generation, id));
        mutate(child.genome, mutation, mutations);
        next.push_back(std::move(child));
    }
    return next;
}

} // namespace

SearchWork& SearchWork::operator+=(const SearchWork& other) {
    env_steps += other.env_steps;
    syn_ops += other.syn_ops;
    neuron_ops += other.neuron_ops;
    plastic_ops += other.plastic_ops;
    sham_draws += other.sham_draws;
    return *this;
}

std::uint32_t fan_in(const SearchSpec& spec) { return 3 + spec.hidden / 8; }

SearchWork planned_work(const SearchSpec& spec) {
    if (spec.hidden == 0 || spec.hidden > 64 || spec.population < 4 || spec.population > 128 ||
        spec.generations == 0 || spec.generations > 500 ||
        spec.training_lifetimes == 0 || spec.training_lifetimes > 64 ||
        spec.assessment_lifetimes == 0 || spec.assessment_lifetimes > 256 ||
        spec.bandit.blocks == 0 || spec.bandit.blocks > 64 ||
        spec.bandit.choices < 4 || spec.bandit.choices > 1024) {
        throw std::invalid_argument("search dimensions outside supported bounds");
    }
    const auto training_lives = std::uint64_t{spec.population} * spec.generations * spec.training_lifetimes;
    const auto steps = (training_lives + 2 * spec.assessment_lifetimes) * spec.bandit.blocks * spec.bandit.choices;
    const auto units = steps * (spec.hidden + 2);
    return {steps, units * fan_in(spec), units};
}

Population initialize_population(const SearchSpec& spec) {
    Population population{};
    population.next_id = spec.population + 1;
    population.candidates.reserve(spec.population);
    for (std::uint64_t id = 1; id <= spec.population; ++id) {
        population.candidates.push_back({id, 0, initialize(spec, id)});
    }
    return population;
}

Score evaluate_genome(const Genome& genome, const SearchSpec& spec, Evaluation evaluation, SearchWork& work) {
    RateNetwork net(with_treatment(genome, evaluation.treatment));
    Score result{};
    const bool learn = evaluation.learn && net.plastic_count() != 0;
    const bool draw_sign = uses_sign_draw(evaluation.treatment, learn);
    for (std::uint32_t lifetime = 0; lifetime < evaluation.lifetimes; ++lifetime) {
        net.reset_lifetime();
        Bandit env({spec.seed, evaluation.panel, lifetime}, spec.bandit, evaluation.fixed_mapping);
        auto signs = sign_stream(spec.seed, evaluation.panel, lifetime);
        while (!env.done()) {
            const auto choice = take_choice(net, env, signs, evaluation.treatment, learn);
            record_choice(result, choice, spec.bandit.choices, evaluation.profile_blocks, draw_sign);
        }
        if (learn) {
            result.changed_weights += changed_weights(genome, net);
        }
    }
    work += assessment_work(net, result.tally.choices, evaluation.treatment, learn);
    return result;
}

BlockAssessment assess_blocks(const Genome& genome, const SearchSpec& spec, Evaluation evaluation) {
    if (!uses_sign_draw(evaluation.treatment, evaluation.learn)) {
        throw std::invalid_argument("block assessment requires a reward or sham donor");
    }
    const auto donor_slot = evaluation.treatment == Treatment::reward_modulated ? 1U : 2U;
    RateNetwork net(with_treatment(genome, evaluation.treatment));
    BlockAssessment result{};
    for (std::uint32_t lifetime = 0; lifetime < evaluation.lifetimes; ++lifetime) {
        net.reset_lifetime();
        Bandit env({spec.seed, evaluation.panel, lifetime}, spec.bandit, evaluation.fixed_mapping);
        auto signs = sign_stream(spec.seed, evaluation.panel, lifetime);
        auto previous = env.best_arm();
        for (std::uint32_t block = 0; block < spec.bandit.blocks; ++block) {
            const auto best = env.best_arm();
            const std::size_t context = block == 0 ? 0 : best == previous ? 1 : 2;
            previous = best;
            std::array<std::array<BlockTrial, block_feedback.size()>, 2> trials{};
            for (std::size_t reset = 0; reset < trials.size(); ++reset) {
                for (std::size_t mode = 0; mode < block_feedback.size(); ++mode) {
                    if (reset == 0 && mode == donor_slot) {
                        continue;
                    }
                    auto fork_net = net;
                    auto fork_env = env;
                    auto fork_signs = signs;
                    if (reset != 0) {
                        fork_net.reset_plastic_state();
                    }
                    trials[reset][mode] =
                        run_block(fork_net, fork_env, fork_signs, spec.bandit.choices, block_feedback[mode]);
                }
            }
            // Only the donor continuation advances the source lifetime.
            trials[0][donor_slot] =
                run_block(net, env, signs, spec.bandit.choices, evaluation.treatment, &result.donor);
            for (std::size_t reset = 0; reset < trials.size(); ++reset) {
                for (std::size_t mode = 0; mode < block_feedback.size(); ++mode) {
                    const auto& trial = trials[reset][mode];
                    if (trial.first_decision != trials[reset][0].first_decision) {
                        throw std::logic_error("block feedback affected the first decision before reward");
                    }
                    if (block == 0 && (trial.score.trajectory != trials[0][mode].score.trajectory ||
                                       trial.score.sign_trajectory != trials[0][mode].score.sign_trajectory)) {
                        throw std::logic_error("reset changed the first block of a fresh lifetime");
                    }
                    const auto work = assessment_work(net, spec.bandit.choices, block_feedback[mode], mode != 0);
                    accumulate_block(result.probes[reset][mode][context], trial, work,
                                     reset != 0 ? net.plastic_count() : 0);
                }
            }
        }
        result.donor.changed_weights += changed_weights(genome, net);
    }
    return result;
}

template<std::size_t N>
std::vector<std::array<ResetTrial, N>> assess_reset_rules(const Genome& genome, std::uint64_t seed,
                                                        std::uint64_t panel, std::optional<Arm> fixed_mapping,
                                                        const std::array<ResetRule, N>& rules, std::size_t source_slot) {
    constexpr auto eligible_choices = reset_shape.blocks * reset_shape.choices - 1;
    constexpr auto yoke_slot = static_cast<std::size_t>(ResetPolicy::yoked);
    RateNetwork net(with_treatment(genome, reset_treatment));
    std::vector<std::array<ResetTrial, N>> result(reset_lifetimes);
    for (std::uint32_t lifetime = 0; lifetime < reset_lifetimes; ++lifetime) {
        const BanditKey key{seed, panel, lifetime};
        auto& trials = result[lifetime];
        auto& candidate = trials[source_slot];
        candidate = run_reset_lifetime(net, genome, key, fixed_mapping, rules[source_slot]);
        const auto offset = yoke_offset(seed, panel, lifetime, eligible_choices);
        auto schedule = candidate.reset_steps;
        for (auto& step : schedule) {
            step = 1 + (step - 1 + offset) % eligible_choices;
        }
        std::ranges::sort(schedule);
        auto attenuation = candidate.attenuation_tape;
        if (!attenuation.empty()) {
            // Shift steps 1 through the last choice by the same offset as the hard resets.
            std::rotate(attenuation.begin() + 1, attenuation.end() - offset, attenuation.end());
        }
        for (std::size_t mode = 0; mode < rules.size(); ++mode) {
            if (mode != source_slot && mode != yoke_slot) {
                trials[mode] = run_reset_lifetime(net, genome, key, fixed_mapping, rules[mode]);
            }
        }
        auto& yoked = trials[yoke_slot];
        yoked = run_reset_lifetime(net, genome, key, fixed_mapping, rules[yoke_slot], {schedule, attenuation});
        yoked.yoke_offset = offset;
        yoked.schedule_draws = 1;
    }
    return result;
}

std::vector<ResetLifetime> assess_resets(const Genome& genome, std::uint64_t seed, std::uint64_t panel,
                                         std::optional<Arm> fixed_mapping) {
    return assess_reset_rules(genome, seed, panel, fixed_mapping, reset_rules,
                              static_cast<std::size_t>(ResetPolicy::observable));
}

std::vector<RecurrenceLifetime> assess_recurrence(const Genome& genome, std::uint64_t seed, std::uint64_t panel,
                                                  std::optional<Arm> fixed_mapping) {
    return assess_reset_rules(genome, seed, panel, fixed_mapping, recurrence_rules,
                              static_cast<std::size_t>(ResetPolicy::early_recurrence));
}

std::vector<AttenuationLifetime> assess_attenuation(const Genome& genome, std::uint64_t seed, std::uint64_t panel,
                                                    std::optional<Arm> fixed_mapping) {
    return assess_reset_rules(genome, seed, panel, fixed_mapping, attenuation_rules, attenuation_candidate);
}

std::vector<ReadoutLifetime> assess_evidence_readout(const Genome& genome, std::uint64_t seed, std::uint64_t panel,
                                                     std::optional<Arm> fixed_mapping) {
    const auto edited = add_evidence_readout(genome, 0.0F);
    const auto enabled = add_evidence_readout(genome, 2.0F);
    RateNetwork net(edited);
    RateNetwork fixed(enabled);
    std::vector<ReadoutLifetime> result(reset_lifetimes);
    for (std::uint32_t lifetime = 0; lifetime < reset_lifetimes; ++lifetime) {
        const BanditKey key{seed, panel, lifetime};
        auto& [frozen, reward, sham, authored] = result[lifetime];
        frozen = run_readout_lifetime(net, edited, key, fixed_mapping, Treatment::static_policy);
        reward = run_readout_lifetime(net, edited, key, fixed_mapping, Treatment::reward_modulated);
        sham = run_readout_lifetime(net, edited, key, fixed_mapping, Treatment::sham);
        authored = run_readout_lifetime(fixed, enabled, key, fixed_mapping, Treatment::static_policy);
        if (frozen.first_three != reward.first_three || frozen.first_three != sham.first_three ||
            frozen.first_two != authored.first_two) {
            throw std::logic_error("E03 evidence readout changed motor output before its first possible influence");
        }
    }
    return result;
}

std::vector<GateTransferLifetime> assess_gate_transfer(const Genome& genome, std::uint64_t seed,
                                                      std::uint64_t donor_panel, Arm donor_arm,
                                                      const std::array<std::uint64_t, 2>& target_panels) {
    const auto zero = add_evidence_readout(genome, 0.0F);
    const auto fixed = add_evidence_readout(genome, 2.0F);
    const auto continuous = with_treatment(genome, Treatment::reward_modulated);
    constexpr auto frozen = Treatment::static_policy;
    constexpr auto learning = Treatment::reward_modulated;
    RateNetwork zero_net(zero), fixed_net(fixed), continuous_net(continuous);
    const auto reversed_arm = donor_arm == Arm::left ? Arm::right : Arm::left;
    auto reward = zero;
    auto sham = zero;
    std::vector<GateTransferLifetime> result(reset_lifetimes);
    for (std::uint32_t life = 0; life < reset_lifetimes; ++life) {
        auto& [donors, targets] = result[life];
        const BanditKey source_key{seed, donor_panel, life};
        donors[0] = run_readout_lifetime(zero_net, zero, source_key, donor_arm, learning);
        donors[1] = run_readout_lifetime(zero_net, zero, source_key, donor_arm, Treatment::sham);
        reward.synapses.back().initial_weight = std::bit_cast<float>(donors[0].gate_bits);
        sham.synapses.back().initial_weight = std::bit_cast<float>(donors[1].gate_bits);
        RateNetwork reward_net(reward), sham_net(sham);
        for (std::size_t panel = 0; panel < target_panels.size(); ++panel) {
            const BanditKey key{seed, target_panels[panel], life};
            const auto mapping = panel == 0 ? std::optional<Arm>{} : reversed_arm;
            auto& [zero_frozen, zero_learning, reward_frozen, reward_learning, sham_frozen, fixed_gain, intact] =
                targets[panel];
            zero_frozen = run_readout_lifetime(zero_net, zero, key, mapping, frozen);
            zero_learning = run_readout_lifetime(zero_net, zero, key, mapping, learning);
            reward_frozen = run_readout_lifetime(reward_net, reward, key, mapping, frozen);
            reward_learning = run_readout_lifetime(reward_net, reward, key, mapping, learning);
            sham_frozen = run_readout_lifetime(sham_net, sham, key, mapping, frozen);
            fixed_gain = run_readout_lifetime(fixed_net, fixed, key, mapping, frozen);
            intact = run_readout_lifetime(continuous_net, continuous, key, mapping, learning, false);
            const auto edited = std::span(targets[panel]).first(targets[panel].size() - 1);
            if (!std::ranges::all_of(edited, [&](const auto& trial) { return trial.first_two == zero_frozen.first_two; }) ||
                zero_frozen.first_three != zero_learning.first_three ||
                reward_frozen.first_three != reward_learning.first_three) {
                throw std::logic_error("E03 gate transfer changed a protected motor prefix");
            }
        }
    }
    return result;
}

std::vector<GateRoutingLifetime> assess_gate_routing(const Genome& genome, std::uint64_t seed,
                                                    std::uint64_t donor_panel, Arm donor_arm,
                                                    const std::array<std::uint64_t, 2>& target_panels) {
    const auto zero = add_evidence_readout(genome, 0.0F);
    const auto continuous = with_treatment(genome, Treatment::reward_modulated);
    constexpr auto frozen = Treatment::static_policy;
    constexpr auto learning = Treatment::reward_modulated;
    constexpr auto eligible_choices = reset_shape.blocks * reset_shape.choices - 1;
    RateNetwork zero_net(zero), continuous_net(continuous);
    const auto reversed_arm = donor_arm == Arm::left ? Arm::right : Arm::left;
    auto transferred = zero;
    std::vector<GateRoutingLifetime> result(reset_lifetimes);
    for (std::uint32_t life = 0; life < reset_lifetimes; ++life) {
        auto& [donor, targets] = result[life];
        donor = run_readout_lifetime(zero_net, zero, {seed, donor_panel, life}, donor_arm, learning);
        transferred.synapses.back().initial_weight = std::bit_cast<float>(donor.gate_bits);
        RateNetwork net(transferred);
        for (std::size_t panel = 0; panel < target_panels.size(); ++panel) {
            const BanditKey key{seed, target_panels[panel], life};
            const auto mapping = panel == 0 ? std::optional<Arm>{} : reversed_arm;
            auto& [zero_frozen, always, conflict, yoked, oracle, intact] = targets[panel];
            zero_frozen = run_readout_lifetime(zero_net, zero, key, mapping, frozen);
            always = run_readout_lifetime(net, transferred, key, mapping, frozen);
            conflict = run_readout_lifetime(net, transferred, key, mapping, frozen, true, {GateMask::conflict});
            oracle = run_readout_lifetime(net, transferred, key, mapping, frozen, true, {GateMask::oracle});
            intact = run_readout_lifetime(continuous_net, continuous, key, mapping, learning, false);

            const auto offset = yoke_offset(seed, key.panel, life, eligible_choices);
            auto tape = conflict.mute_tape;
            std::rotate(tape.begin() + 1, tape.end() - offset, tape.end());
            yoked = run_readout_lifetime(net, transferred, key, mapping, frozen, true, {GateMask::scheduled, tape});
            yoked.schedule_draws = 1;
            yoked.mute_offset = offset;
            const auto edited = std::span(targets[panel]).first(targets[panel].size() - 1);
            if (!std::ranges::all_of(edited, [&](const auto& trial) { return trial.first_two == always.first_two; })) {
                throw std::logic_error("E03 gate routing changed a protected motor prefix");
            }
        }
    }
    return result;
}

GateLocalizationLifetime assess_gate_localization(const Genome& genome, BanditKey key, float gain,
                                                 std::string_view conflict, std::string_view switch_window) {
    constexpr auto frozen = Treatment::static_policy;
    constexpr auto choices = reset_shape.blocks * reset_shape.choices;
    if (conflict.size() != choices || switch_window.size() != choices ||
        conflict.find_first_not_of("01") != std::string_view::npos ||
        switch_window.find_first_not_of("01") != std::string_view::npos) {
        throw std::invalid_argument("invalid E03 archived gate mask");
    }
    std::string early(choices, '0'), outside(choices, '0');
    for (std::size_t step = 0; step < choices; ++step) {
        auto& tape = switch_window[step] == '1' ? early : outside;
        tape[step] = conflict[step];
    }
    const auto transferred = add_evidence_readout(genome, gain);
    RateNetwork net(transferred);
    return {
        run_readout_lifetime(net, transferred, key, {}, frozen),
        run_readout_lifetime(net, transferred, key, {}, frozen, true, {GateMask::scheduled, conflict}),
        run_readout_lifetime(net, transferred, key, {}, frozen, true, {GateMask::scheduled, early}),
        run_readout_lifetime(net, transferred, key, {}, frozen, true, {GateMask::scheduled, outside}),
    };
}

std::vector<ResetTimingLifetime> assess_reset_timing(const Genome& genome, std::uint64_t seed, std::uint64_t panel,
                                                     std::optional<Arm> fixed_mapping) {
    RateNetwork net(with_treatment(genome, reset_treatment));
    std::vector<ResetTimingLifetime> result(reset_lifetimes);
    for (std::uint32_t lifetime = 0; lifetime < reset_lifetimes; ++lifetime) {
        const BanditKey key{seed, panel, lifetime};
        auto& [observed, advanced, matched, matched_advanced, oracle] = result[lifetime];
        observed = run_reset_lifetime(net, genome, key, fixed_mapping, early_joint);
        oracle = run_reset_lifetime(net, genome, key, fixed_mapping, oracle_joint);

        auto advanced_steps = observed.reset_steps;
        std::vector<std::uint32_t> matched_steps, matched_switches;
        for (const auto start : oracle.reset_steps) {
            const auto first = std::ranges::lower_bound(advanced_steps, start);
            if (first != advanced_steps.end() && *first < start + reset_shape.choices / 2) {
                matched_steps.push_back(*first);
                matched_switches.push_back(start);
                // Moving the first reset in the window to its start preserves order and count.
                *first = start;
            }
        }

        advanced = run_reset_lifetime(net, genome, key, fixed_mapping, scheduled_joint, {advanced_steps});
        matched = run_reset_lifetime(net, genome, key, fixed_mapping, scheduled_joint, {matched_steps});
        matched_advanced = run_reset_lifetime(net, genome, key, fixed_mapping, scheduled_joint, {matched_switches});
    }
    return result;
}

std::vector<StateLifetime> assess_switch_state(const Genome& genome, std::uint64_t seed, std::uint64_t panel,
                                              std::optional<Arm> fixed_mapping) {
    RateNetwork net(with_treatment(genome, reset_treatment));
    std::vector<StateLifetime> result(reset_lifetimes);
    for (std::uint32_t life = 0; life < reset_lifetimes; ++life) {
        auto& trial = result[life];
        trial.donor = run_reset_lifetime(net, genome, {seed, panel, life}, fixed_mapping, confirmed_reset,
                                         {}, &trial.blocks);
    }
    return result;
}

Selection evaluate_population(const Population& population, const SearchSpec& spec,
                              Evaluation evaluation, SearchWork& work) {
    const auto g = population.generation;
    const auto& incoming = population.incoming;
    Selection selection{.summary = {g, spec.population, evaluation.panel, 0, 0, 0, 0,
                                    incoming.proposals, incoming.clipped, incoming.noops, 0}, .rank = {}};
    auto& [summary, rank] = selection;
    rank.reserve(population.candidates.size());
    for (std::size_t i = 0; i < population.candidates.size(); ++i) {
        const auto& candidate = population.candidates[i];
        const auto current = evaluate_genome(candidate.genome, spec, evaluation, work);
        rank.push_back({i, candidate.id, current.tally.rewards, key(spec, Stream::tie, g, candidate.id)});
        summary.total_rewards += current.tally.rewards;
        record_candidate(summary.trajectory, candidate, current);
    }
    std::ranges::sort(rank, [](const Ranked& a, const Ranked& b) {
        if (a.reward != b.reward) {
            return a.reward > b.reward;
        }
        return std::tie(a.tie, a.id) < std::tie(b.tie, b.id);
    });
    const auto& champion = population.candidates[rank.front().index];
    summary.winner = champion.id;
    summary.winner_parent = champion.parent;
    summary.winner_rewards = rank.front().reward;
    return selection;
}

void breed(Population& population, const SearchSpec& spec, const Selection& selection) {
    Mutations incoming{};
    auto next_id = population.next_id;
    auto next = next_generation(spec, population.candidates, selection.rank,
                                population.generation + 1, next_id, incoming);
    population = {population.generation + 1, next_id, incoming, std::move(next)};
}

SearchTrace search(const SearchSpec& spec) {
    const auto expected_work = planned_work(spec);
    SearchTrace trace{};
    auto population = initialize_population(spec);
    Genome initial{};
    Genome final{};

    for (std::uint32_t g = 0; g < spec.generations; ++g) {
        const auto selection =
            evaluate_population(population, spec, {training_panel + g, spec.training_lifetimes}, trace.training);
        const auto& winner = population.candidates[selection.rank.front().index];
        trace.generations.push_back(selection.summary);
        if (g == 0) {
            initial = winner.genome;
        }
        if (g + 1 < spec.generations) {
            breed(population, spec, selection);
        } else {
            final = winner.genome;
        }
    }

    const Evaluation assessment{assessment_panel, spec.assessment_lifetimes};
    const auto first = evaluate_genome(initial, spec, assessment, trace.assessment);
    const auto last = evaluate_genome(final, spec, assessment, trace.assessment);
    trace.initial = first.tally;
    trace.final = last.tally;
    trace.initial_trajectory = first.trajectory;
    trace.final_trajectory = last.trajectory;
    auto observed_work = trace.training;
    observed_work += trace.assessment;
    if (observed_work != expected_work) {
        throw std::logic_error("search work differs from its reservation");
    }
    return trace;
}

} // namespace nbl::detail

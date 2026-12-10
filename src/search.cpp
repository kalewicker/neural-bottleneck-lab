#include "search.hpp"

#include "nbl/rate.hpp"
#include "random.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>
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
    const bool draw_sham = learn && (evaluation.treatment == Treatment::reward_modulated ||
                                    evaluation.treatment == Treatment::sham);
    for (std::uint32_t lifetime = 0; lifetime < evaluation.lifetimes; ++lifetime) {
        net.reset_lifetime();
        Bandit env({spec.seed, evaluation.panel, lifetime}, spec.bandit, evaluation.fixed_mapping);
        auto sham_key = mix(spec.seed ^ 0xf6a7692eb81e4a13ULL);
        hash_word(sham_key, evaluation.panel);
        hash_word(sham_key, lifetime);
        Random sham(sham_key);
        while (!env.done()) {
            const auto arm = net.act(env.observation());
            const bool suboptimal = arm != env.best_arm();
            const bool reward = env.step(arm);
            // Both reward arms pay for the independent sign draw. The observation always uses the true reward.
            const bool flip = draw_sham && (sham.next() & 1U) != 0;
            if (draw_sham) {
                hash_word(result.sign_trajectory, static_cast<std::uint64_t>(flip));
            }
            const bool signal = reward != (evaluation.treatment == Treatment::sham && flip);
            net.feedback(signal, learn);
            if (evaluation.profile_blocks) {
                const auto choice = result.tally.choices % spec.bandit.choices;
                const auto quarter = spec.bandit.choices / 4;
                auto* window = choice < quarter ? &result.early :
                               choice >= spec.bandit.choices - quarter ? &result.late : nullptr;
                if (window) {
                    ++window->choices;
                    window->rewards += static_cast<std::uint64_t>(reward);
                    window->suboptimal += static_cast<std::uint64_t>(suboptimal);
                }
            }
            ++result.tally.choices;
            result.tally.rewards += static_cast<std::uint64_t>(reward);
            result.tally.suboptimal += static_cast<std::uint64_t>(suboptimal);
            hash_word(result.trajectory, (static_cast<std::uint64_t>(arm) << 1U) | reward);
            for (const auto value : net.output()) {
                hash_word(result.trajectory, std::bit_cast<std::uint32_t>(value));
            }
        }
        if (learn) {
            for (std::size_t i = 0; i < genome.synapses.size(); ++i) {
                result.changed_weights += net.weights()[i] != genome.synapses[i].initial_weight;
            }
        }
    }
    const auto choices = result.tally.choices;
    work += {choices, choices * net.synapse_count(), choices * net.unit_count(),
             learn ? choices * net.plastic_count() : 0, draw_sham ? choices : 0};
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

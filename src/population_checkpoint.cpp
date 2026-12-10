#include "population_checkpoint.hpp"

#include "manifest.hpp"
#include "run_files.hpp"
#include "state_file.hpp"

#include <bit>
#include <locale>
#include <set>
#include <sstream>
#include <stdexcept>

namespace nbl::detail {
namespace {

constexpr auto format = "NBL-POP-v1";
constexpr auto inputs = static_cast<std::uint32_t>(Observation{}.size());
constexpr std::size_t file_limit = 8 * 1024 * 1024;

template<class Spec, class Visit>
void spec_fields(Spec& spec, Visit visit) {
    visit(spec.seed, spec.hidden, spec.population, spec.generations, spec.training_lifetimes,
          spec.assessment_lifetimes, spec.bandit.blocks, spec.bandit.choices);
}

template<class Checkpoint, class Visit>
void cursor_fields(Checkpoint& checkpoint, Visit visit) {
    auto& p = checkpoint.population;
    auto& w = checkpoint.training;
    visit(p.generation, p.next_id, p.incoming.proposals, p.incoming.clipped, p.incoming.noops,
          w.env_steps, w.syn_ops, w.neuron_ops, w.plastic_ops, w.sham_draws);
}

bool bounded_parameter(float value) { return value >= -4.0F && value <= 4.0F; }

void validate_genome(const Genome& genome, const SearchSpec& spec) {
    const auto units = spec.hidden + 2;
    const auto fan = fan_in(spec);
    if (genome.inputs != inputs || genome.units.size() != units || genome.synapses.size() != units * fan ||
        genome.motors != std::array{inputs + spec.hidden, inputs + spec.hidden + 1} || genome.baseline_rate != 0.0F) {
        throw std::invalid_argument("population checkpoint genome schema mismatch");
    }
    for (std::uint32_t unit = 0; unit < units; ++unit) {
        const auto& gene = genome.units[unit];
        if (gene.leak != 1.0F || gene.activation != Activation::tanh || !bounded_parameter(gene.bias)) {
            throw std::invalid_argument("invalid checkpoint unit");
        }
        bool sensor = false, recurrent = false;
        for (std::uint32_t i = 0; i < fan; ++i) {
            const auto index = unit * fan + i;
            const auto& edge = genome.synapses[index];
            if (edge.id != index || edge.target != inputs + unit || edge.source >= inputs + units ||
                (i > 0 && edge.source <= genome.synapses[index - 1].source) ||
                !bounded_parameter(edge.initial_weight) || edge.rule != Rule{}) {
                throw std::invalid_argument("invalid checkpoint edge");
            }
            sensor |= edge.source < inputs;
            recurrent |= edge.source == edge.target;
        }
        if (!sensor || !recurrent) {
            throw std::invalid_argument("checkpoint topology lost a required input or recurrent edge");
        }
    }
}

void validate_checkpoint(const PopulationCheckpoint& c) {
    const auto& s = c.spec;
    const auto& p = c.population;
    static_cast<void>(planned_work(s));
    const auto offspring = s.population - (s.population + 19) / 20;
    const auto mutations = p.generation == 0 ? 0U : offspring;
    if (p.generation > s.generations || p.candidates.size() != s.population ||
        p.next_id != 1 + s.population + std::uint64_t{offspring} * p.generation ||
        p.incoming.proposals != mutations || p.incoming.clipped > mutations || p.incoming.noops > mutations ||
        c.treatment > Treatment::sham ||
        (!c.origin && c.treatment != Treatment::static_policy) ||
        (c.origin && c.origin->generation > p.generation)) {
        throw std::invalid_argument("invalid population checkpoint cursor");
    }

    const auto steps_per_gen =
        std::uint64_t{s.population} * s.training_lifetimes * s.bandit.blocks * s.bandit.choices;
    const auto steps = p.generation * steps_per_gen;
    const auto units = s.hidden + 2;
    const auto edges = units * fan_in(s);
    const auto steps_after_fork = c.origin ? (p.generation - c.origin->generation) * steps_per_gen : 0;
    const auto plastic = c.treatment == Treatment::static_policy ? 0 : steps_after_fork * edges;
    const bool draws = c.treatment == Treatment::reward_modulated || c.treatment == Treatment::sham;
    if (c.training != SearchWork{steps, steps * edges, steps * units, plastic, draws ? steps_after_fork : 0}) {
        throw std::invalid_argument("invalid population checkpoint work");
    }
    std::set<std::uint64_t> ids;
    for (const auto& candidate : p.candidates) {
        if (candidate.id == 0 || candidate.id >= p.next_id || candidate.parent >= candidate.id ||
            (candidate.id <= s.population) != (candidate.parent == 0) || !ids.insert(candidate.id).second) {
            throw std::invalid_argument("invalid checkpoint lineage");
        }
        validate_genome(candidate.genome, s);
    }
}

std::string encode_for_build(const PopulationCheckpoint& checkpoint, std::string_view reference_build) {
    validate_checkpoint(checkpoint);
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << format << '\n' << reference_build << '\n';
    const auto write = [&](const auto&... values) { ((out << values << ' '), ...); };
    spec_fields(checkpoint.spec, write);
    out << '\n';
    cursor_fields(checkpoint, write);
    out << '\n' << static_cast<std::uint32_t>(checkpoint.treatment);
    if (checkpoint.origin) {
        out << ' ' << checkpoint.origin->crc << ' ' << checkpoint.origin->generation << '\n';
    } else {
        out << " - 0\n";
    }
    for (const auto& candidate : checkpoint.population.candidates) {
        write(candidate.id, candidate.parent);
        for (const auto& unit : candidate.genome.units) {
            write(std::bit_cast<std::uint32_t>(unit.bias));
        }
        for (const auto& edge : candidate.genome.synapses) {
            write(edge.source, std::bit_cast<std::uint32_t>(edge.initial_weight));
        }
        out << '\n';
    }
    return out.str();
}

} // namespace

std::string encode_population(const PopulationCheckpoint& checkpoint) {
    return encode_for_build(checkpoint, NBL_BUILD_ID);
}

PopulationCheckpoint read_population(const std::filesystem::path& file) {
    return read_population(file, NBL_BUILD_ID);
}

PopulationCheckpoint read_population(const std::filesystem::path& file, std::string_view reference_build) {
    const auto bytes = read_file(file, file_limit);
    const auto payload = checked_payload(bytes);
    std::istringstream in{std::string(payload)};
    in.imbue(std::locale::classic());
    std::string magic, build;
    if (!(in >> magic >> build) || magic != format || build != reference_build) {
        throw std::invalid_argument("population checkpoint version or reference build mismatch");
    }
    const auto read = [&](auto&... values) {
        if (!(in >> ... >> values)) {
            throw std::invalid_argument("invalid population checkpoint payload");
        }
    };
    PopulationCheckpoint checkpoint{};
    auto& spec = checkpoint.spec;
    spec_fields(spec, read);
    static_cast<void>(planned_work(spec));
    cursor_fields(checkpoint, read);
    std::uint32_t treatment{}, cut{};
    std::string parent;
    read(treatment, parent, cut);
    checkpoint.treatment = static_cast<Treatment>(treatment);
    if (parent != "-") {
        checkpoint.origin = ForkOrigin{integer<std::uint32_t>(parent), cut};
    }
    auto& candidates = checkpoint.population.candidates;
    candidates.resize(spec.population);
    const auto units = spec.hidden + 2;
    const auto fan = fan_in(spec);
    for (auto& candidate : candidates) {
        read(candidate.id, candidate.parent);
        auto& genome = candidate.genome;
        genome.inputs = inputs;
        genome.motors = {inputs + spec.hidden, inputs + spec.hidden + 1};
        genome.units.resize(units);
        genome.synapses.reserve(units * fan);
        for (auto& unit : genome.units) {
            std::uint32_t bias{};
            read(bias);
            unit.bias = std::bit_cast<float>(bias);
        }
        for (std::uint32_t i = 0; i < units * fan; ++i) {
            std::uint32_t source{}, weight{};
            read(source, weight);
            genome.synapses.push_back({i, source, inputs + i / fan, std::bit_cast<float>(weight), {}});
        }
    }
    if (encode_for_build(checkpoint, reference_build) != payload) {
        throw std::invalid_argument("noncanonical population checkpoint");
    }
    return checkpoint;
}

void write_population(const std::filesystem::path& file, const PopulationCheckpoint& checkpoint) {
    publish_state(file, encode_population(checkpoint));
}

PopulationCheckpoint fork_population(const PopulationCheckpoint& ancestor, Treatment treatment) {
    if (ancestor.origin) {
        throw std::invalid_argument("expected an ancestral population");
    }
    auto forked = ancestor;
    forked.origin = ForkOrigin{crc32(encode_population(ancestor)), ancestor.population.generation};
    forked.treatment = treatment;
    return forked;
}

} // namespace nbl::detail

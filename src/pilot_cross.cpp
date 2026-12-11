#include "nbl/pilot.hpp"

#include "manifest.hpp"
#include "ordered_jobs.hpp"
#include "pilot_protocol.hpp"
#include "population_checkpoint.hpp"
#include "run_files.hpp"
#include "state_file.hpp"

#include <bit>
#include <limits>
#include <map>
#include <sstream>
#include <utility>

namespace nbl {
namespace {

namespace fs = std::filesystem;
using detail::Candidate;
using detail::PilotSettings;
using detail::Score;
using detail::SearchSpec;
using detail::SearchWork;
using detail::pilot_treatment_names;
using detail::pilot_treatments;

constexpr std::array panel_names{"changing", "stable"};
constexpr std::size_t changing = 0;
constexpr std::size_t stable = 1;
constexpr std::size_t frozen = 0;
using Row = std::map<std::string, std::string>;

struct ArchivedWinner {
    Candidate candidate;
    Row branch, windows;
};

struct ArchiveCase {
    SearchSpec spec;
    std::array<ArchivedWinner, pilot_treatments.size()> winners;
};

struct Cell {
    Score score;
    SearchWork work;
};

using ByPanel = std::array<Cell, panel_names.size()>;
using ByRule = std::array<ByPanel, pilot_treatments.size()>;
using Matrix = std::array<ByRule, pilot_treatments.size()>;

constexpr std::array<std::size_t, 2> reward_arms{2, 3};
constexpr std::array feedback_names{"frozen", "reward_modulated", "sham"};
constexpr std::array<std::uint64_t, 2> reset_panels{20480, 20481};
constexpr std::array<std::uint64_t, 2> recurrence_panels{21504, 21505};
constexpr std::array<std::uint64_t, 2> attenuation_panels{22528, 22529};
constexpr std::array<std::uint64_t, 2> gate_transfer_panels{23552, 23553};
constexpr std::array<std::uint64_t, 2> gate_routing_panels{24576, 24577};
constexpr std::array gate_donors{"reward", "sham"};
using BlockPanels = std::array<detail::BlockAssessment, panel_names.size()>;
using BlockDonors = std::array<BlockPanels, reward_arms.size()>;
using BlockMatrix = std::array<BlockDonors, reward_arms.size()>;
using ResetControls = std::array<std::array<detail::ResetTrial, panel_names.size()>, reward_arms.size()>;
using StateMatrix = std::array<std::array<std::vector<detail::StateLifetime>, panel_names.size()>, reward_arms.size()>;
using TimingMatrix = std::array<std::array<std::vector<detail::ResetTimingLifetime>, panel_names.size()>, reward_arms.size()>;
using ReadoutMatrix = std::array<std::array<std::vector<detail::ReadoutLifetime>, panel_names.size()>, reward_arms.size()>;
using GateTransferMatrix = std::array<std::vector<detail::GateTransferLifetime>, reward_arms.size()>;
using GateRoutingMatrix = std::array<std::vector<detail::GateRoutingLifetime>, reward_arms.size()>;
using GateLocalizationMatrix = std::array<std::vector<detail::GateLocalizationLifetime>, reward_arms.size()>;
constexpr auto gate_routing_rows_per_lifetime = 1 + panel_names.size() * detail::gate_routing_policy_names.size();

std::vector<std::string> csv_fields(const std::string& line) {
    std::vector<std::string> fields;
    std::size_t start = 0;
    for (;;) {
        const auto comma = line.find(',', start);
        fields.push_back(line.substr(start, comma == std::string::npos ? comma : comma - start));
        if (comma == std::string::npos) {
            return fields;
        }
        start = comma + 1;
    }
}

std::vector<Row> read_table(const fs::path& file, std::size_t count, std::size_t limit = 1024 * 1024) {
    std::istringstream in(detail::read_file(file, limit));
    std::string line;
    if (!std::getline(in, line)) {
        throw std::invalid_argument("empty E03 archive table: " + file.string());
    }
    const auto header = csv_fields(line);
    std::vector<Row> rows;
    while (std::getline(in, line)) {
        const auto values = csv_fields(line);
        if (values.size() != header.size() || rows.size() == count) {
            throw std::invalid_argument("invalid E03 archive row: " + file.string());
        }
        Row row;
        for (std::size_t i = 0; i < header.size(); ++i) {
            if (!row.emplace(header[i], values[i]).second) {
                throw std::invalid_argument("duplicate E03 archive field: " + header[i]);
            }
        }
        rows.push_back(std::move(row));
    }
    if (rows.size() != count) {
        throw std::invalid_argument("incomplete E03 archive table: " + file.string());
    }
    return rows;
}

std::uint64_t number(const Row& row, const char* field) {
    return detail::integer<std::uint64_t>(row.at(field));
}

std::vector<ArchiveCase> load_cases(const fs::path& results, const PilotSettings& settings, std::string_view build) {
    const auto cases = read_table(results / "cases.csv", settings.seeds.size());
    auto branches = read_table(results / "branches.csv", cases.size() * pilot_treatments.size());
    auto windows = read_table(results / "assessment_windows.csv", branches.size());
    std::vector<ArchiveCase> sources;
    for (std::size_t i = 0; i < cases.size(); ++i) {
        const auto& row = cases[i];
        auto spec = settings.spec;
        spec.seed = settings.seeds[i];
        if (number(row, "case") != i || number(row, "seed") != spec.seed || row.at("status") != "complete") {
            throw std::invalid_argument("E03 cross requires a complete case in registered seed order");
        }
        const auto folder = results / ("case-" + std::to_string(i));
        const auto ancestor_path = folder / "ancestor.state";
        const auto ancestor = detail::read_population(ancestor_path, build);
        const auto ancestor_bytes = detail::read_file(ancestor_path, 8 * 1024 * 1024);
        const auto crc = detail::crc32(detail::checked_payload(ancestor_bytes));
        if (crc != number(row, "ancestor_crc") || ancestor.spec != spec || ancestor.origin ||
            ancestor.population.generation != settings.baseline_generations) {
            throw std::invalid_argument("E03 cross ancestor does not match the archived case");
        }
        ArchiveCase source{spec, {}};
        for (std::size_t j = 0; j < pilot_treatments.size(); ++j) {
            const auto index = i * pilot_treatments.size() + j;
            for (const auto* record : {&branches[index], &windows[index]}) {
                if (number(*record, "case") != i || record->at("treatment") != pilot_treatment_names[j] ||
                    record->at("status") != "complete") {
                    throw std::invalid_argument("E03 cross branch order or status differs from registration");
                }
            }
            auto final = detail::read_population(folder / pilot_treatment_names[j] / "final.state", build);
            auto& winner = final.population.candidates.front();
            if (!final.origin || final.origin->crc != crc || final.origin->generation != settings.baseline_generations ||
                final.spec != spec || final.treatment != pilot_treatments[j] ||
                final.population.generation != spec.generations || winner.id != number(branches[index], "winner")) {
                throw std::invalid_argument("E03 cross winner does not match the archived branch");
            }
            source.winners[j] = {std::move(winner), std::move(branches[index]), std::move(windows[index])};
        }
        sources.push_back(std::move(source));
    }
    return sources;
}

bool archive_control(std::size_t origin, std::size_t rule, std::size_t panel) {
    return origin == rule || (panel == changing && rule == frozen);
}

void match(std::uint64_t value, const Row& row, const char* field) {
    if (value != number(row, field)) {
        throw std::runtime_error("E03 cross archive control mismatch for " + row.at("case") + "/" +
                                 row.at("treatment") + "/" + field);
    }
}

void check_control(const Score& score, const ArchivedWinner& winner, std::size_t origin, std::size_t rule,
                   std::size_t panel) {
    if (panel == stable) {
        match(score.tally.choices, winner.windows, "stable_choices");
        match(score.tally.suboptimal, winner.windows, "stable_suboptimal");
        return;
    }
    match(score.tally.choices, winner.branch, "choices");
    match(score.early.choices, winner.windows, "early_choices");
    match(score.late.choices, winner.windows, "late_choices");
    if (origin == rule) {
        match(score.tally.suboptimal, winner.branch, "intact_suboptimal");
        match(score.trajectory, winner.branch, "intact_trajectory");
        match(score.changed_weights, winner.branch, "changed_weights");
        match(score.sign_trajectory, winner.branch, "assessment_sign_trajectory");
        match(score.early.suboptimal, winner.windows, "intact_early_suboptimal");
        match(score.late.suboptimal, winner.windows, "intact_late_suboptimal");
    }
    if (rule == frozen) {
        match(score.tally.suboptimal, winner.branch, "frozen_suboptimal");
        match(score.trajectory, winner.branch, "frozen_trajectory");
        match(score.early.suboptimal, winner.windows, "frozen_early_suboptimal");
        match(score.late.suboptimal, winner.windows, "frozen_late_suboptimal");
    }
}

std::optional<Arm> fixed_mapping(std::uint64_t seed, std::size_t panel) {
    if (panel == changing) {
        return {};
    }
    return (seed & 1U) == 0 ? Arm::left : Arm::right;
}

detail::Evaluation archived_panel(const SearchSpec& spec, std::uint32_t stable_lifetimes,
                                  std::size_t rule, std::size_t panel) {
    return {
        .panel = panel == changing ? detail::assessment_panel : detail::stable_panel,
        .lifetimes = panel == changing ? spec.assessment_lifetimes : stable_lifetimes,
        .fixed_mapping = fixed_mapping(spec.seed, panel),
        .treatment = pilot_treatments[rule], .profile_blocks = true
    };
}

void evaluate_matrix(const ArchiveCase& source, std::uint32_t stable_lifetimes, bool controls, Matrix& matrix) {
    for (std::size_t i = 0; i < pilot_treatments.size(); ++i) {
        const auto& winner = source.winners[i];
        const auto& genome = winner.candidate.genome;
        for (std::size_t j = 0; j < pilot_treatments.size(); ++j) {
            for (std::size_t panel = 0; panel < panel_names.size(); ++panel) {
                if (archive_control(i, j, panel) != controls) {
                    continue;
                }
                const auto evaluation = archived_panel(source.spec, stable_lifetimes, j, panel);
                auto& cell = matrix[i][j][panel];
                cell.score = detail::evaluate_genome(genome, source.spec, evaluation, cell.work);
                const auto steps = std::uint64_t{evaluation.lifetimes} * source.spec.bandit.blocks *
                                   source.spec.bandit.choices;
                const auto synapses = steps * genome.synapses.size();
                const auto draws = evaluation.treatment == detail::Treatment::reward_modulated ||
                                   evaluation.treatment == detail::Treatment::sham;
                const SearchWork expected{steps, synapses, steps * genome.units.size(), j == frozen ? 0 : synapses,
                                          draws ? steps : 0};
                if (cell.work != expected || cell.score.tally.choices != steps) {
                    throw std::runtime_error("E03 cross assessment work differs from plan");
                }
                if (controls) {
                    check_control(cell.score, winner, i, j, panel);
                }
            }
        }
    }
}

struct CompleteArchive {
    std::uint32_t stable_lifetimes;
    std::vector<ArchiveCase> sources;
};

CompleteArchive load_complete_archive(const fs::path& directory) {
    const auto registration = directory / "registration";
    const auto settings = detail::parse_pilot_settings(detail::read_file(registration / "manifest.toml", 16384));
    const auto build_line = detail::read_file(registration / "build-id.txt", 1024);
    if (build_line.size() != 65 || build_line.back() != '\n') {
        throw std::invalid_argument("invalid E03 archive build identifier");
    }
    const auto build = std::string_view(build_line).substr(0, 64);
    const auto results = directory / "results";
    if (settings.stable_lifetimes == 0 || settings.admitted != settings.seeds.size() ||
        fs::exists(results / "diagnostics.txt")) {
        throw std::invalid_argument("E03 cross requires a complete archived run with both assessment panels");
    }
    return {settings.stable_lifetimes, load_cases(results, settings, build)};
}

bool matches_score(const Score& score, const Row& saved) {
    return score.tally.choices == number(saved, "choices") && score.tally.suboptimal == number(saved, "suboptimal") &&
           score.tally.rewards == number(saved, "rewards") && score.trajectory == number(saved, "trajectory") &&
           score.sign_trajectory == number(saved, "sign_trajectory") && score.changed_weights == number(saved, "changed_weights") &&
           score.early.choices == number(saved, "early_choices") && score.early.suboptimal == number(saved, "early_suboptimal") &&
           score.late.choices == number(saved, "late_choices") && score.late.suboptimal == number(saved, "late_suboptimal");
}

void check_donor(const Score& donor, const Row& saved) {
    if (!matches_score(donor, saved)) {
        throw std::runtime_error("E03 donor differs from archived crossover at case " + saved.at("case") +
                                 "/" + saved.at("origin") + "/" + saved.at("assessment_rule") + "/" + saved.at("panel"));
    }
}

const Row& crossover_control(const std::vector<Row>& recorded, const ArchiveCase& source, std::size_t id,
                             std::size_t origin, std::size_t rule, std::size_t panel) {
    const auto index = ((id * pilot_treatments.size() + origin) * pilot_treatments.size() + rule) *
                       panel_names.size() + panel;
    const auto& saved = recorded[index];
    if (number(saved, "case") != id || number(saved, "seed") != source.spec.seed ||
        number(saved, "winner") != source.winners[origin].candidate.id ||
        saved.at("origin") != pilot_treatment_names[origin] ||
        saved.at("assessment_rule") != pilot_treatment_names[rule] || saved.at("panel") != panel_names[panel]) {
        throw std::invalid_argument("E03 control schedule differs from archived crossover");
    }
    return saved;
}

BlockMatrix evaluate_blocks(const ArchiveCase& source, std::uint32_t stable_lifetimes, std::uint32_t id,
                            const std::vector<Row>& recorded) {
    BlockMatrix matrix{};
    for (std::size_t o = 0; o < reward_arms.size(); ++o) {
        const auto origin = reward_arms[o];
        const auto& winner = source.winners[origin].candidate;
        for (std::size_t d = 0; d < reward_arms.size(); ++d) {
            const auto donor = reward_arms[d];
            for (std::size_t p = 0; p < panel_names.size(); ++p) {
                const auto& saved = crossover_control(recorded, source, id, origin, donor, p);
                matrix[o][d][p] = detail::assess_blocks(winner.genome, source.spec,
                                                       archived_panel(source.spec, stable_lifetimes, donor, p));
                check_donor(matrix[o][d][p].donor, saved);
            }
        }
    }
    return matrix;
}

void check_reset_geometry(const ArchiveCase& source, std::uint32_t stable_lifetimes) {
    if (source.spec.bandit != detail::reset_shape || source.spec.assessment_lifetimes != detail::reset_lifetimes ||
        stable_lifetimes != detail::reset_lifetimes) {
        throw std::invalid_argument("E03 reset diagnosis requires eight 24-choice blocks and 64 assessment lifetimes");
    }
}

ResetControls evaluate_reset_controls(const ArchiveCase& source, std::uint32_t stable_lifetimes, std::uint32_t id,
                                      const std::vector<Row>& recorded) {
    check_reset_geometry(source, stable_lifetimes);
    ResetControls controls{};
    constexpr auto rule = reward_arms.front();
    for (std::size_t o = 0; o < reward_arms.size(); ++o) {
        const auto origin = reward_arms[o];
        for (std::size_t p = 0; p < panel_names.size(); ++p) {
            const auto& saved = crossover_control(recorded, source, id, origin, rule, p);
            auto& cell = controls[o][p];
            cell.score = detail::evaluate_genome(source.winners[origin].candidate.genome, source.spec,
                                                 archived_panel(source.spec, stable_lifetimes, rule, p), cell.work);
            check_donor(cell.score, saved);
        }
    }
    return controls;
}

void write_reset_steps(std::ostream& out, const std::vector<std::uint32_t>& steps) {
    for (std::size_t i = 0; i < steps.size(); ++i) {
        out << (i == 0 ? "" : "|") << steps[i];
    }
}

enum class ResetLog { plastic, activations, attenuation };

void write_reset_header(std::ostream& out, ResetLog log) {
    out << "case,seed,origin,panel,condition,lifetime,winner,choices,suboptimal,rewards,"
           "early_choices,early_suboptimal,late_choices,late_suboptimal,trajectory,changed_weights,sign_trajectory,"
           "syn_ops,neuron_ops,plastic_ops,sign_draws,detector_observations,schedule_draws,reset_edges,"
           "yoke_offset,reset_steps,feedback_tape";
    if (log != ResetLog::plastic) {
        out << ",activation_writes";
    }
    if (log == ResetLog::attenuation) {
        out << ",attenuation_ops,attenuation_tape";
    }
    out << '\n';
}

void write_score_work(std::ostream& out, const Score& score, const SearchWork& work) {
    out << score.tally.choices << ',' << score.tally.suboptimal << ',' << score.tally.rewards << ','
        << score.early.choices << ',' << score.early.suboptimal << ',' << score.late.choices << ','
        << score.late.suboptimal << ',' << score.trajectory << ',' << score.changed_weights << ','
        << score.sign_trajectory << ',' << work.syn_ops << ',' << work.neuron_ops << ',' << work.plastic_ops << ','
        << work.sham_draws;
}

enum class ReadoutLog { evidence, transfer, routing };

void write_readout_header(std::ostream& out, ReadoutLog log) {
    out << "case,seed,origin,panel,condition,lifetime,winner,choices,suboptimal,rewards,"
           "early_choices,early_suboptimal,late_choices,late_suboptimal,trajectory,changed_weights,"
           "sign_trajectory,syn_ops,neuron_ops,plastic_ops,sign_draws,first_two,first_three,gate_bits,gate_trajectory";
    if (log != ReadoutLog::evidence) {
        out << ",initial_gate_bits";
    }
    out << ",feedback_tape";
    if (log == ReadoutLog::routing) {
        out << ",muted_choices,conflict_checks,schedule_draws,mute_offset,mute_tape";
    }
    out << '\n';
}

void write_readout_result(std::ostream& out, const detail::ReadoutTrial& trial, ReadoutLog log) {
    write_score_work(out, trial.score, trial.work);
    out << ',' << trial.first_two << ',' << trial.first_three << ',' << trial.gate_bits << ',' << trial.gate_trajectory;
    if (log != ReadoutLog::evidence) {
        out << ',' << trial.initial_gate_bits;
    }
    out << ',' << trial.feedback_tape;
    if (log == ReadoutLog::routing) {
        out << ',' << trial.muted_choices << ',' << trial.conflict_checks << ',' << trial.schedule_draws
            << ',' << trial.mute_offset << ',' << trial.mute_tape;
    }
    out << '\n';
}

void write_reset_result(std::ostream& out, const detail::ResetTrial& trial, ResetLog log) {
    write_score_work(out, trial.score, trial.work);
    out << ',' << trial.detector_observations << ',' << trial.schedule_draws << ','
        << trial.reset_edges << ',' << trial.yoke_offset << ',';
    write_reset_steps(out, trial.reset_steps);
    out << ',' << trial.feedback_tape;
    if (log != ResetLog::plastic) {
        out << ',' << trial.activation_writes;
    }
    if (log == ResetLog::attenuation) {
        out << ',' << trial.attenuation_ops << ',' << trial.attenuation_tape;
    }
    out << '\n';
}

constexpr auto reset_rows_per_source = 1 + detail::reset_lifetimes * detail::reset_policy_names.size();
constexpr auto recurrence_rows_per_source = 1 + detail::reset_lifetimes * detail::recurrence_policy_names.size();
constexpr auto attenuation_rows_per_source = 1 + detail::reset_lifetimes * detail::attenuation_policy_names.size();

void check_reset_position(const Row& saved, const ArchiveCase& source, std::size_t id, std::size_t origin,
                          std::size_t panel, std::size_t life, std::string_view condition) {
    if (number(saved, "case") != id || number(saved, "seed") != source.spec.seed ||
        saved.at("origin") != pilot_treatment_names[origin] || saved.at("panel") != panel_names[panel] ||
        saved.at("condition") != condition || number(saved, "lifetime") != life ||
        number(saved, "winner") != source.winners[origin].candidate.id) {
        throw std::invalid_argument("E03 replay schedule differs from the reset archive");
    }
}

void check_reset_replay(const detail::ResetTrial& donor, const Row& saved) {
    const auto& work = donor.work;
    std::ostringstream steps;
    write_reset_steps(steps, donor.reset_steps);
    const auto activation_writes = saved.contains("activation_writes") ? number(saved, "activation_writes") : 0;
    if (!matches_score(donor.score, saved) || donor.feedback_tape != saved.at("feedback_tape") ||
        steps.str() != saved.at("reset_steps") || work.syn_ops != number(saved, "syn_ops") ||
        work.neuron_ops != number(saved, "neuron_ops") || work.plastic_ops != number(saved, "plastic_ops") ||
        work.sham_draws != number(saved, "sign_draws") || donor.reset_edges != number(saved, "reset_edges") ||
        donor.detector_observations != number(saved, "detector_observations") ||
        donor.activation_writes != activation_writes ||
        number(saved, "schedule_draws") != 0 || number(saved, "yoke_offset") != 0) {
        throw std::runtime_error("E03 replay differs from the reset archive at case " +
                                 saved.at("case") + "/" + saved.at("origin") + "/" + saved.at("panel") +
                                 "/" + saved.at("lifetime") + "/" + saved.at("condition"));
    }
}

StateMatrix evaluate_switch_state(const ArchiveCase& source, std::uint32_t stable_lifetimes, std::size_t id,
                                  const std::vector<Row>& saved) {
    check_reset_geometry(source, stable_lifetimes);
    StateMatrix matrix{};
    for (std::size_t o = 0; o < reward_arms.size(); ++o) {
        const auto origin = reward_arms[o];
        const auto& winner = source.winners[origin].candidate;
        for (std::size_t p = 0; p < panel_names.size(); ++p) {
            const auto offset = ((id * reward_arms.size() + o) * panel_names.size() + p) * reset_rows_per_source + 1;
            auto& lifetimes = matrix[o][p];
            lifetimes = detail::assess_switch_state(winner.genome, source.spec.seed, reset_panels[p],
                                                    fixed_mapping(source.spec.seed, p));
            for (std::size_t life = 0; life < lifetimes.size(); ++life) {
                const auto index = offset + life * detail::reset_policy_names.size() +
                                   static_cast<std::size_t>(detail::ResetPolicy::observable);
                const auto& row = saved[index];
                check_reset_position(row, source, id, origin, p, life, "observable");
                const auto& [donor, blocks] = lifetimes[life];
                check_reset_replay(donor, row);
                for (std::size_t block = 0; block < blocks.size(); ++block) {
                    const auto& tape = blocks[block].front().feedback_tape;
                    const auto retained = std::string_view(tape.data(), tape.size());
                    if (retained != std::string_view(donor.feedback_tape).substr(block * detail::reset_shape.choices,
                                                                               detail::state_probe_choices)) {
                        throw std::logic_error("E03 unaltered switch-state probe diverged from its donor");
                    }
                }
            }
        }
    }
    return matrix;
}

TimingMatrix evaluate_reset_timing(const ArchiveCase& source, std::uint32_t stable_lifetimes, std::size_t id,
                                   const std::vector<Row>& saved) {
    check_reset_geometry(source, stable_lifetimes);
    TimingMatrix matrix{};
    for (std::size_t o = 0; o < reward_arms.size(); ++o) {
        const auto origin = reward_arms[o];
        const auto& genome = source.winners[origin].candidate.genome;
        for (std::size_t p = 0; p < panel_names.size(); ++p) {
            const auto offset = ((id * reward_arms.size() + o) * panel_names.size() + p) * recurrence_rows_per_source + 1;
            auto& lifetimes = matrix[o][p];
            lifetimes = detail::assess_reset_timing(genome, source.spec.seed, recurrence_panels[p],
                                                   fixed_mapping(source.spec.seed, p));
            for (std::size_t life = 0; life < lifetimes.size(); ++life) {
                const auto start = offset + life * detail::recurrence_policy_names.size();
                constexpr auto early = static_cast<std::size_t>(detail::ResetPolicy::early_recurrence);
                constexpr auto oracle = static_cast<std::size_t>(detail::ResetPolicy::oracle);
                const auto& observed_row = saved[start + early];
                const auto& oracle_row = saved[start + oracle];
                check_reset_position(observed_row, source, id, origin, p, life, detail::recurrence_policy_names[early]);
                check_reset_position(oracle_row, source, id, origin, p, life, detail::recurrence_policy_names[oracle]);
                check_reset_replay(lifetimes[life].front(), observed_row);
                check_reset_replay(lifetimes[life].back(), oracle_row);
            }
        }
    }
    return matrix;
}

ReadoutMatrix evaluate_evidence_readout(const ArchiveCase& source, std::uint32_t stable_lifetimes, std::size_t id,
                                       const std::vector<Row>& saved) {
    check_reset_geometry(source, stable_lifetimes);
    constexpr auto frozen_slot = static_cast<std::size_t>(detail::ResetPolicy::frozen);
    static_assert(std::string_view(detail::attenuation_policy_names[frozen_slot]) == "frozen");
    ReadoutMatrix matrix{};
    for (std::size_t o = 0; o < reward_arms.size(); ++o) {
        const auto origin = reward_arms[o];
        const auto& genome = source.winners[origin].candidate.genome;
        for (std::size_t p = 0; p < panel_names.size(); ++p) {
            const auto offset = ((id * reward_arms.size() + o) * panel_names.size() + p) * attenuation_rows_per_source + 1;
            auto& lifetimes = matrix[o][p];
            lifetimes = detail::assess_evidence_readout(genome, source.spec.seed, attenuation_panels[p],
                                                       fixed_mapping(source.spec.seed, p));
            for (std::size_t life = 0; life < lifetimes.size(); ++life) {
                const auto& row = saved[offset + life * detail::attenuation_policy_names.size() + frozen_slot];
                check_reset_position(row, source, id, origin, p, life, "frozen");
                const auto& identity = lifetimes[life].front();
                if (!matches_score(identity.score, row) || identity.feedback_tape != row.at("feedback_tape")) {
                    throw std::runtime_error("E03 frozen evidence readout differs from its archived parent at case " +
                                             row.at("case") + "/" + row.at("origin") + "/" + row.at("panel") +
                                             "/" + row.at("lifetime"));
                }
            }
        }
    }
    return matrix;
}

void check_readout_replay(const detail::ReadoutTrial& observed, const Row& row) {
    if (!matches_score(observed.score, row) || observed.feedback_tape != row.at("feedback_tape") ||
        observed.first_two != number(row, "first_two") || observed.first_three != number(row, "first_three") ||
        observed.gate_bits != number(row, "gate_bits") || observed.gate_trajectory != number(row, "gate_trajectory") ||
        (row.contains("initial_gate_bits") && observed.initial_gate_bits != number(row, "initial_gate_bits")) ||
        (row.contains("mute_tape") && observed.mute_tape != row.at("mute_tape")) ||
        observed.work.syn_ops != number(row, "syn_ops") || observed.work.neuron_ops != number(row, "neuron_ops") ||
        observed.work.plastic_ops != number(row, "plastic_ops") || observed.work.sham_draws != number(row, "sign_draws")) {
        throw std::runtime_error("E03 gate replay differs from its archive at case " + row.at("case") +
                                 "/" + row.at("origin") + "/" + row.at("lifetime") + "/" + row.at("condition"));
    }
}

GateTransferMatrix evaluate_gate_transfer(const ArchiveCase& source, std::uint32_t stable_lifetimes, std::size_t id,
                                         const std::vector<Row>& saved) {
    check_reset_geometry(source, stable_lifetimes);
    GateTransferMatrix matrix{};
    const auto donor_arm = *fixed_mapping(source.spec.seed, stable);
    for (std::size_t o = 0; o < reward_arms.size(); ++o) {
        const auto origin = reward_arms[o];
        const auto& genome = source.winners[origin].candidate.genome;
        auto& lifetimes = matrix[o];
        lifetimes = detail::assess_gate_transfer(genome, source.spec.seed, attenuation_panels[stable],
                                                 donor_arm, gate_transfer_panels);
        const auto offset = ((id * reward_arms.size() + o) * panel_names.size() + stable) * detail::reset_lifetimes;
        for (std::size_t life = 0; life < lifetimes.size(); ++life) {
            for (std::size_t donor = 0; donor < gate_donors.size(); ++donor) {
                const auto& row = saved[(offset + life) * detail::readout_policy_names.size() + donor + 1];
                check_reset_position(row, source, id, origin, stable, life, gate_donors[donor]);
                check_readout_replay(lifetimes[life].donors[donor], row);
            }
        }
    }
    return matrix;
}

GateRoutingMatrix evaluate_gate_routing(const ArchiveCase& source, std::uint32_t stable_lifetimes, std::size_t id,
                                       const std::vector<Row>& saved) {
    check_reset_geometry(source, stable_lifetimes);
    GateRoutingMatrix matrix{};
    const auto donor_arm = *fixed_mapping(source.spec.seed, stable);
    for (std::size_t o = 0; o < reward_arms.size(); ++o) {
        const auto origin = reward_arms[o];
        auto& lifetimes = matrix[o];
        lifetimes = detail::assess_gate_routing(source.winners[origin].candidate.genome, source.spec.seed,
                                               attenuation_panels[stable], donor_arm, gate_routing_panels);
        const auto offset = ((id * reward_arms.size() + o) * panel_names.size() + stable) * detail::reset_lifetimes;
        for (std::size_t life = 0; life < lifetimes.size(); ++life) {
            const auto& row = saved[(offset + life) * detail::readout_policy_names.size() + 1];
            check_reset_position(row, source, id, origin, stable, life, "reward");
            check_readout_replay(lifetimes[life].donor, row);
        }
    }
    return matrix;
}

GateLocalizationMatrix evaluate_gate_localization(const ArchiveCase& source, std::uint32_t stable_lifetimes,
                                                 std::size_t id, const std::vector<Row>& saved) {
    check_reset_geometry(source, stable_lifetimes);
    GateLocalizationMatrix matrix{};
    constexpr auto modes = detail::gate_routing_policy_names;
    constexpr std::size_t always = 1, conflict = 2, oracle = 4;
    static_assert(std::string_view{modes[always]} == "always" && std::string_view{modes[conflict]} == "conflict" &&
                  std::string_view{modes[oracle]} == "oracle");
    for (std::size_t o = 0; o < reward_arms.size(); ++o) {
        const auto origin = reward_arms[o];
        const auto& genome = source.winners[origin].candidate.genome;
        auto& lifetimes = matrix[o];
        lifetimes.reserve(detail::reset_lifetimes);
        for (std::uint32_t life = 0; life < detail::reset_lifetimes; ++life) {
            const auto base = ((id * reward_arms.size() + o) * detail::reset_lifetimes + life) *
                                  gate_routing_rows_per_lifetime + 1;
            const auto& unmuted = saved[base + always];
            const auto& muted = saved[base + conflict];
            const auto& known = saved[base + oracle];
            check_reset_position(unmuted, source, id, origin, changing, life, modes[always]);
            check_reset_position(muted, source, id, origin, changing, life, modes[conflict]);
            check_reset_position(known, source, id, origin, changing, life, modes[oracle]);
            const auto bits = number(unmuted, "initial_gate_bits");
            if (bits > std::numeric_limits<std::uint32_t>::max()) {
                throw std::invalid_argument("invalid E03 archived gate weight bits");
            }
            const auto gain = std::bit_cast<float>(static_cast<std::uint32_t>(bits));
            const BanditKey key{source.spec.seed, gate_routing_panels[changing], life};
            auto trials = detail::assess_gate_localization(genome, key, gain, muted.at("mute_tape"),
                                                          known.at("mute_tape"));
            check_readout_replay(trials[0], unmuted);
            check_readout_replay(trials[1], muted);
            lifetimes.push_back(std::move(trials));
        }
    }
    return matrix;
}

} // namespace

void write_e03_cross(const fs::path& directory, std::ostream& out, std::uint32_t workers) {
    detail::check_workers(workers);
    const auto [stable_lifetimes, sources] = load_complete_archive(directory);
    const auto count = static_cast<std::uint32_t>(sources.size());
    const auto controls = detail::evaluate_ordered(count, workers, [&](auto id) {
        Matrix matrix{};
        evaluate_matrix(sources[id], stable_lifetimes, true, matrix);
        return matrix;
    });
    const auto crossed = detail::evaluate_ordered(count, workers, [&](auto id) {
        auto matrix = controls[id];
        evaluate_matrix(sources[id], stable_lifetimes, false, matrix);
        return matrix;
    });

    out << "case,seed,origin,assessment_rule,panel,winner,archive_control,choices,suboptimal,rewards,"
           "early_choices,early_suboptimal,late_choices,late_suboptimal,trajectory,changed_weights,"
           "sign_trajectory,syn_ops,plastic_ops,sign_draws\n";
    for (std::size_t id = 0; id < sources.size(); ++id) {
        for (std::size_t i = 0; i < pilot_treatments.size(); ++i) {
            const auto& source = sources[id];
            for (std::size_t j = 0; j < pilot_treatments.size(); ++j) {
                for (std::size_t p = 0; p < panel_names.size(); ++p) {
                    const auto& [score, work] = crossed[id][i][j][p];
                    out << id << ',' << source.spec.seed << ',' << pilot_treatment_names[i] << ','
                        << pilot_treatment_names[j] << ',' << panel_names[p] << ','
                        << source.winners[i].candidate.id << ',' << archive_control(i, j, p) << ','
                        << score.tally.choices << ',' << score.tally.suboptimal << ',' << score.tally.rewards << ','
                        << score.early.choices << ',' << score.early.suboptimal << ',' << score.late.choices << ','
                        << score.late.suboptimal << ',' << score.trajectory << ',' << score.changed_weights << ','
                        << score.sign_trajectory << ',' << work.syn_ops << ',' << work.plastic_ops << ','
                        << work.sham_draws << '\n';
                }
            }
        }
    }
}

void write_e03_blocks(const fs::path& directory, const fs::path& cross_cells, std::ostream& out, std::uint32_t workers) {
    detail::check_workers(workers);
    const auto [stable_lifetimes, sources] = load_complete_archive(directory);
    const auto saved = read_table(cross_cells, sources.size() * pilot_treatments.size() *
                                              pilot_treatments.size() * panel_names.size());
    const auto matrices = detail::evaluate_ordered(static_cast<std::uint32_t>(sources.size()), workers, [&](auto id) {
        return evaluate_blocks(sources[id], stable_lifetimes, id, saved);
    });
    out << "case,seed,origin,donor_rule,panel,winner,plastic_state,feedback,context,blocks,choices,suboptimal,"
           "rewards,first_suboptimal,early_choices,early_suboptimal,late_choices,late_suboptimal,trajectory,"
           "donor_trajectory,donor_sign_trajectory,syn_ops,plastic_ops,sign_draws,reset_edges\n";
    for (std::size_t id = 0; id < sources.size(); ++id) {
        for (std::size_t o = 0; o < reward_arms.size(); ++o) {
            const auto origin = reward_arms[o];
            for (std::size_t d = 0; d < reward_arms.size(); ++d) {
                for (std::size_t p = 0; p < panel_names.size(); ++p) {
                    const auto& assessment = matrices[id][o][d][p];
                    for (std::size_t reset = 0; reset < assessment.probes.size(); ++reset) {
                        for (std::size_t f = 0; f < feedback_names.size(); ++f) {
                            for (std::size_t c = 0; c < detail::block_context_names.size(); ++c) {
                                const auto& b = assessment.probes[reset][f][c];
                                out << id << ',' << sources[id].spec.seed << ',' << pilot_treatment_names[origin] << ','
                                    << pilot_treatment_names[reward_arms[d]] << ',' << panel_names[p] << ','
                                    << sources[id].winners[origin].candidate.id << ','
                                    << (reset == 0 ? "retained" : "reset") << ',' << feedback_names[f] << ','
                                    << detail::block_context_names[c] << ',' << b.blocks << ',' << b.tally.choices << ','
                                    << b.tally.suboptimal << ',' << b.tally.rewards << ',' << b.first_suboptimal << ','
                                    << b.early.choices << ',' << b.early.suboptimal << ',' << b.late.choices << ','
                                    << b.late.suboptimal << ',' << b.trajectory << ',' << assessment.donor.trajectory << ','
                                    << assessment.donor.sign_trajectory << ',' << b.work.syn_ops << ',' << b.work.plastic_ops
                                    << ',' << b.work.sham_draws << ',' << b.reset_edges << '\n';
                            }
                        }
                    }
                }
            }
        }
    }
}

namespace {

template<std::size_t N, class Assess>
void write_reset_matrix(const fs::path& directory, const fs::path& cross_cells, std::ostream& out,
                        std::uint32_t workers, const std::array<std::uint64_t, panel_names.size()>& panels,
                        const std::array<const char*, N>& conditions, Assess assess, ResetLog log) {
    detail::check_workers(workers);
    const auto [stable_lifetimes, sources] = load_complete_archive(directory);
    const auto saved = read_table(cross_cells, sources.size() * pilot_treatments.size() *
                                              pilot_treatments.size() * panel_names.size());
    const auto count = static_cast<std::uint32_t>(sources.size());
    const auto controls = detail::evaluate_ordered(count, workers, [&](auto id) {
        return evaluate_reset_controls(sources[id], stable_lifetimes, id, saved);
    });
    const auto matrices = detail::evaluate_ordered(count, workers, [&](auto id) {
        using Lifetimes = std::vector<std::array<detail::ResetTrial, N>>;
        std::array<std::array<Lifetimes, panel_names.size()>, reward_arms.size()> matrix{};
        const auto& source = sources[id];
        for (std::size_t o = 0; o < reward_arms.size(); ++o) {
            const auto& genome = source.winners[reward_arms[o]].candidate.genome;
            for (std::size_t p = 0; p < panel_names.size(); ++p) {
                matrix[o][p] = assess(genome, source.spec.seed, panels[p], fixed_mapping(source.spec.seed, p));
            }
        }
        return matrix;
    });
    write_reset_header(out, log);
    for (std::size_t id = 0; id < sources.size(); ++id) {
        for (std::size_t o = 0; o < reward_arms.size(); ++o) {
            const auto origin = reward_arms[o];
            for (std::size_t p = 0; p < panel_names.size(); ++p) {
                const auto write_trial = [&](std::string_view condition, std::optional<std::uint32_t> lifetime,
                                             const detail::ResetTrial& trial) {
                    out << id << ',' << sources[id].spec.seed << ',' << pilot_treatment_names[origin] << ','
                        << panel_names[p] << ',' << condition << ',';
                    if (lifetime) {
                        out << *lifetime;
                    } else {
                        out << "all";
                    }
                    out << ',' << sources[id].winners[origin].candidate.id << ',';
                    write_reset_result(out, trial, log);
                };
                write_trial("archive_control", {}, controls[id][o][p]);
                for (std::uint32_t life = 0; life < detail::reset_lifetimes; ++life) {
                    for (std::size_t mode = 0; mode < conditions.size(); ++mode) {
                        write_trial(conditions[mode], life, matrices[id][o][p][life][mode]);
                    }
                }
            }
        }
    }
    if (!out) {
        throw std::runtime_error("could not write E03 reset results");
    }
}

} // namespace

void write_e03_resets(const fs::path& directory, const fs::path& cross_cells, std::ostream& out, std::uint32_t workers) {
    write_reset_matrix(directory, cross_cells, out, workers, reset_panels, detail::reset_policy_names,
                       detail::assess_resets, ResetLog::plastic);
}

void write_e03_recurrence(const fs::path& directory, const fs::path& cross_cells, std::ostream& out,
                          std::uint32_t workers) {
    write_reset_matrix(directory, cross_cells, out, workers, recurrence_panels, detail::recurrence_policy_names,
                       detail::assess_recurrence, ResetLog::activations);
}

void write_e03_attenuation(const fs::path& directory, const fs::path& cross_cells, std::ostream& out,
                           std::uint32_t workers) {
    write_reset_matrix(directory, cross_cells, out, workers, attenuation_panels, detail::attenuation_policy_names,
                       detail::assess_attenuation, ResetLog::attenuation);
}

void write_e03_evidence_readout(const fs::path& directory, const fs::path& attenuation_cells, std::ostream& out,
                                std::uint32_t workers) {
    detail::check_workers(workers);
    const auto [stable_lifetimes, sources] = load_complete_archive(directory);
    const auto count = sources.size() * reward_arms.size() * panel_names.size() * attenuation_rows_per_source;
    const auto saved = read_table(attenuation_cells, count, count * 1024 + 4096);
    const auto matrices = detail::evaluate_ordered(static_cast<std::uint32_t>(sources.size()), workers, [&](auto id) {
        return evaluate_evidence_readout(sources[id], stable_lifetimes, id, saved);
    });
    write_readout_header(out, ReadoutLog::evidence);
    for (std::size_t id = 0; id < sources.size(); ++id) {
        const auto& source = sources[id];
        for (std::size_t o = 0; o < reward_arms.size(); ++o) {
            const auto origin = reward_arms[o];
            for (std::size_t p = 0; p < panel_names.size(); ++p) {
                const auto& lifetimes = matrices[id][o][p];
                for (std::size_t life = 0; life < lifetimes.size(); ++life) {
                    for (std::size_t mode = 0; mode < detail::readout_policy_names.size(); ++mode) {
                        const auto& trial = lifetimes[life][mode];
                        out << id << ',' << source.spec.seed << ',' << pilot_treatment_names[origin] << ','
                            << panel_names[p] << ',' << detail::readout_policy_names[mode] << ',' << life << ','
                            << source.winners[origin].candidate.id << ',';
                        write_readout_result(out, trial, ReadoutLog::evidence);
                    }
                }
            }
        }
    }
    if (!out) {
        throw std::runtime_error("could not write E03 evidence readout results");
    }
}

void write_e03_gate_transfer(const fs::path& directory, const fs::path& readout_cells, std::ostream& out,
                            std::uint32_t workers) {
    detail::check_workers(workers);
    const auto [stable_lifetimes, sources] = load_complete_archive(directory);
    const auto count = sources.size() * reward_arms.size() * panel_names.size() *
                       detail::reset_lifetimes * detail::readout_policy_names.size();
    const auto saved = read_table(readout_cells, count, count * 1024 + 4096);
    const auto matrices = detail::evaluate_ordered(static_cast<std::uint32_t>(sources.size()), workers, [&](auto id) {
        return evaluate_gate_transfer(sources[id], stable_lifetimes, id, saved);
    });
    write_readout_header(out, ReadoutLog::transfer);
    for (std::size_t id = 0; id < sources.size(); ++id) {
        const auto& source = sources[id];
        for (std::size_t o = 0; o < reward_arms.size(); ++o) {
            const auto origin = reward_arms[o];
            const auto& lifetimes = matrices[id][o];
            for (std::size_t life = 0; life < lifetimes.size(); ++life) {
                const auto write_trial = [&](std::string_view panel, std::string_view condition,
                                             const detail::ReadoutTrial& trial) {
                    out << id << ',' << source.spec.seed << ',' << pilot_treatment_names[origin] << ','
                        << panel << ',' << condition << ',' << life << ',' << source.winners[origin].candidate.id << ',';
                    write_readout_result(out, trial, ReadoutLog::transfer);
                };
                for (std::size_t donor = 0; donor < gate_donors.size(); ++donor) {
                    write_trial("donor", gate_donors[donor], lifetimes[life].donors[donor]);
                }
                for (std::size_t p = 0; p < panel_names.size(); ++p) {
                    for (std::size_t mode = 0; mode < detail::gate_transfer_policy_names.size(); ++mode) {
                        write_trial(panel_names[p], detail::gate_transfer_policy_names[mode], lifetimes[life].targets[p][mode]);
                    }
                }
            }
        }
    }
    if (!out) {
        throw std::runtime_error("could not write E03 gate transfer results");
    }
}

void write_e03_gate_routing(const fs::path& directory, const fs::path& readout_cells, std::ostream& out,
                            std::uint32_t workers) {
    detail::check_workers(workers);
    const auto [stable_lifetimes, sources] = load_complete_archive(directory);
    const auto count = sources.size() * reward_arms.size() * panel_names.size() *
                       detail::reset_lifetimes * detail::readout_policy_names.size();
    const auto saved = read_table(readout_cells, count, count * 1024 + 4096);
    const auto matrices = detail::evaluate_ordered(static_cast<std::uint32_t>(sources.size()), workers, [&](auto id) {
        return evaluate_gate_routing(sources[id], stable_lifetimes, id, saved);
    });
    write_readout_header(out, ReadoutLog::routing);
    for (std::size_t id = 0; id < sources.size(); ++id) {
        const auto& source = sources[id];
        for (std::size_t o = 0; o < reward_arms.size(); ++o) {
            const auto origin = reward_arms[o];
            const auto& lifetimes = matrices[id][o];
            for (std::size_t life = 0; life < lifetimes.size(); ++life) {
                const auto write_trial = [&](std::string_view panel, std::string_view condition,
                                             const detail::ReadoutTrial& trial) {
                    out << id << ',' << source.spec.seed << ',' << pilot_treatment_names[origin] << ','
                        << panel << ',' << condition << ',' << life << ',' << source.winners[origin].candidate.id << ',';
                    write_readout_result(out, trial, ReadoutLog::routing);
                };
                write_trial("donor", "reward", lifetimes[life].donor);
                for (std::size_t p = 0; p < panel_names.size(); ++p) {
                    for (std::size_t mode = 0; mode < detail::gate_routing_policy_names.size(); ++mode) {
                        write_trial(panel_names[p], detail::gate_routing_policy_names[mode], lifetimes[life].targets[p][mode]);
                    }
                }
            }
        }
    }
    if (!out) {
        throw std::runtime_error("could not write E03 gate routing results");
    }
}

void write_e03_gate_localization(const fs::path& directory, const fs::path& routing_cells, std::ostream& out,
                                 std::uint32_t workers) {
    detail::check_workers(workers);
    const auto [stable_lifetimes, sources] = load_complete_archive(directory);
    const auto count = sources.size() * reward_arms.size() * detail::reset_lifetimes * gate_routing_rows_per_lifetime;
    const auto saved = read_table(routing_cells, count, count * 1024 + 4096);
    const auto matrices = detail::evaluate_ordered(static_cast<std::uint32_t>(sources.size()), workers, [&](auto id) {
        return evaluate_gate_localization(sources[id], stable_lifetimes, id, saved);
    });
    write_readout_header(out, ReadoutLog::routing);
    for (std::size_t id = 0; id < sources.size(); ++id) {
        const auto& source = sources[id];
        for (std::size_t o = 0; o < reward_arms.size(); ++o) {
            const auto origin = reward_arms[o];
            const auto& lifetimes = matrices[id][o];
            for (std::size_t life = 0; life < lifetimes.size(); ++life) {
                for (std::size_t mode = 0; mode < detail::gate_localization_policy_names.size(); ++mode) {
                    out << id << ',' << source.spec.seed << ',' << pilot_treatment_names[origin] << ','
                        << panel_names[changing] << ',' << detail::gate_localization_policy_names[mode] << ','
                        << life << ',' << source.winners[origin].candidate.id << ',';
                    write_readout_result(out, lifetimes[life][mode], ReadoutLog::routing);
                }
            }
        }
    }
    if (!out) {
        throw std::runtime_error("could not write E03 gate localization results");
    }
}

void write_e03_reset_timing(const fs::path& directory, const fs::path& recurrence_cells, std::ostream& out,
                            std::uint32_t workers) {
    detail::check_workers(workers);
    const auto [stable_lifetimes, sources] = load_complete_archive(directory);
    const auto count = sources.size() * reward_arms.size() * panel_names.size() * recurrence_rows_per_source;
    const auto saved = read_table(recurrence_cells, count, count * 1024 + 4096);
    const auto matrices = detail::evaluate_ordered(static_cast<std::uint32_t>(sources.size()), workers, [&](auto id) {
        return evaluate_reset_timing(sources[id], stable_lifetimes, id, saved);
    });
    write_reset_header(out, ResetLog::activations);
    for (std::size_t id = 0; id < sources.size(); ++id) {
        const auto& source = sources[id];
        for (std::size_t o = 0; o < reward_arms.size(); ++o) {
            const auto origin = reward_arms[o];
            for (std::size_t p = 0; p < panel_names.size(); ++p) {
                const auto& lifetimes = matrices[id][o][p];
                for (std::size_t life = 0; life < lifetimes.size(); ++life) {
                    for (std::size_t mode = 0; mode < detail::timing_policy_names.size(); ++mode) {
                        out << id << ',' << source.spec.seed << ',' << pilot_treatment_names[origin] << ','
                            << panel_names[p] << ',' << detail::timing_policy_names[mode] << ',' << life << ','
                            << source.winners[origin].candidate.id << ',';
                        write_reset_result(out, lifetimes[life][mode], ResetLog::activations);
                    }
                }
            }
        }
    }
    if (!out) {
        throw std::runtime_error("could not write E03 reset timing results");
    }
}

void write_e03_switch_state(const fs::path& directory, const fs::path& reset_cells, std::ostream& out,
                            std::uint32_t workers) {
    detail::check_workers(workers);
    const auto [stable_lifetimes, sources] = load_complete_archive(directory);
    const auto count = sources.size() * reward_arms.size() * panel_names.size() * reset_rows_per_source;
    const auto saved = read_table(reset_cells, count, count * 1024 + 4096);
    const auto matrices = detail::evaluate_ordered(static_cast<std::uint32_t>(sources.size()), workers, [&](auto id) {
        return evaluate_switch_state(sources[id], stable_lifetimes, id, saved);
    });
    out << "case,seed,origin,panel,lifetime,block,winner,intervention,choices,suboptimal,rewards,trajectory,"
           "sign_trajectory,syn_ops,neuron_ops,plastic_ops,sign_draws,reset_edges,activation_writes,"
           "detector_reset_mask,feedback_tape\n";
    for (std::size_t id = 0; id < sources.size(); ++id) {
        const auto& source = sources[id];
        for (std::size_t o = 0; o < reward_arms.size(); ++o) {
            const auto origin = reward_arms[o];
            for (std::size_t p = 0; p < panel_names.size(); ++p) {
                const auto& lifetimes = matrices[id][o][p];
                for (std::size_t life = 0; life < lifetimes.size(); ++life) {
                    const auto& blocks = lifetimes[life].blocks;
                    for (std::size_t block = 0; block < blocks.size(); ++block) {
                        for (std::size_t mode = 0; mode < detail::state_probe_names.size(); ++mode) {
                            const auto& probe = blocks[block][mode];
                            const auto& score = probe.score;
                            const auto& work = probe.work;
                            out << id << ',' << source.spec.seed << ',' << pilot_treatment_names[origin] << ','
                                << panel_names[p] << ',' << life << ',' << block << ','
                                << source.winners[origin].candidate.id << ',' << detail::state_probe_names[mode] << ','
                                << score.tally.choices << ',' << score.tally.suboptimal << ',' << score.tally.rewards
                                << ',' << score.trajectory << ',' << score.sign_trajectory << ',' << work.syn_ops
                                << ',' << work.neuron_ops << ',' << work.plastic_ops << ',' << work.sham_draws
                                << ',' << probe.reset_edges << ',' << probe.activation_writes << ','
                                << probe.detector_reset_mask << ',';
                            out.write(probe.feedback_tape.data(), static_cast<std::streamsize>(probe.feedback_tape.size()));
                            out << '\n';
                        }
                    }
                }
            }
        }
    }
    if (!out) {
        throw std::runtime_error("could not write E03 switch-state results");
    }
}

} // namespace nbl

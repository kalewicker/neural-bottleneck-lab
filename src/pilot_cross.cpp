#include "nbl/pilot.hpp"

#include "manifest.hpp"
#include "ordered_jobs.hpp"
#include "pilot_protocol.hpp"
#include "population_checkpoint.hpp"
#include "run_files.hpp"
#include "state_file.hpp"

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
using BlockPanels = std::array<detail::BlockAssessment, panel_names.size()>;
using BlockDonors = std::array<BlockPanels, reward_arms.size()>;
using BlockMatrix = std::array<BlockDonors, reward_arms.size()>;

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

std::vector<Row> read_table(const fs::path& file, std::size_t count) {
    std::istringstream in(detail::read_file(file, 1024 * 1024));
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

void evaluate_matrix(const ArchiveCase& source, std::uint32_t stable_lifetimes, bool controls, Matrix& matrix) {
    const auto mapping = (source.spec.seed & 1U) == 0 ? Arm::left : Arm::right;
    for (std::size_t i = 0; i < pilot_treatments.size(); ++i) {
        const auto& winner = source.winners[i];
        const auto& genome = winner.candidate.genome;
        for (std::size_t j = 0; j < pilot_treatments.size(); ++j) {
            for (std::size_t panel = 0; panel < panel_names.size(); ++panel) {
                if (archive_control(i, j, panel) != controls) {
                    continue;
                }
                const detail::Evaluation evaluation{
                    .panel = panel == changing ? detail::assessment_panel : detail::stable_panel,
                    .lifetimes = panel == changing ? source.spec.assessment_lifetimes : stable_lifetimes,
                    .fixed_mapping = panel == changing ? std::optional<Arm>{} : mapping,
                    .treatment = pilot_treatments[j], .profile_blocks = true
                };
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

void check_donor(const Score& donor, const Row& saved) {
    if (donor.tally.choices != number(saved, "choices") || donor.tally.suboptimal != number(saved, "suboptimal") ||
        donor.tally.rewards != number(saved, "rewards") || donor.trajectory != number(saved, "trajectory") ||
        donor.sign_trajectory != number(saved, "sign_trajectory") || donor.changed_weights != number(saved, "changed_weights") ||
        donor.early.choices != number(saved, "early_choices") || donor.early.suboptimal != number(saved, "early_suboptimal") ||
        donor.late.choices != number(saved, "late_choices") || donor.late.suboptimal != number(saved, "late_suboptimal")) {
        throw std::runtime_error("E03 donor differs from archived crossover at case " + saved.at("case") +
                                 "/" + saved.at("origin") + "/" + saved.at("assessment_rule") + "/" + saved.at("panel"));
    }
}

BlockMatrix evaluate_blocks(const ArchiveCase& source, std::uint32_t stable_lifetimes, std::uint32_t id,
                            const std::vector<Row>& recorded) {
    const auto mapping = (source.spec.seed & 1U) == 0 ? Arm::left : Arm::right;
    BlockMatrix matrix{};
    for (std::size_t o = 0; o < reward_arms.size(); ++o) {
        const auto origin = reward_arms[o];
        const auto& winner = source.winners[origin].candidate;
        for (std::size_t d = 0; d < reward_arms.size(); ++d) {
            const auto donor = reward_arms[d];
            for (std::size_t p = 0; p < panel_names.size(); ++p) {
                const auto index = ((id * pilot_treatments.size() + origin) * pilot_treatments.size() + donor) *
                                   panel_names.size() + p;
                const auto& saved = recorded[index];
                if (number(saved, "case") != id || number(saved, "seed") != source.spec.seed ||
                    number(saved, "winner") != winner.id || saved.at("origin") != pilot_treatment_names[origin] ||
                    saved.at("assessment_rule") != pilot_treatment_names[donor] || saved.at("panel") != panel_names[p]) {
                    throw std::invalid_argument("E03 block donor schedule differs from archived crossover");
                }
                matrix[o][d][p] = detail::assess_blocks(winner.genome, source.spec, {
                    .panel = p == changing ? detail::assessment_panel : detail::stable_panel,
                    .lifetimes = p == changing ? source.spec.assessment_lifetimes : stable_lifetimes,
                    .fixed_mapping = p == changing ? std::optional<Arm>{} : mapping,
                    .treatment = pilot_treatments[donor], .profile_blocks = true
                });
                check_donor(matrix[o][d][p].donor, saved);
            }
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

} // namespace nbl

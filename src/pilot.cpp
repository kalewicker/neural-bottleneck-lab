#include "nbl/pilot.hpp"

#include "manifest.hpp"
#include "ordered_jobs.hpp"
#include "pilot_analysis.hpp"
#include "population_checkpoint.hpp"
#include "run_files.hpp"
#include "state_file.hpp"

#include <iomanip>
#include <chrono>
#include <locale>
#include <set>
#include <sstream>
#include <utility>

namespace nbl {
namespace {

namespace fs = std::filesystem;
using detail::PopulationCheckpoint;
using detail::SearchSpec;
using detail::SearchWork;
using detail::Treatment;
using Clock = std::chrono::steady_clock;
constexpr std::array treatments{Treatment::static_policy, Treatment::hebbian, Treatment::reward_modulated,
                                Treatment::sham};
constexpr std::array names{"static", "hebbian", "reward_modulated", "sham"};
constexpr std::uint64_t baseline_panel = 16384;
constexpr std::uint64_t gate_panel = 17408;
constexpr std::uint64_t migration_panel = 17409;
constexpr std::uint64_t branch_panel = 18432;
constexpr std::uint64_t assessment_panel = 19456;
constexpr std::uint64_t stable_panel = 19457;

class WallLimit final : public std::runtime_error {
public:
    WallLimit() : std::runtime_error("registered E03 wall limit reached") {}
};

void check_deadline(Clock::time_point deadline) {
    if (deadline != Clock::time_point::max() && Clock::now() >= deadline) {
        throw WallLimit{};
    }
}

struct Settings {
    SearchSpec spec;
    std::uint32_t baseline_generations, minimum_reward_ppm;
    SearchWork per_case, caps;
    std::vector<std::uint64_t> seeds;
    std::uint32_t admitted{};
    std::uint32_t stable_lifetimes{};
    std::optional<std::uint32_t> wall_seconds;
};

struct Branch {
    bool complete{};
    bool wall_limited{};
    std::string error;
    std::uint64_t winner{}, migration{};
    SearchWork work;
    detail::Score intact, frozen, stable;
};

struct Case {
    std::string_view status{"budget_excluded"};
    std::string error;
    std::uint32_t ancestor_crc{};
    detail::Score gate, stable;
    SearchWork baseline_work;
    std::array<Branch, treatments.size()> branches;
};

bool fits(const SearchWork& a, const SearchWork& cap) {
    return a.env_steps <= cap.env_steps && a.syn_ops <= cap.syn_ops && a.plastic_ops <= cap.plastic_ops;
}

SearchWork case_work(const Settings& s) {
    const auto& spec = s.spec;
    const auto ticks = std::uint64_t{spec.bandit.blocks} * spec.bandit.choices;
    const auto train = std::uint64_t{spec.population} * spec.training_lifetimes * ticks;
    const auto assessment = spec.assessment_lifetimes * ticks;
    const auto stable = s.stable_lifetimes * ticks;
    const auto migration = spec.population * ticks;
    const auto branch_train = (spec.generations - s.baseline_generations) * train;
    const auto steps = s.baseline_generations * train + assessment + stable +
                       treatments.size() * (branch_train + migration + 2 * assessment + stable);
    const auto units = spec.hidden + 2;
    const auto edges = units * detail::fan_in(spec);
    return {steps, steps * edges, steps * units, 3 * (branch_train + assessment + stable) * edges,
            2 * (branch_train + assessment + stable)};
}

Settings settings(const std::string& manifest) {
    detail::Manifest fields(manifest);
    Settings s{};
    s.seeds = fields.numbers<std::uint64_t>("seeds");
    const std::set unique(s.seeds.begin(), s.seeds.end());
    s.baseline_generations = fields.number<std::uint32_t>("baseline_generations");
    const auto branch_generations = fields.number<std::uint32_t>("branch_generations");
    s.minimum_reward_ppm = fields.number<std::uint32_t>("minimum_reward_ppm");
    if (s.seeds.empty() || s.seeds.size() > 32 || unique.size() != s.seeds.size() ||
        s.minimum_reward_ppm < 500000 || s.minimum_reward_ppm > 800000 ||
        s.baseline_generations == 0 || s.baseline_generations > 498 ||
        branch_generations < 2 || branch_generations > 500 - s.baseline_generations) {
        throw std::invalid_argument("invalid E03 cohort, horizon, or establishment threshold");
    }
    s.spec = {0, fields.number<std::uint32_t>("hidden"), fields.number<std::uint32_t>("population"),
              s.baseline_generations + branch_generations, fields.number<std::uint32_t>("training_lifetimes"),
              fields.number<std::uint32_t>("assessment_lifetimes"),
              {fields.number<std::uint32_t>("blocks"), fields.number<std::uint32_t>("choices")}};
    s.caps = {.env_steps = fields.number<std::uint64_t>("max_env_steps"),
              .syn_ops = fields.number<std::uint64_t>("max_syn_ops"),
              .plastic_ops = fields.number<std::uint64_t>("max_plastic_ops")};
    s.stable_lifetimes = fields.optional_number<std::uint32_t>("stable_assessment_lifetimes").value_or(0);
    s.wall_seconds = fields.optional_number<std::uint32_t>("max_wall_seconds");
    fields.finish();
    if (s.stable_lifetimes > 256) {
        throw std::invalid_argument("stable assessment lifetimes outside supported bounds");
    }
    static_cast<void>(detail::planned_work(s.spec));
    s.per_case = case_work(s);
    SearchWork reserved{};
    while (s.admitted < s.seeds.size()) {
        reserved += s.per_case;
        if (!fits(reserved, s.caps)) {
            break;
        }
        ++s.admitted;
    }
    return s;
}

template<class Write>
void artifact(const fs::path& file, bool verify, Write write) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    write(out);
    const auto bytes = out.str();
    if (verify) {
        if (detail::read_file(file, 8 * 1024 * 1024) != bytes) {
            throw std::runtime_error("E03 replay differs at " + file.string());
        }
    } else {
        std::ofstream destination;
        destination.exceptions(std::ios::failbit | std::ios::badbit);
        destination.open(file, std::ios::binary);
        destination << bytes;
        destination.close();
    }
}

void register_run(const fs::path& directory, const std::string& manifest, const Settings& s, bool verify) {
    const auto path = directory / (verify ? "registration" : "registration.pending");
    if (!verify) {
        fs::create_directory(path);
    }
    artifact(path / "manifest.toml", verify, [&](auto& out) { out << manifest; });
    artifact(path / "build-id.txt", verify, [](auto& out) { out << NBL_BUILD_ID << '\n'; });
    artifact(path / "plan.csv", verify, [&](auto& out) {
        out << "case,seed,fixed_arm,baseline_generations,branch_generations,env_steps,syn_ops,plastic_ops,admission\n";
        for (std::size_t i = 0; i < s.seeds.size(); ++i) {
            out << i << ',' << s.seeds[i] << ',' << (s.seeds[i] & 1U) << ',' << s.baseline_generations << ','
                << s.spec.generations - s.baseline_generations << ',' << s.per_case.env_steps << ','
                << s.per_case.syn_ops << ',' << s.per_case.plastic_ops << ','
                << (i < s.admitted ? "reserved" : "budget_excluded") << '\n';
        }
    });
    if (!verify) {
        fs::rename(path, directory / "registration");
    }
}

void roundtrip(const fs::path& file, PopulationCheckpoint& checkpoint, bool verify) {
    if (!verify) {
        detail::write_population(file, checkpoint);
    }
    auto restored = detail::read_population(file);
    if (detail::encode_population(restored) != detail::encode_population(checkpoint)) {
        throw std::runtime_error("population replay differs at " + file.string());
    }
    if (!verify) {
        checkpoint = std::move(restored);
    }
}

void advance(PopulationCheckpoint& checkpoint, std::uint32_t until, std::optional<Arm> mapping,
             std::ostream& generations, Clock::time_point deadline) {
    const auto& spec = checkpoint.spec;
    const auto panel = mapping ? baseline_panel : branch_panel;
    while (checkpoint.population.generation < until) {
        check_deadline(deadline);
        const detail::Evaluation evaluation{panel + checkpoint.population.generation, spec.training_lifetimes,
                                            mapping, checkpoint.treatment};
        const auto selection = detail::evaluate_population(checkpoint.population, spec, evaluation, checkpoint.training);
        const auto& g = selection.summary;
        generations << g.index << ',' << g.panel << ',' << g.winner << ',' << g.winner_parent << ','
                    << g.winner_rewards << ',' << g.total_rewards << ',' << g.mutations << ',' << g.clipped
                    << ',' << g.noops << ',' << g.trajectory << '\n';
        detail::breed(checkpoint.population, spec, selection);
    }
}

constexpr auto trace_columns =
    "generation,training_panel,winner,winner_parent,winner_rewards,population_rewards,mutations,clipped,noops,trajectory\n";

SearchWork difference(const SearchWork& total, const SearchWork& prefix) {
    return {total.env_steps - prefix.env_steps, total.syn_ops - prefix.syn_ops, total.neuron_ops - prefix.neuron_ops,
            total.plastic_ops - prefix.plastic_ops, total.sham_draws - prefix.sham_draws};
}

bool established(const Tally& gate, std::uint32_t ppm) {
    return (800000U - ppm) * gate.choices > 600000U * gate.suboptimal;
}

bool passed_gate(const Case& c, const Settings& s) {
    return c.gate.tally.choices != 0 && established(c.gate.tally, s.minimum_reward_ppm);
}

std::string_view branch_status(const Branch& b, const Case& c) {
    if (b.complete) {
        return "complete";
    }
    if (!b.error.empty()) {
        return b.wall_limited ? "wall_time_limit" : "failed";
    }
    return c.status == "failed" || c.status == "wall_time_limit" ? "unstarted" : c.status;
}

Case run_case(const Settings& settings, std::uint32_t id, const fs::path& directory, bool verify,
              Clock::time_point deadline) {
    const auto path = directory / ("case-" + std::to_string(id));
    if (!verify) {
        fs::create_directory(path);
    }
    Case result{.status = "complete", .error = {}, .ancestor_crc = 0, .gate = {}, .stable = {},
                .baseline_work = {}, .branches = {}};
    try {
        check_deadline(deadline);
        auto spec = settings.spec;
        spec.seed = settings.seeds[id];
        const auto mapping = (spec.seed & 1U) == 0 ? Arm::left : Arm::right;
        PopulationCheckpoint ancestor{spec, detail::initialize_population(spec), {}, Treatment::static_policy, {}};
        try {
            artifact(path / "baseline.csv", verify, [&](auto& out) {
                out << trace_columns;
                advance(ancestor, settings.baseline_generations, mapping, out, deadline);
            });
        } catch (...) {
            result.baseline_work = ancestor.training;
            throw;
        }
        result.baseline_work = ancestor.training;
        roundtrip(path / "ancestor.state", ancestor, verify);
        result.ancestor_crc = detail::crc32(detail::encode_population(ancestor));
        check_deadline(deadline);
        result.gate = detail::evaluate_genome(ancestor.population.candidates.front().genome, spec,
                                             {gate_panel, spec.assessment_lifetimes, mapping}, result.baseline_work);
        if (!established(result.gate.tally, settings.minimum_reward_ppm)) {
            result.status = "non_established";
            return result;
        }
        if (settings.stable_lifetimes != 0) {
            check_deadline(deadline);
            result.stable = detail::evaluate_genome(ancestor.population.candidates.front().genome, spec,
                                                   {stable_panel, settings.stable_lifetimes, mapping},
                                                   result.baseline_work);
        }

        std::array<PopulationCheckpoint, treatments.size()> forks{};
        for (std::size_t i = 0; i < treatments.size(); ++i) {
            check_deadline(deadline);
            auto& branch = forks[i];
            branch = detail::fork_population(ancestor, treatments[i]);
            const auto leaf = path / names[i];
            if (!verify) {
                fs::create_directory(leaf);
            }
            roundtrip(leaf / "fork.state", branch, verify);
            auto& metrics = result.branches[i];
            const auto probe = detail::evaluate_population(branch.population, spec,
                {migration_panel, 1, {}, branch.treatment, false}, metrics.work);
            metrics.migration = probe.summary.trajectory;
            if (metrics.migration != result.branches.front().migration) {
                throw std::runtime_error("initial treatment changed the frozen trajectory");
            }
        }

        for (std::size_t i = 0; i < treatments.size(); ++i) {
            check_deadline(deadline);
            auto& branch = forks[i];
            auto& metrics = result.branches[i];
            const auto leaf = path / names[i];
            try {
                const auto midpoint = settings.baseline_generations +
                                      (spec.generations - settings.baseline_generations) / 2;
                artifact(leaf / "generations.csv", verify, [&](auto& out) {
                    out << trace_columns;
                    advance(branch, midpoint, {}, out, deadline);
                    roundtrip(leaf / "midpoint.state", branch, verify);
                    advance(branch, spec.generations, {}, out, deadline);
                });
                roundtrip(leaf / "final.state", branch, verify);
                const auto& champion = branch.population.candidates.front();
                metrics.winner = champion.id;
                const detail::Evaluation assessment{.panel = assessment_panel, .lifetimes = spec.assessment_lifetimes,
                    .treatment = branch.treatment, .profile_blocks = settings.stable_lifetimes != 0};
                check_deadline(deadline);
                metrics.intact = detail::evaluate_genome(champion.genome, spec, assessment, metrics.work);
                auto frozen = assessment;
                frozen.learn = false;
                check_deadline(deadline);
                metrics.frozen = detail::evaluate_genome(champion.genome, spec, frozen, metrics.work);
                if (settings.stable_lifetimes != 0) {
                    check_deadline(deadline);
                    metrics.stable = detail::evaluate_genome(champion.genome, spec,
                        {stable_panel, settings.stable_lifetimes, mapping, branch.treatment}, metrics.work);
                }
                if (metrics.frozen.changed_weights != 0 ||
                    (branch.treatment == Treatment::static_policy &&
                     (metrics.intact.trajectory != metrics.frozen.trajectory || metrics.intact.changed_weights != 0))) {
                    throw std::runtime_error("learning freeze invariant failed");
                }
                metrics.complete = true;
            } catch (const WallLimit& error) {
                metrics.wall_limited = true;
                metrics.error = error.what();
                result.status = "wall_time_limit";
            } catch (const std::exception& error) {
                if (verify) {
                    throw;
                }
                metrics.error = error.what();
                result.status = "failed";
            }
            metrics.work += difference(branch.training, ancestor.training);
            if (metrics.wall_limited) {
                break;
            }
        }
        if (result.status == "complete" &&
            (result.branches[2].intact.sign_trajectory != result.branches[3].intact.sign_trajectory ||
             result.branches[2].stable.sign_trajectory != result.branches[3].stable.sign_trajectory)) {
            throw std::runtime_error("paired reward branches consumed different assessment sign streams");
        }
        auto work = result.baseline_work;
        for (const auto& branch : result.branches) {
            work += branch.work;
        }
        if (result.status == "complete" && work != settings.per_case) {
            throw std::runtime_error("paired work differs from the case reservation");
        }
    } catch (const WallLimit& error) {
        result.status = "wall_time_limit";
        result.error = error.what();
    } catch (const std::exception& error) {
        if (verify) {
            throw;
        }
        result.status = "failed";
        result.error = error.what();
    }
    return result;
}

double improvement(const Tally& winner, const Tally& reference) {
    if (winner.choices == 0 || winner.choices != reference.choices) {
        throw std::logic_error("E03 contrast has unequal or empty horizons");
    }
    const auto better = static_cast<std::int64_t>(reference.suboptimal) - static_cast<std::int64_t>(winner.suboptimal);
    return static_cast<double>(better) / static_cast<double>(winner.choices);
}

void publish_pair_analysis(const fs::path& directory, const Settings& s, const std::vector<Case>& cases, bool verify) {
    const Case empty{};
    std::vector<detail::PilotPair> pairs;
    for (std::size_t i = 0; i < s.seeds.size(); ++i) {
        const auto& c = i < cases.size() ? cases[i] : empty;
        detail::PilotPair row{s.seeds[i], c.status, passed_gate(c, s), {}};
        if (c.status == "complete") {
            const auto& reward = c.branches[2];
            row.differences = std::array{improvement(reward.intact.tally, c.branches[3].intact.tally),
                                         improvement(reward.intact.tally, c.branches[0].intact.tally),
                                         improvement(reward.intact.tally, reward.frozen.tally),
                                         0.6 * improvement(reward.stable.tally, c.stable.tally)};
        }
        pairs.push_back(row);
    }
    artifact(directory / "paired_effects.csv", verify, [&](auto& out) { detail::write_paired_csv(out, pairs); });
    artifact(directory / "paired_analysis.md", verify, [&](auto& out) { detail::write_paired_report(out, pairs); });
    artifact(directory / "assessment_windows.csv", verify, [&](auto& out) {
        out << "case,treatment,status,early_choices,intact_early_suboptimal,frozen_early_suboptimal,"
               "late_choices,intact_late_suboptimal,frozen_late_suboptimal,stable_choices,stable_suboptimal,"
               "ancestor_stable_choices,ancestor_stable_suboptimal\n";
        for (std::size_t i = 0; i < s.seeds.size(); ++i) {
            const auto& c = i < cases.size() ? cases[i] : empty;
            for (std::size_t j = 0; j < treatments.size(); ++j) {
                const auto& b = c.branches[j];
                out << i << ',' << names[j] << ',' << branch_status(b, c) << ','
                    << b.intact.early.choices << ',' << b.intact.early.suboptimal << ',' << b.frozen.early.suboptimal
                    << ',' << b.intact.late.choices << ',' << b.intact.late.suboptimal << ',' << b.frozen.late.suboptimal
                    << ',' << b.stable.tally.choices << ',' << b.stable.tally.suboptimal << ','
                    << c.stable.tally.choices << ',' << c.stable.tally.suboptimal << '\n';
            }
        }
    });
}

PilotStatus publish(const fs::path& directory, const Settings& s, const std::vector<Case>& cases, bool verify) {
    PilotStatus status{.planned = s.seeds.size(), .budget_excluded = s.seeds.size() - cases.size()};
    SearchWork observed{};
    artifact(directory / "cases.csv", verify, [&](auto& out) {
        out << "case,seed,status,ancestor_crc,gate_choices,gate_suboptimal,env_steps,syn_ops,plastic_ops\n";
        for (std::size_t i = 0; i < s.seeds.size(); ++i) {
            const Case empty{};
            const auto& c = i < cases.size() ? cases[i] : empty;
            status.failed += c.status == "failed";
            status.wall_limited += c.status == "wall_time_limit";
            status.established += passed_gate(c, s);
            auto work = c.baseline_work;
            for (const auto& branch : c.branches) {
                status.complete_branches += branch.complete;
                work += branch.work;
            }
            observed += work;
            out << i << ',' << s.seeds[i] << ',' << c.status << ',' << c.ancestor_crc << ','
                << c.gate.tally.choices << ',' << c.gate.tally.suboptimal << ',' << work.env_steps << ','
                << work.syn_ops << ',' << work.plastic_ops << '\n';
        }
    });
    artifact(directory / "branches.csv", verify, [&](auto& out) {
        out << "case,treatment,status,migration,winner,choices,intact_suboptimal,frozen_suboptimal,"
               "intact_trajectory,frozen_trajectory,changed_weights,env_steps,syn_ops,plastic_ops,sign_draws,"
               "assessment_sign_trajectory\n";
        for (std::size_t i = 0; i < s.seeds.size(); ++i) {
            const Case empty{};
            const auto& c = i < cases.size() ? cases[i] : empty;
            for (std::size_t j = 0; j < treatments.size(); ++j) {
                const auto& b = c.branches[j];
                out << i << ',' << names[j] << ',' << branch_status(b, c) << ',' << b.migration << ',' << b.winner
                    << ',' << b.intact.tally.choices << ',' << b.intact.tally.suboptimal << ','
                    << b.frozen.tally.suboptimal << ',' << b.intact.trajectory << ',' << b.frozen.trajectory
                    << ',' << b.intact.changed_weights << ',' << b.work.env_steps << ',' << b.work.syn_ops
                    << ',' << b.work.plastic_ops << ',' << b.work.sham_draws << ',' << b.intact.sign_trajectory << '\n';
            }
        }
    });
    if (status.failed != 0 || status.wall_limited != 0) {
        artifact(directory / "diagnostics.txt", verify, [&](auto& out) {
            for (std::size_t i = 0; i < cases.size(); ++i) {
                const auto& c = cases[i];
                if (!c.error.empty()) {
                    out << i << " ancestor or pairing: " << c.error << '\n';
                }
                for (std::size_t j = 0; j < treatments.size(); ++j) {
                    if (!c.branches[j].error.empty()) {
                        out << i << ' ' << names[j] << ": " << c.branches[j].error << '\n';
                    }
                }
            }
        });
    }
    artifact(directory / "report.md", verify, [&](auto& out) {
        out << "# E03 T02 checkpoint and treatment readiness\n\n"
            << "Public development panel. Each established ancestor supplies one checkpoint for four treatment forks. "
               "The migration probe freezes learning and compares complete population trajectories. "
               "The assessment pairs the final training winner with its own frozen-from-start clone.\n\n"
            << "Planned ancestors " << status.planned << ", established " << status.established
            << ", failed " << status.failed << ", budget-excluded " << status.budget_excluded
            << ". Completed branches " << status.complete_branches << " / " << status.planned * treatments.size()
            << ".\n\n";
        if (s.wall_seconds) {
            out << "Evaluation wall limit " << *s.wall_seconds << " seconds. Cases stopped by the wall limit "
                << status.wall_limited << ".\n\n";
        }
        out << "| Work | Cap | Reserved | Recorded |\n|---|---:|---:|---:|\n"
            << "| Environment steps | " << s.caps.env_steps << " | " << s.per_case.env_steps * s.admitted
            << " | " << observed.env_steps << " |\n"
            << "| Synapse operations | " << s.caps.syn_ops << " | " << s.per_case.syn_ops * s.admitted
            << " | " << observed.syn_ops << " |\n"
            << "| Plastic updates | " << s.caps.plastic_ops << " | " << s.per_case.plastic_ops * s.admitted
            << " | " << observed.plastic_ops << " |\n\n"
            << "| Case | Treatment | Intact expected regret | Frozen expected regret | Changed lifetime weights |\n"
               "|---:|---|---:|---:|---:|\n";
        for (std::size_t i = 0; i < cases.size(); ++i) {
            for (std::size_t j = 0; j < treatments.size(); ++j) {
                const auto& b = cases[i].branches[j];
                if (b.complete) {
                    const auto regret = [](const Tally& t) {
                        return 0.6 * static_cast<double>(t.suboptimal) / static_cast<double>(t.choices);
                    };
                    out << "| " << i << " | " << names[j] << " | " << std::fixed << std::setprecision(4)
                        << regret(b.intact.tally) << " | " << regret(b.frozen.tally) << " | "
                        << b.intact.changed_weights << " |\n";
                }
            }
        }
    });
    if (s.stable_lifetimes != 0) {
        publish_pair_analysis(directory, s, cases, verify);
    }
    return status;
}

PilotStatus execute(const fs::path& directory, const std::string& manifest, std::uint32_t workers, bool verify) {
    detail::check_workers(workers);
    const auto config = settings(manifest);
    if (!verify) {
        detail::create_run_directory(directory);
    }
    register_run(directory, manifest, config, verify);
    const auto result = directory / (verify ? "results" : "results.pending");
    if (!verify) {
        fs::create_directory(result);
    } else if (fs::exists(result / "diagnostics.txt")) {
        throw std::runtime_error("E03 run contains recorded failures");
    }
    const auto deadline = !verify && config.wall_seconds
        ? Clock::now() + std::chrono::seconds{*config.wall_seconds} : Clock::time_point::max();
    const auto cases = detail::evaluate_ordered(config.admitted, workers, [&](auto id) {
        return run_case(config, id, result, verify, deadline);
    });
    const auto status = publish(result, config, cases, verify);
    if (!verify) {
        fs::rename(result, directory / "results");
    }
    return status;
}

} // namespace

void write_e03_plan(const fs::path& manifest, std::ostream& out) {
    const auto s = settings(detail::read_file(manifest, 16384));
    out << "# E03 plan\n\n"
        << "Planned ancestors " << s.seeds.size() << ", reserved " << s.admitted << ", planned branches "
        << s.seeds.size() * treatments.size() << ".\n\n"
        << "Fixed-context generations " << s.baseline_generations << ", continuation generations "
        << s.spec.generations - s.baseline_generations << ". Changing assessment lifetimes "
        << s.spec.assessment_lifetimes << ", stable assessment lifetimes " << s.stable_lifetimes << ".\n\n";
    if (s.wall_seconds) {
        out << "Evaluation wall limit " << *s.wall_seconds << " seconds.\n\n";
    }
    out << "| Work | Full plan | Cap | Reserved |\n|---|---:|---:|---:|\n"
        << "| Environment steps | " << s.per_case.env_steps * s.seeds.size() << " | " << s.caps.env_steps
        << " | " << s.per_case.env_steps * s.admitted << " |\n"
        << "| Synapse operations | " << s.per_case.syn_ops * s.seeds.size() << " | " << s.caps.syn_ops
        << " | " << s.per_case.syn_ops * s.admitted << " |\n"
        << "| Plastic updates | " << s.per_case.plastic_ops * s.seeds.size() << " | " << s.caps.plastic_ops
        << " | " << s.per_case.plastic_ops * s.admitted << " |\n";
}

PilotStatus run_e03(const fs::path& manifest, const fs::path& directory, std::uint32_t workers) {
    return execute(directory, detail::read_file(manifest, 16384), workers, false);
}

PilotStatus verify_e03(const fs::path& directory, std::uint32_t workers) {
    return execute(directory, detail::read_file(directory / "registration/manifest.toml", 16384), workers, true);
}

} // namespace nbl

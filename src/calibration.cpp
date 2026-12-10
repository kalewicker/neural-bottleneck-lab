#include "nbl/calibration.hpp"

#include "manifest.hpp"
#include "ordered_jobs.hpp"
#include "run_files.hpp"
#include "search.hpp"

#include <algorithm>
#include <chrono>
#include <iomanip>
#include <locale>
#include <optional>
#include <set>

namespace nbl {
namespace {

namespace fs = std::filesystem;
using detail::SearchSpec;
using detail::SearchTrace;
using detail::SearchWork;
using Clock = std::chrono::steady_clock;

struct Case {
    SearchSpec spec;
    SearchWork reservation;
};

struct Plan {
    std::vector<Case> cases;
    std::vector<std::uint32_t> hidden_sizes, populations;
    std::uint64_t env_cap{}, syn_cap{};
    std::uint32_t admitted{};
    SearchWork planned, reserved;
};

struct Outcome {
    std::optional<SearchTrace> trace;
    std::string error;
    std::chrono::nanoseconds elapsed{};
};

template<class UInt>
std::vector<UInt> axis(detail::Manifest& fields, const char* name, std::size_t limit) {
    auto values = fields.numbers<UInt>(name);
    const std::set distinct(values.begin(), values.end());
    if (values.empty() || values.size() > limit || distinct.size() != values.size()) {
        throw std::invalid_argument("empty, oversized or duplicate axis: " + std::string(name));
    }
    return values;
}

Plan make_plan(const std::string& text) {
    detail::Manifest fields(text);
    const auto seeds = axis<std::uint64_t>(fields, "seeds", 32);
    Plan plan{};
    plan.hidden_sizes = axis<std::uint32_t>(fields, "hidden_sizes", 8);
    plan.populations = axis<std::uint32_t>(fields, "population_sizes", 8);
    const auto generations = fields.number<std::uint32_t>("generations");
    const auto training = fields.number<std::uint32_t>("training_lifetimes");
    const auto assessment = fields.number<std::uint32_t>("assessment_lifetimes");
    const BanditShape bandit{fields.number<std::uint32_t>("blocks"), fields.number<std::uint32_t>("choices")};
    plan.env_cap = fields.number<std::uint64_t>("max_env_steps");
    plan.syn_cap = fields.number<std::uint64_t>("max_syn_ops");
    fields.finish();

    for (const auto seed : seeds) {
        for (const auto hidden : plan.hidden_sizes) {
            for (const auto population : plan.populations) {
                const SearchSpec spec{seed, hidden, population, generations, training, assessment, bandit};
                const auto work = detail::planned_work(spec);
                plan.planned += work;
                // Admission follows the registered prefix, including work on both assessed winners.
                if (plan.admitted == plan.cases.size() && work.env_steps <= plan.env_cap - plan.reserved.env_steps &&
                    work.syn_ops <= plan.syn_cap - plan.reserved.syn_ops) {
                    plan.reserved += work;
                    ++plan.admitted;
                }
                plan.cases.push_back({spec, work});
            }
        }
    }
    return plan;
}

template<class Write>
void write_file(const fs::path& file, Write write) {
    std::ofstream out;
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out.imbue(std::locale::classic());
    out.open(file, std::ios::binary);
    write(out);
    out.close();
}

void register_plan(const fs::path& directory, const std::string& manifest, const Plan& plan) {
    const auto staging = directory / "registration.pending";
    fs::create_directory(staging);
    write_file(staging / "manifest.toml", [&](auto& out) { out << manifest; });
    write_file(staging / "build-id.txt", [](auto& out) { out << NBL_BUILD_ID << '\n'; });
    write_file(staging / "plan.csv", [&](auto& out) {
        out << "case,seed,hidden,population,generations,training_lifetimes,assessment_lifetimes,"
               "blocks,choices,env_steps,syn_ops,neuron_ops,admission\n";
        for (std::size_t i = 0; i < plan.cases.size(); ++i) {
            const auto& [spec, work] = plan.cases[i];
            out << i << ',' << spec.seed << ',' << spec.hidden << ',' << spec.population << ','
                << spec.generations << ',' << spec.training_lifetimes << ',' << spec.assessment_lifetimes << ','
                << spec.bandit.blocks << ',' << spec.bandit.choices << ',' << work.env_steps << ',' << work.syn_ops
                << ',' << work.neuron_ops << ',' << (i < plan.admitted ? "reserved" : "budget_excluded") << '\n';
        }
    });
    fs::rename(staging, directory / "registration");
}

void write_cases(std::ostream& out, const Plan& plan, const std::vector<Outcome>& outcomes) {
    out << "case,status,training_env,training_syn,training_neuron,assessment_env,assessment_syn,assessment_neuron,"
           "initial_choices,initial_suboptimal,initial_rewards,initial_trajectory,"
           "final_choices,final_suboptimal,final_rewards,final_trajectory\n";
    for (std::size_t i = 0; i < plan.cases.size(); ++i) {
        out << i << ',';
        if (i >= outcomes.size() || !outcomes[i].trace) {
            out << (i >= outcomes.size() ? "budget_excluded" : "failed") << ",,,,,,,,,,,,,,\n";
            continue;
        }
        const auto& r = *outcomes[i].trace;
        out << "complete," << r.training.env_steps << ',' << r.training.syn_ops << ',' << r.training.neuron_ops << ','
            << r.assessment.env_steps << ',' << r.assessment.syn_ops << ',' << r.assessment.neuron_ops << ','
            << r.initial.choices << ',' << r.initial.suboptimal << ',' << r.initial.rewards << ','
            << r.initial_trajectory << ',' << r.final.choices << ',' << r.final.suboptimal << ','
            << r.final.rewards << ',' << r.final_trajectory << '\n';
    }
}

void write_generations(std::ostream& out, const std::vector<Outcome>& outcomes) {
    out << "case,generation,evaluated,training_panel,winner,winner_parent,winner_rewards,population_rewards,"
           "mutation_proposals,clipped,noops,trajectory\n";
    for (std::size_t i = 0; i < outcomes.size(); ++i) {
        if (!outcomes[i].trace) {
            continue;
        }
        for (const auto& g : outcomes[i].trace->generations) {
            out << i << ',' << g.index << ',' << g.evaluated << ',' << g.panel << ',' << g.winner << ','
                << g.winner_parent << ',' << g.winner_rewards << ',' << g.total_rewards << ',' << g.mutations
                << ',' << g.clipped << ',' << g.noops << ',' << g.trajectory << '\n';
        }
    }
}

double regret(std::uint64_t bad, std::uint64_t choices) {
    return 0.6 * static_cast<double>(bad) / static_cast<double>(choices);
}

void write_report(std::ostream& out, const Plan& plan, const std::vector<Outcome>& outcomes, CalibrationStatus status) {
    SearchWork observed{};
    for (const auto& outcome : outcomes) {
        if (outcome.trace) {
            observed += outcome.trace->training;
            observed += outcome.trace->assessment;
        }
    }
    out << "# E02 T02 evolutionary search calibration\n\n"
        << "Asexual search over fixed sparse recurrent topologies. Genomes receive a fresh shared training panel "
           "each generation. The first and last training winners are evaluated after selection on the same public "
           "assessment panel. This calibration measures throughput and search behavior on the registered setting.\n\n"
        << "## Coverage and work\n\n"
        << "Planned " << plan.cases.size() << " cases, completed " << status.complete << ", failed " << status.failed
        << ", budget-excluded " << status.budget_excluded << ".\n\n"
        << "| Work | Planned | Cap | Reserved | Measured in completed cases |\n"
        << "|---|---:|---:|---:|---:|\n"
        << "| Environment steps | " << plan.planned.env_steps << " | " << plan.env_cap << " | "
        << plan.reserved.env_steps << " | " << observed.env_steps << " |\n"
        << "| Synapse operations | " << plan.planned.syn_ops << " | " << plan.syn_cap << " | "
        << plan.reserved.syn_ops << " | " << observed.syn_ops << " |\n"
        << "| Neuron operations | " << plan.planned.neuron_ops << " | — | "
        << plan.reserved.neuron_ops << " | " << observed.neuron_ops << " |\n\n"
        << "## Paired assessment\n\n"
        << "Expected regret is 0.6 per inferior-arm choice. Winners are chosen by sampled training reward. "
           "Lower assessment regret means more choices of the better arm. Timings are in timing.csv.\n\n"
        << "| Hidden units | Population | Completed / planned | Initial regret | Final regret | Improved |\n"
        << "|---|---|---:|---:|---:|---:|\n";
    for (const auto hidden : plan.hidden_sizes) {
        for (const auto population : plan.populations) {
            std::size_t planned = 0, complete = 0, improved = 0;
            std::uint64_t initial_bad = 0, final_bad = 0, choices = 0;
            for (std::size_t i = 0; i < plan.cases.size(); ++i) {
                const auto& spec = plan.cases[i].spec;
                if (spec.hidden != hidden || spec.population != population) {
                    continue;
                }
                ++planned;
                if (i < outcomes.size() && outcomes[i].trace) {
                    const auto& trace = *outcomes[i].trace;
                    ++complete;
                    improved += trace.final.suboptimal < trace.initial.suboptimal;
                    initial_bad += trace.initial.suboptimal;
                    final_bad += trace.final.suboptimal;
                    choices += trace.initial.choices;
                }
            }
            out << "| " << hidden << " | " << population << " | " << complete << " / " << planned << " | ";
            if (complete > 0) {
                out << std::fixed << std::setprecision(4) << regret(initial_bad, choices) << " | "
                    << regret(final_bad, choices) << " | " << improved;
            } else {
                out << "— | — | —";
            }
            out << " |\n";
        }
    }
}

CalibrationStatus publish(const fs::path& directory, const Plan& plan, const std::vector<Outcome>& outcomes,
                          std::uint32_t workers, std::chrono::nanoseconds elapsed) {
    const auto staging = directory / "results.pending";
    fs::create_directory(staging);
    const auto complete = static_cast<std::size_t>(std::ranges::count_if(outcomes, [](const Outcome& result) {
        return result.trace.has_value();
    }));
    const CalibrationStatus status{complete, outcomes.size() - complete, plan.cases.size() - outcomes.size()};
    write_file(staging / "cases.csv", [&](auto& out) { write_cases(out, plan, outcomes); });
    write_file(staging / "generations.csv", [&](auto& out) { write_generations(out, outcomes); });
    write_file(staging / "timing.csv", [&](auto& out) {
        out << "scope,case,workers,wall_ns\ncampaign,," << workers << ',' << elapsed.count() << '\n';
        for (std::size_t i = 0; i < outcomes.size(); ++i) {
            out << "case," << i << ",," << outcomes[i].elapsed.count() << '\n';
        }
    });
    if (status.failed > 0) {
        write_file(staging / "diagnostics.txt", [&](auto& out) {
            for (std::size_t i = 0; i < outcomes.size(); ++i) {
                if (!outcomes[i].trace) {
                    out << "case " << i << ": " << outcomes[i].error << '\n';
                }
            }
        });
    }
    write_file(staging / "report.md", [&](auto& out) { write_report(out, plan, outcomes, status); });
    fs::rename(staging, directory / "results");
    return status;
}

} // namespace

CalibrationStatus run_calibration(const fs::path& manifest_path, const fs::path& directory, std::uint32_t workers) {
    detail::check_workers(workers);
    const auto manifest = detail::read_file(manifest_path, 16384);
    const auto plan = make_plan(manifest);
    detail::create_run_directory(directory);
    register_plan(directory, manifest, plan);

    const auto begin = Clock::now();
    const auto outcomes = detail::evaluate_ordered(plan.admitted, workers, [&](auto i) {
        Outcome outcome;
        const auto started = Clock::now();
        try {
            outcome.trace = detail::search(plan.cases[i].spec);
        } catch (const std::exception& error) {
            outcome.error = error.what();
        }
        outcome.elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - started);
        return outcome;
    });
    const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - begin);
    return publish(directory, plan, outcomes, workers, elapsed);
}

} // namespace nbl

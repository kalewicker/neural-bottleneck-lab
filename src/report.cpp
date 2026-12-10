#include "nbl/campaign.hpp"

#include <iomanip>
#include <ostream>
#include <string_view>

namespace nbl {
namespace {

constexpr std::array<std::string_view, 5> window_names{"overall", "first", "early", "late", "switch_late"};

auto windows(const Rollout& r) {
    return std::array{&r.overall, &r.first, &r.early, &r.late, &r.switch_late};
}

void add(Tally& a, const Tally& b) {
    a.choices += b.choices;
    a.suboptimal += b.suboptimal;
    a.rewards += b.rewards;
}

void add(Work& a, const Work& b) {
    a.env_steps += b.env_steps;
    a.syn_ops += b.syn_ops;
    a.neuron_ops += b.neuron_ops;
    a.plastic_ops += b.plastic_ops;
    a.tabular_updates += b.tabular_updates;
    a.probe_steps += b.probe_steps;
}

struct ProbeSummary {
    std::array<std::uint64_t, probe_names.size()> aligned{};
    std::uint64_t restored_exact{};
    std::uint64_t reset_left{};
};

struct Summary {
    std::array<std::array<Tally, window_names.size()>, rollout_names.size()> policy{};
    std::array<ProbeSummary, solver_names.size()> probes{};
    Work work{};
    bool frozen_matches_constant{true};
};

Summary summarize(const Run& run) {
    Summary summary{};
    for (const auto& case_result : run.lifetimes) {
        for (std::size_t i = 0; i < case_result.rollouts.size(); ++i) {
            const auto tallies = windows(case_result.rollouts[i]);
            for (std::size_t j = 0; j < tallies.size(); ++j) {
                add(summary.policy[i][j], *tallies[j]);
            }
        }
        const auto constant = windows(case_result.rollouts.front());
        const auto frozen = windows(case_result.rollouts.back());
        for (std::size_t i = 0; i < constant.size(); ++i) {
            summary.frozen_matches_constant &= *constant[i] == *frozen[i];
        }
        for (std::size_t i = 0; i < case_result.transplants.size(); ++i) {
            const auto& t = case_result.transplants[i];
            for (std::size_t j = 0; j < t.first_choice.size(); ++j) {
                summary.probes[i].aligned[j] += (t.first_choice[j] == std::array<std::uint32_t, 2>{0, 1});
            }
            summary.probes[i].restored_exact += (t.restore_exact == std::array<std::uint32_t, 2>{1, 1});
            summary.probes[i].reset_left +=
                (t.first_choice[static_cast<std::size_t>(Probe::reset)] == std::array<std::uint32_t, 2>{0, 0});
        }
        add(summary.work, case_result.work);
    }
    return summary;
}

std::string_view status(const Run& run) {
    if (run.lifetimes.size() == run.config.lifetimes) {
        return "complete";
    }
    if (run.lifetimes.size() == run.config.affordable_lifetimes()) {
        return "budget_exhausted";
    }
    return "pending";
}

Probe mechanism(const ProbeSummary& summary, std::uint64_t count) {
    if (count == 0 || summary.restored_exact != count || summary.reset_left != count) {
        return Probe::count;
    }
    const auto weight = summary.aligned[static_cast<std::size_t>(Probe::weights)];
    const auto activity = summary.aligned[static_cast<std::size_t>(Probe::activations)];
    if (4 * weight >= 3 * count && 20 * activity <= count) {
        return Probe::weights;
    }
    if (4 * activity >= 3 * count && 20 * weight <= count) {
        return Probe::activations;
    }
    return Probe::count;
}

bool passes(const Run& run, const Summary& summary) {
    const auto count = run.lifetimes.size();
    if (status(run) != "complete" || !summary.frozen_matches_constant ||
        mechanism(summary.probes[0], count) != Probe::activations ||
        mechanism(summary.probes[1], count) != Probe::weights) {
        return false;
    }
    const auto& constant = summary.policy[0][3];
    for (const auto i : {1U, 2U, 3U}) {
        const auto& policy = summary.policy[i][3];
        // At least 0.09 expected regret per choice, equivalent to 15 percentage points.
        if (20 * constant.suboptimal < 20 * policy.suboptimal + 3 * constant.choices) {
            return false;
        }
    }
    return true;
}

void rate(std::ostream& out, std::uint64_t numerator, std::uint64_t denominator, double scale = 1.0) {
    if (denominator) {
        out << std::fixed << std::setprecision(4)
            << scale * static_cast<double>(numerator) / static_cast<double>(denominator);
    } else {
        out << "—";
    }
}

template<class Visit>
void work_fields(const Work& work, Visit visit) {
    visit("env_steps", work.env_steps);
    visit("syn_ops", work.syn_ops);
    visit("neuron_ops", work.neuron_ops);
    visit("plastic_ops", work.plastic_ops);
    visit("tabular_updates", work.tabular_updates);
    visit("probe_steps", work.probe_steps);
}

} // namespace

void write_status(std::ostream& out, const Run& run) {
    out << status(run) << " " << run.lifetimes.size() << "/" << run.config.lifetimes
        << " paired lifetimes committed\n";
}

bool fixture_passes(const Run& run) { return passes(run, summarize(run)); }

void write_report(std::ostream& out, const Run& run) {
    const auto summary = summarize(run);
    const auto completed = run.lifetimes.size();
    out << "# E00/E01 T02 adaptation fixture\n\n"
        << "Public panel with authored controls. Block mappings are independent draws. "
           "Potential rewards are shared by logical choice and arm.\n\n";
    write_status(out, run);
    out << "\nSeed " << run.config.seed << ", " << run.config.bandit.blocks << " blocks of "
        << run.config.bandit.choices << " choices per lifetime and " << run.config.donor_choices
        << " choices per donor. Environment budget " << run.config.max_env_steps << ".\n\n"
        << "Planned lifetimes " << run.config.lifetimes << ", committed " << completed
        << ", without a committed outcome " << run.config.lifetimes - completed
        << ", beyond the budget " << run.config.lifetimes - run.config.affordable_lifetimes() << ".\n\n";
    out << "Fixture gate **";
    if (status(run) == "complete") {
        out << (passes(run, summary) ? "PASS" : "FAIL");
    } else {
        out << "INCOMPLETE";
    }
    out << "**\n\n"
        << "## Expected regret\n\n"
        << "Regret per choice is 0.6 for the inferior arm and 0 for the better arm. "
           "The first and last quarters of each block define early and late. "
           "Switch-late uses blocks whose mapping differs from the preceding block.\n\n"
        << "| Policy | First | Early | Late | Switch-late | All | Observed reward |\n"
        << "|---|---:|---:|---:|---:|---:|---:|\n";
    for (std::size_t i = 0; i < rollout_names.size(); ++i) {
        out << "| " << rollout_names[i] << " |";
        const auto& policy = summary.policy[i];
        for (const auto j : {1U, 2U, 3U, 4U, 0U}) {
            out << ' ';
            rate(out, policy[j].suboptimal, policy[j].choices, 0.6);
            out << " |";
        }
        out << ' ';
        rate(out, policy[0].rewards, policy[0].choices);
        out << " |\n";
    }
    out << "\n## Opposite-mapping donor assay\n\n"
        << "Cells count donor pairs where both first choices matched their respective donor's mapping. "
           "All readouts use the same neutral observation before feedback. "
           "Exact restoration also compares the motor output bits.\n\n"
        << "| Solver | Intact | Reset | Weights only | Activations only | Restored | Exact restoration "
           "| Pairs | State carrying mapping information |\n"
        << "|---|---:|---:|---:|---:|---:|---:|---:|---|\n";
    for (std::size_t i = 0; i < solver_names.size(); ++i) {
        out << "| " << solver_names[i] << " |";
        const auto& probe_summary = summary.probes[i];
        for (const auto matched : probe_summary.aligned) {
            out << ' ' << matched << " |";
        }
        const auto channel = mechanism(probe_summary, completed);
        out << ' ' << probe_summary.restored_exact << " | " << completed << " | ";
        if (channel == Probe::weights) {
            out << "lifetime weights";
        } else if (channel == Probe::activations) {
            out << "recurrent activations";
        } else {
            out << "undetermined";
        }
        out << " |\n";
    }
    out << "\nThe gate requires at least 75% donor-pair alignment in the expected state channel, "
           "at most 5% in the other channel, exact restoration and left ties in every reset control. "
           "The tabular and two intact neural policies each need at least 0.09 lower late regret "
           "than the constant policy. The frozen synaptic policy must match the constant tallies.\n\n"
        << "## Logical work\n\n";
    work_fields(summary.work, [&](const char* name, auto value) { out << "- `" << name << "` " << value << '\n'; });
    if (run.parent_crc) {
        out << "\nFork parent checkpoint payload CRC-32 " << *run.parent_crc << ".\n";
    }
}

void write_metrics(std::ostream& out, const Run& run) {
    out << "lifetime,record,policy,window,metric,value\n";
    for (std::size_t lifetime = 0; lifetime < run.lifetimes.size(); ++lifetime) {
        const auto write = [&](auto kind, auto policy, auto window, auto metric, auto value) {
            out << lifetime << ',' << kind << ',' << policy << ',' << window << ',' << metric << ',' << value << '\n';
        };
        const auto& result = run.lifetimes[lifetime];
        for (std::size_t i = 0; i < result.rollouts.size(); ++i) {
            const auto tallies = windows(result.rollouts[i]);
            for (std::size_t j = 0; j < tallies.size(); ++j) {
                const auto& tally = *tallies[j];
                write("rollout", rollout_names[i], window_names[j], "choices", tally.choices);
                write("rollout", rollout_names[i], window_names[j], "suboptimal", tally.suboptimal);
                write("rollout", rollout_names[i], window_names[j], "rewards", tally.rewards);
            }
            write("rollout", rollout_names[i], "overall", "trajectory", result.rollouts[i].trajectory);
        }
        for (std::size_t i = 0; i < result.transplants.size(); ++i) {
            const auto& t = result.transplants[i];
            for (std::size_t j = 0; j < t.first_choice.size(); ++j) {
                write("probe", solver_names[i], probe_names[j], "left_donor_choice", t.first_choice[j][0]);
                write("probe", solver_names[i], probe_names[j], "right_donor_choice", t.first_choice[j][1]);
            }
            write("probe", solver_names[i], "restored", "left_exact", t.restore_exact[0]);
            write("probe", solver_names[i], "restored", "right_exact", t.restore_exact[1]);
            write("donor", solver_names[i], "left", "trajectory", t.donor_trajectory[0]);
            write("donor", solver_names[i], "right", "trajectory", t.donor_trajectory[1]);
        }
        work_fields(result.work, [&](const char* name, auto value) { write("work", "all", "total", name, value); });
    }
}

} // namespace nbl

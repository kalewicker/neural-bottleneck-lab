#include "nbl/calibration.hpp"
#include "nbl/campaign.hpp"
#include "nbl/pilot.hpp"
#include "nbl/rate.hpp"
#include "pilot_analysis.hpp"
#include "reset_detector.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

#include <sys/wait.h>
#include <unistd.h>

namespace {

namespace fs = std::filesystem;
using namespace nbl;

void require(bool condition, const char* reason) {
    if (!condition) {
        throw std::runtime_error(reason);
    }
}

template<class Fn>
void reject(Fn operation, const char* reason) {
    try {
        operation();
    } catch (const std::exception&) {
        return;
    }
    throw std::runtime_error(reason);
}

void reset_detector_contract() {
    detail::ResetDetector detector;
    using detail::ResetSignal;
    require(detector.observe(Arm::left, false) == ResetSignal::none &&
            detector.observe(Arm::right, false) == ResetSignal::none, "unlocked detector signaled at zero");
    for (int i = 0; i < 3; ++i) {
        require(detector.observe(Arm::left, true) == ResetSignal::none, "initial evidence lock reset plastic state");
    }
    require(detector.observe(Arm::right, false) == ResetSignal::none, "repeated strong evidence triggered a reset");
    for (int i = 0; i < 2; ++i) {
        require(detector.observe(Arm::left, false) == ResetSignal::none, "detector signaled before evidence fell to zero");
    }
    require(detector.observe(Arm::right, true) == ResetSignal::uncertainty, "detector missed the first return to zero");
    require(detector.observe(Arm::right, false) == ResetSignal::none &&
            detector.observe(Arm::left, false) == ResetSignal::none, "detector signaled repeatedly within one excursion");
    for (int i = 0; i < 2; ++i) {
        require(detector.observe(Arm::right, true) == ResetSignal::none, "detector called a reversal before the threshold");
    }
    require(detector.observe(Arm::right, true) == ResetSignal::reversal, "opposing evidence did not confirm reversal");
    for (int excursion = 0; excursion < 2; ++excursion) {
        require(detector.observe(Arm::right, false) == ResetSignal::none &&
                detector.observe(Arm::right, false) == ResetSignal::none &&
                detector.observe(Arm::left, true) == ResetSignal::uncertainty,
                "reaching a threshold failed to rearm the detector");
        for (int i = 0; i < 3; ++i) {
            require(detector.observe(Arm::left, false) == ResetSignal::none,
                    "return to the accepted threshold triggered a reversal");
        }
    }
}

class Scratch {
public:
    Scratch() {
        auto pattern = (fs::temp_directory_path() / "nbl-fixtures-XXXXXX").string();
        if (!::mkdtemp(pattern.data())) {
            throw std::runtime_error("could not allocate fixture directory");
        }
        path = pattern;
    }
    ~Scratch() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
    fs::path path;
};

void bandit_contract() {
    std::uint64_t switches = 0;
    std::array<std::uint64_t, 2> chosen{}, rewards{};
    for (std::uint32_t i = 0; i < 64; ++i) {
        Bandit left({1234, 1, i}, {8, 24});
        Bandit right({1234, 1, i}, {8, 24});
        require(left.observation() == neutral_observation, "reset leaked the mapping");
        auto previous = left.best_arm();
        for (std::uint32_t j = 0; j < 192; ++j) {
            const auto best = left.best_arm();
            require(best == right.best_arm(), "actions changed the hidden mapping");
            if (j % 24 == 0) {
                switches += static_cast<std::uint64_t>(best != previous);
                previous = best;
            } else {
                require(best == previous, "mapping changed within a block");
            }
            const auto r = left.step(Arm::left);
            const auto r2 = right.step(j % 2 == 0 ? Arm::right : Arm::left);
            if (j % 2 == 1) {
                require(r == r2 && left.observation() == right.observation(),
                        "paired reward changed after different prior actions");
            }
            auto observed = neutral_observation;
            observed[r ? 2 : 1] = 1.0F;
            require(left.observation() == observed, "observation changed at an unannounced boundary");
            const auto arm_status = static_cast<std::size_t>(best == Arm::left);
            ++chosen[arm_status];
            rewards[arm_status] += static_cast<std::uint64_t>(r);
        }
        require(left.done() && right.done(), "wrong lifetime length");
        reject([&] { left.step(Arm::left); }, "step after terminal succeeded");
    }
    require(switches > 180 && switches < 268, "mapping switch frequency outside fixture bounds");
    require(100 * rewards[0] > 17 * chosen[0] && 100 * rewards[0] < 23 * chosen[0] &&
            100 * rewards[1] > 77 * chosen[1] && 100 * rewards[1] < 83 * chosen[1],
            "reward frequencies outside fixture bounds");
}

void rate_contract() {
    const Unit linear{0.0F, 1.0F, Activation::linear};
    const Genome fixed{1, {linear, linear}, {{3, 1, 1, 0.5F}, {1, 0, 1, 1.0F}, {2, 1, 2, 1.0F}}, {1, 2}};
    RateNetwork net(fixed);
    reject([&] { net.feedback(true); }, "feedback before action succeeded");
    require(net.act(std::array{0.5F}) == Arm::left && net.output() == std::array{0.5F, 0.0F},
            "synchronous edge ordering incorrect");
    reject([&] { net.act(std::array{0.0F}); }, "action before feedback succeeded");
    net.feedback(true);
    require(net.act(std::array{0.0F}) == Arm::right && net.output() == std::array{0.25F, 0.5F},
            "recurrent update did not use the old state");
    reject([&] { net.scale_recurrence(0.5F); }, "recurrence scaled before feedback");
    net.feedback(false);
    const auto input = net.activations().front();
    net.scale_recurrence(0.5F);
    require(net.output() == std::array{0.125F, 0.25F} && net.activations().front() == input,
            "recurrence scaling changed inputs or used the wrong gain");
    reject([&] { net.scale_recurrence(1.1F); }, "out-of-range recurrence gain succeeded");
    net.reset_lifetime();
    require(net.output() == std::array{0.0F, 0.0F}, "lifetime reset retained activations");
    reject([&] { net.act_without_synapse(std::array{0.5F}, 3); }, "invalid omitted synapse succeeded");
    net.act_without_synapse(std::array{0.5F}, 0);
    require(net.output() == std::array{0.0F, 0.0F} && net.weights().front() == 1.0F,
            "omission retained the forward contribution or modified the weight");
    net.feedback(false);
    net.act(std::array{0.5F});
    require(net.output() == std::array{0.5F, 0.0F}, "synapse did not return on the next forward pass");
    net.feedback(false);

    const Rule plastic{.eta = 0.05F, .trace_decay = 0.5F, .weight_decay = 0.1F, .pre = 1.0F, .offset = 0.0F};
    RateNetwork learner({1, {linear, linear}, {{0, 0, 1, 0.0F, plastic}}, {1, 2}, 0.25F});
    require(learner.act(std::array{1.0F}) == Arm::left && learner.weights()[0] == 0.0F,
            "reward update ran before action");
    learner.feedback(true);
    const auto first = learner.weights()[0];
    require(std::abs(first - 0.05 * std::tanh(0.5)) < 1e-7, "update used the wrong reward baseline");
    learner.act(std::array{0.0F});
    learner.feedback(false, false);
    require(learner.weights()[0] == first, "frozen update changed the weight");
    learner.act(std::array{0.0F});
    learner.feedback(false);
    require(std::abs(learner.weights()[0] - (0.9 * first + 0.05 * std::tanh(-0.625) * 0.5)) < 1e-7,
            "trace, previous baseline or frozen-state semantics incorrect");
    learner.act(std::array{1.0F});
    reject([&] { learner.reset_plastic_state(); }, "plastic reset before feedback succeeded");
    learner.feedback(false, false);
    const auto carried_output = learner.output();
    learner.reset_plastic_state();
    require(learner.output() == carried_output && learner.weights()[0] == 0.0F,
            "plastic reset changed activations or retained learned weights");
    learner.act(std::array{0.0F});
    learner.feedback(true);
    require(learner.weights()[0] == 0.0F, "plastic reset retained the eligibility trace");
    learner.reset_lifetime();
    require(learner.weights()[0] == 0.0F, "lifetime reset retained learned weights");
    Genome invalid = fixed;
    invalid.synapses.back().id = invalid.synapses.front().id;
    reject([&] { RateNetwork bad(invalid); }, "duplicate edge ID accepted");
}

std::string read_artifact(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    require(in.good(), "cannot open fixture artifact");
    std::ostringstream bytes;
    bytes << in.rdbuf();
    return bytes.str();
}

std::string checkpoint(const fs::path& dir) { return read_artifact(dir / "checkpoint.state"); }

std::string report(const Run& run) {
    std::ostringstream out;
    write_report(out, run);
    return out.str();
}

std::string metrics(const Run& run) {
    std::ostringstream out;
    write_metrics(out, run);
    return out.str();
}

void interrupt_before_publish(const fs::path& dir) {
    const auto child = ::fork();
    require(child >= 0, "could not fork fixture worker");
    if (child == 0) {
        try {
            RunOptions options;
            options.workers = 2;
            options.before_publish = [] { std::_Exit(86); };
            resume(dir, options);
        } catch (...) {
            std::_Exit(87);
        }
        std::_Exit(88);
    }
    int status{};
    require(::waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 86,
            "worker did not reach the commit boundary");
    require(std::ranges::any_of(fs::directory_iterator(dir), [](const auto& entry) {
        return entry.path().filename().string().starts_with("checkpoint.pending-");
    }), "no uncommitted staged state after termination");
}

void replay_contract(const FixtureConfig& config, const fs::path& scratch) {
    const auto serial_dir = scratch / "serial";
    const auto serial = start(serial_dir, config);
    require(serial.lifetimes.size() == config.lifetimes && fixture_passes(serial),
            "authored T02 controls did not pass");
    const auto parallel_dir = scratch / "parallel";
    const auto parallel = start(parallel_dir, config, {.workers = 4, .stop_after = {}});
    require(checkpoint(serial_dir) == checkpoint(parallel_dir) && parallel == serial,
            "worker count altered the committed result");
    verify_replay(read_run(parallel_dir), 3);

    const auto interrupted_dir = scratch / "interrupted";
    const auto prefix = start(interrupted_dir, config, {.workers = 3, .stop_after = config.batch_lifetimes});
    const auto committed = checkpoint(interrupted_dir);
    interrupt_before_publish(interrupted_dir);
    require(committed == checkpoint(interrupted_dir) && read_run(interrupted_dir) == prefix,
            "an uncommitted batch became visible");
    const auto branch_dir = scratch / "branch";
    const auto branch = fork_run(interrupted_dir, branch_dir);
    require(branch.parent_crc && branch.lifetimes == prefix.lifetimes && checkpoint(interrupted_dir) == committed,
            "fork altered its ancestor or initial outcomes");
    const auto branch_end = resume(branch_dir, {.workers = 2, .stop_after = {}});
    require(branch_end.lifetimes == serial.lifetimes, "fork did not replay the uninterrupted outcome");
    const auto resumed = resume(interrupted_dir, {.workers = 5, .stop_after = {}});
    require(committed != checkpoint(interrupted_dir) && checkpoint(interrupted_dir) == checkpoint(serial_dir) &&
            report(resumed) == report(serial) && metrics(resumed) == metrics(serial),
            "resume changed replay, report or work");
    require(resume(interrupted_dir) == resumed, "resuming a completed panel created more work");
    reject([&] { start(serial_dir, config); }, "starting over an existing run succeeded");

    auto capped = config;
    capped.max_env_steps = (config.batch_lifetimes + 2U) * config.env_steps_per_case() - 1U;
    const auto cap_dir = scratch / "capped";
    const auto expected_cap_dir = scratch / "expected-capped";
    start(expected_cap_dir, capped);
    start(cap_dir, capped, {.workers = 1, .stop_after = config.batch_lifetimes});
    const auto cap_prefix = checkpoint(cap_dir);
    interrupt_before_publish(cap_dir);
    require(checkpoint(cap_dir) == cap_prefix, "interrupted budget-boundary batch became visible");
    const auto cap_end = resume(cap_dir, {.workers = 2, .stop_after = {}});
    require(cap_end.lifetimes.size() == config.batch_lifetimes + 1U && !fixture_passes(cap_end) &&
            checkpoint(cap_dir) == checkpoint(expected_cap_dir),
            "budget did not reserve the complete paired lifetime deterministically");
    require(report(cap_end).find("budget_exhausted") != std::string::npos,
            "report lost the budget-exhausted status");

    capped.max_env_steps = 0;
    const auto no_budget = start(scratch / "no-budget", capped);
    require(no_budget.lifetimes.empty() && !fixture_passes(no_budget), "zero budget evaluated a lifetime");

    auto damaged = checkpoint(branch_dir);
    damaged[2] ^= 1;
    std::ofstream(branch_dir / "checkpoint.state", std::ios::binary) << damaged;
    reject([&] { read_run(branch_dir); }, "corrupt checkpoint loaded");
}

void calibration_contract(const fs::path& scratch) {
    const auto manifest = scratch / "calibration.toml";
    const auto write_manifest = [&](unsigned assessment, unsigned env_cap, unsigned syn_cap) {
        std::ofstream out(manifest);
        out.exceptions(std::ios::failbit | std::ios::badbit);
        out << "seeds = [11, 22]\nhidden_sizes = [8, 16]\npopulation_sizes = [4, 8]\n"
            << "generations = 3\ntraining_lifetimes = 1\nblocks = 2\nchoices = 8\n"
            << "assessment_lifetimes = " << assessment << "\nmax_env_steps = " << env_cap
            << "\nmax_syn_ops = " << syn_cap << '\n';
        out.close();
    };
    write_manifest(2, 2816, 183040);
    const auto serial = scratch / "serial";
    const auto parallel = scratch / "parallel";
    for (const auto& [directory, workers] : {std::pair{serial, 1U}, std::pair{parallel, 4U}}) {
        const auto status = run_calibration(manifest, directory, workers);
        require(status.complete == 8 && status.failed == 0 && status.budget_excluded == 0,
                "declared calibration panel failed to complete");
    }
    for (const auto* file : {"registration/manifest.toml", "registration/plan.csv", "results/cases.csv",
                             "results/generations.csv", "results/report.md"}) {
        require(read_artifact(serial / file) == read_artifact(parallel / file),
                "worker count changed calibration results");
    }
    const auto generations = read_artifact(serial / "results/generations.csv");
    require(std::ranges::count(generations, '\n') == 25, "calibration lost generation results");
    reject([&] { run_calibration(manifest, serial, 1); }, "calibration overwrote its registration");

    write_manifest(1, 2816, 183040);
    const auto different_assessment = scratch / "assessment";
    require(run_calibration(manifest, different_assessment, 2).complete == 8, "shortened assessment failed");
    require(read_artifact(different_assessment / "results/generations.csv") == generations &&
            read_artifact(different_assessment / "results/cases.csv") != read_artifact(serial / "results/cases.csv"),
            "assessment changes altered training or left assessment unchanged");

    write_manifest(2, 256, 183040);
    const auto env_cap = run_calibration(manifest, scratch / "env-cap", 2);
    require(env_cap.complete == 1 && env_cap.failed == 0 && env_cap.budget_excluded == 7,
            "environment cap did not reserve the whole registered case");
    write_manifest(2, 2816, 10239);
    const auto syn_cap = run_calibration(manifest, scratch / "syn-cap", 2);
    require(syn_cap.complete == 0 && syn_cap.failed == 0 && syn_cap.budget_excluded == 8,
            "synapse cap did not charge assessment or stop the registered prefix");
}

void e03_contract(const fs::path& manifest, const fs::path& scratch) {
    const auto run = scratch / "e03";
    const auto status = run_e03(manifest, run, 4);
    require(status.planned == 4 && status.established > 0 && status.failed == 0 &&
            status.budget_excluded == 0 && status.complete_branches == 4 * status.established,
            "E03 lost established treatment forks or retained a failed case");
    const auto replay = verify_e03(run, 1);
    require(replay.complete_branches == status.complete_branches &&
            replay.established == status.established, "E03 serial replay changed outcomes");
    reject([&] { run_e03(manifest, run, 2); }, "E03 overwrote an existing run");

    const auto original = read_artifact(manifest);
    const auto changed = [&](std::string_view from, std::string_view to) {
        auto text = original;
        const auto pos = text.find(from);
        require(pos != std::string::npos, "E03 fixture field missing");
        text.replace(pos, from.size(), to);
        const auto file = scratch / "alternative.toml";
        std::ofstream out(file);
        out.exceptions(std::ios::failbit | std::ios::badbit);
        out << text;
        out.close();
        return file;
    };

    const auto cap = scratch / "e03-cap";
    const auto capped = run_e03(changed("max_plastic_ops = 4608000", "max_plastic_ops = 1151999"), cap, 2);
    require(capped.budget_excluded == 4 && capped.established == 0 && capped.complete_branches == 0 &&
            !fs::exists(cap / "results/case-0"), "plastic cap admitted part of a paired case");
    require(verify_e03(cap, 1).budget_excluded == 4, "budget-excluded rows failed replay");

    const auto no_gate = scratch / "e03-gate";
    const auto unestablished = run_e03(changed("minimum_reward_ppm = 750000", "minimum_reward_ppm = 800000"),
                                      no_gate, 2);
    require(unestablished.established == 0 && unestablished.failed == 0 && unestablished.budget_excluded == 0 &&
            unestablished.complete_branches == 0 && fs::exists(no_gate / "results/case-0/ancestor.state") &&
            !fs::exists(no_gate / "results/case-0/static"), "non-establishment launched or lost a case");
    require(verify_e03(no_gate, 2).failed == 0, "non-establishment failed deterministic replay");

    const auto path = run / "results/case-0/ancestor.state";
    auto damaged = read_artifact(path);
    damaged[2] ^= 1;
    std::ofstream(path, std::ios::binary) << damaged;
    reject([&] { verify_e03(run, 1); }, "damaged population checkpoint replayed");
}

void e03_analysis_contract(const fs::path& manifest, const fs::path& scratch) {
    const std::array sample{0.1, 0.3};
    const auto summary = detail::summarize_pairs(sample, 1, 1.0);
    const auto near = [](double a, double b) { return std::abs(a - b) < 1e-12; };
    require(summary.mean && near(*summary.mean, 0.2) && summary.median && near(*summary.median, 0.2) &&
            summary.interval && near((*summary.interval)[0], 0.1) && near((*summary.interval)[1], 0.3) &&
            summary.missing_bounds && near((*summary.missing_bounds)[0], -0.2) &&
            near((*summary.missing_bounds)[1], 1.4 / 3.0), "paired estimator changed");
    const auto missing = detail::summarize_pairs({}, 2, 0.6);
    require(!missing.mean && !missing.interval && missing.missing_bounds &&
            (*missing.missing_bounds)[0] == -0.6 && (*missing.missing_bounds)[1] == 0.6,
            "missing ancestors became measured effects");

    std::ostringstream plan;
    write_e03_plan(manifest, plan);
    require(plan.str().find("| Environment steps | 1425408 | 1425408 | 1425408 |") != std::string::npos &&
            plan.str().find("| Plastic updates | 29491200 | 29491200 | 29491200 |") != std::string::npos,
            "pilot planning missed fixed-context work");
    const auto run = scratch / "smoke";
    const auto status = run_e03(manifest, run, 2);
    require(status.established == 2 && status.complete_branches == 8 && status.failed == 0 &&
            status.wall_limited == 0, "pilot assessment smoke did not complete");
    require(verify_e03(run, 1).complete_branches == 8, "pilot analysis failed replay");
    require(read_artifact(run / "results/assessment_windows.csv").find("3072,") != std::string::npos &&
            read_artifact(run / "results/paired_analysis.md").find("complete four-arm pairs 2") != std::string::npos,
            "pilot scoring failed to publish its profiles and pair denominator");

    std::ostringstream crossed;
    write_e03_cross(run, crossed, 2);
    require(std::ranges::count(crossed.str(), '\n') == 65,
            "crossed assessment lost one of the 64 scheduled cells");
    const auto cross_path = scratch / "crossed.csv";
    std::ofstream(cross_path, std::ios::binary) << crossed.str();
    std::ostringstream blocks;
    write_e03_blocks(run, cross_path, blocks, 2);
    require(std::ranges::count(blocks.str(), '\n') == 289,
            "block assessment lost a scheduled context row");
    reset_detector_contract();
    std::ostringstream reset_cells;
    write_e03_resets(run, cross_path, reset_cells, 2);
    constexpr auto expected_rows = 8 * (1 + 64 * 5);
    require(std::ranges::count(reset_cells.str(), '\n') == expected_rows + 1,
            "reset diagnosis lost a scheduled lifetime or archive control");
    std::ostringstream recurrence;
    write_e03_recurrence(run, cross_path, recurrence, 2);
    require(std::ranges::count(recurrence.str(), '\n') == 8 * (1 + 64 * 7) + 1 &&
            recurrence.str().starts_with("case,seed,origin,panel,condition") &&
            recurrence.str().find("feedback_tape,activation_writes\n") != std::string::npos,
            "recurrence diagnosis lost a scheduled lifetime or its activation ledger");
    std::ostringstream attenuation;
    write_e03_attenuation(run, cross_path, attenuation, 2);
    require(std::ranges::count(attenuation.str(), '\n') == 8 * (1 + 64 * 8) + 1 &&
            attenuation.str().find("activation_writes,attenuation_ops,attenuation_tape\n") != std::string::npos,
            "attenuation diagnosis lost a scheduled lifetime or its gain ledger");
    const auto attenuation_path = scratch / "attenuation.csv";
    std::ofstream(attenuation_path, std::ios::binary) << attenuation.str();
    std::ostringstream evidence_readout;
    write_e03_evidence_readout(run, attenuation_path, evidence_readout, 2);
    require(std::ranges::count(evidence_readout.str(), '\n') == 8 * 64 * 4 + 1 &&
            evidence_readout.str().find("gate_bits,gate_trajectory,feedback_tape\n") != std::string::npos,
            "evidence readout lost a scheduled lifetime or its gate fingerprint");
    const auto readout_path = scratch / "readout.csv";
    std::ofstream(readout_path, std::ios::binary) << evidence_readout.str();
    std::ostringstream gate_transfer;
    write_e03_gate_transfer(run, readout_path, gate_transfer, 2);
    require(std::ranges::count(gate_transfer.str(), '\n') == 4 * 64 * (2 + 2 * 7) + 1 &&
            gate_transfer.str().find("gate_trajectory,initial_gate_bits,feedback_tape\n") != std::string::npos,
            "gate transfer lost a donor or target lifetime");
    std::ostringstream gate_routing;
    write_e03_gate_routing(run, readout_path, gate_routing, 2);
    require(std::ranges::count(gate_routing.str(), '\n') == 4 * 64 * (1 + 2 * 6) + 1 &&
            gate_routing.str().find("muted_choices,conflict_checks,schedule_draws,mute_offset,mute_tape\n")
                != std::string::npos, "gate routing lost a lifetime or its mute schedule");
    const auto routing_path = scratch / "gate-routing.csv";
    std::ofstream(routing_path, std::ios::binary) << gate_routing.str();
    std::ostringstream localization;
    write_e03_gate_localization(run, routing_path, localization, 2);
    require(std::ranges::count(localization.str(), '\n') == 4 * 64 * 4 + 1 &&
            localization.str().find(",changing,first_six,") != std::string::npos &&
            localization.str().find(",changing,outside,") != std::string::npos,
            "gate localization lost an archived replay or mask partition");
    auto changed_routing = gate_routing.str();
    const auto archived_conflict = changed_routing.find("\n0,53101,reward_modulated,changing,conflict,0,");
    require(archived_conflict != std::string::npos, "missing archived conflict row");
    const auto conflict_end = changed_routing.find('\n', archived_conflict + 1);
    require(conflict_end != std::string::npos && conflict_end > archived_conflict + 1,
            "missing archived conflict mask");
    changed_routing[conflict_end - 1] = '2';
    const auto changed_routing_path = scratch / "changed-gate-routing.csv";
    std::ofstream(changed_routing_path, std::ios::binary) << changed_routing;
    std::ostringstream rejected_localization;
    reject([&] { write_e03_gate_localization(run, changed_routing_path, rejected_localization, 2); },
           "gate localization accepted an invalid archived mute mask");
    require(rejected_localization.str().empty(), "gate localization emitted outcomes after an invalid mask");
    auto changed_readout = evidence_readout.str();
    const auto donor = changed_readout.find("\n0,53101,reward_modulated,stable,reward,0,");
    require(donor != std::string::npos, "missing archived reward gate donor");
    const auto donor_end = changed_readout.find('\n', donor + 1);
    require(donor_end != std::string::npos, "missing archived donor tape");
    const auto tape_separator = changed_readout.rfind(',', donor_end);
    require(tape_separator != std::string::npos && tape_separator > donor + 1, "missing donor gate fingerprint");
    auto& donor_last_digit = changed_readout.at(tape_separator - 1);
    donor_last_digit = donor_last_digit == '0' ? '1' : '0';
    const auto changed_readout_path = scratch / "changed-readout.csv";
    std::ofstream(changed_readout_path, std::ios::binary) << changed_readout;
    std::ostringstream rejected_transfer;
    reject([&] { write_e03_gate_transfer(run, changed_readout_path, rejected_transfer, 2); },
           "gate transfer accepted a mismatched donor fingerprint");
    require(rejected_transfer.str().empty(), "gate transfer emitted outcomes after a donor mismatch");
    std::ostringstream rejected_routing;
    reject([&] { write_e03_gate_routing(run, changed_readout_path, rejected_routing, 2); },
           "gate routing accepted a mismatched donor fingerprint");
    require(rejected_routing.str().empty(), "gate routing emitted outcomes after a donor mismatch");
    auto changed_attenuation = attenuation.str();
    auto parent_trajectory = changed_attenuation.find("\n0,53101,reward_modulated,changing,frozen,0,");
    require(parent_trajectory != std::string::npos, "missing archived frozen readout parent");
    for (int field = 0; field < 15; ++field) {
        parent_trajectory = changed_attenuation.find(',', parent_trajectory + 1);
    }
    require(parent_trajectory != std::string::npos, "missing frozen parent trajectory fingerprint");
    auto& parent_last_digit = changed_attenuation.at(parent_trajectory - 1);
    parent_last_digit = parent_last_digit == '0' ? '1' : '0';
    const auto changed_attenuation_path = scratch / "changed-attenuation.csv";
    std::ofstream(changed_attenuation_path, std::ios::binary) << changed_attenuation;
    std::ostringstream rejected_readout;
    reject([&] { write_e03_evidence_readout(run, changed_attenuation_path, rejected_readout, 2); },
           "evidence readout accepted a mismatched parent trajectory");
    require(rejected_readout.str().empty(), "evidence readout emitted outcomes after an identity mismatch");
    const auto recurrence_path = scratch / "recurrence.csv";
    std::ofstream(recurrence_path, std::ios::binary) << recurrence.str();
    std::ostringstream timing;
    write_e03_reset_timing(run, recurrence_path, timing, 2);
    require(std::ranges::count(timing.str(), '\n') == expected_rows - 8 + 1,
            "reset timing diagnosis lost a scheduled lifetime");
    auto changed_recurrence = recurrence.str();
    const auto oracle = changed_recurrence.find("\n0,53101,reward_modulated,changing,oracle,0,");
    require(oracle != std::string::npos, "missing reset timing oracle control");
    const auto oracle_end = changed_recurrence.find('\n', oracle + 1);
    require(oracle_end != std::string::npos, "missing reset timing oracle activation count");
    auto& oracle_last_digit = changed_recurrence.at(oracle_end - 1);
    oracle_last_digit = oracle_last_digit == '0' ? '1' : '0';
    const auto changed_recurrence_path = scratch / "changed-recurrence.csv";
    std::ofstream(changed_recurrence_path, std::ios::binary) << changed_recurrence;
    std::ostringstream rejected_timing;
    reject([&] { write_e03_reset_timing(run, changed_recurrence_path, rejected_timing, 2); },
           "reset timing diagnosis accepted a mismatched archived oracle");
    require(rejected_timing.str().empty(), "reset timing diagnosis emitted outcomes after a replay mismatch");
    const auto reset_path = scratch / "resets.csv";
    std::ofstream(reset_path, std::ios::binary) << reset_cells.str();
    std::ostringstream state_probes;
    write_e03_switch_state(run, reset_path, state_probes, 2);
    require(std::ranges::count(state_probes.str(), '\n') == 8 * 64 * 8 * 8 + 1,
            "switch-state diagnosis lost an intervention or a block");
    auto changed_resets = reset_cells.str();
    const auto observable = changed_resets.find("\n0,53101,reward_modulated,changing,observable,0,");
    require(observable != std::string::npos, "missing observable donor");
    const auto tape_end = changed_resets.find('\n', observable + 1);
    require(tape_end != std::string::npos, "missing donor feedback tape");
    auto& last_symbol = changed_resets.at(tape_end - 1);
    last_symbol = last_symbol == '0' ? '1' : '0';
    const auto changed_reset_path = scratch / "changed-resets.csv";
    std::ofstream(changed_reset_path, std::ios::binary) << changed_resets;
    std::ostringstream rejected_state;
    reject([&] { write_e03_switch_state(run, changed_reset_path, rejected_state, 2); },
           "switch-state diagnosis accepted a mismatched donor tape");
    require(rejected_state.str().empty(), "switch-state diagnosis emitted probes after a donor mismatch");
    auto changed_cross = crossed.str();
    const auto target = changed_cross.find("\n0,53101,reward_modulated,reward_modulated,changing,");
    require(target != std::string::npos, "missing archive reward control");
    auto trajectory = target;
    for (int field = 0; field < 15; ++field) {
        trajectory = changed_cross.find(',', trajectory + 1);
    }
    require(trajectory != std::string::npos, "missing archive trajectory");
    auto& last_digit = changed_cross.at(trajectory - 1);
    last_digit = last_digit == '0' ? '1' : '0';
    const auto changed_path = scratch / "changed-cross.csv";
    std::ofstream(changed_path, std::ios::binary) << changed_cross;
    std::ostringstream rejected_resets;
    reject([&] { write_e03_resets(run, changed_path, rejected_resets, 2); },
           "reset diagnosis accepted a mismatched archive trajectory");
    require(rejected_resets.str().empty(), "reset diagnosis emitted cells after a control mismatch");
    const auto branches_path = run / "results/branches.csv";
    auto branches = read_artifact(branches_path);
    const auto first_row_end = branches.find('\n', branches.find('\n') + 1);
    require(first_row_end != std::string::npos && branches[first_row_end - 1] == '0',
            "unexpected static archive control");
    branches[first_row_end - 1] = '1';
    std::ofstream(branches_path, std::ios::binary) << branches;
    std::ostringstream rejected_cross;
    reject([&] { write_e03_cross(run, rejected_cross, 2); }, "crossed assessment accepted a mismatched control");
    require(rejected_cross.str().empty(), "crossed assessment emitted cells after a control mismatch");

    auto text = read_artifact(manifest);
    const auto field = text.find("max_wall_seconds = 120");
    require(field != std::string::npos, "missing smoke deadline");
    text.replace(field, std::string_view("max_wall_seconds = 120").size(), "max_wall_seconds = 0");
    const auto stopped_manifest = scratch / "stop.toml";
    std::ofstream(stopped_manifest) << text;
    const auto stopped_path = scratch / "stopped";
    const auto stopped = run_e03(stopped_manifest, stopped_path, 2);
    require(stopped.wall_limited == 2 && stopped.established == 0 && stopped.complete_branches == 0 &&
            stopped.failed == 0 && stopped.budget_excluded == 0, "wall limit changed the registered denominator");
    require(read_artifact(stopped_path / "results/paired_effects.csv").find(
                "1,53102,wall_time_limit,0,,,,") != std::string::npos, "wall stop acquired a numeric effect");
    reject([&] { verify_e03(stopped_path, 1); }, "terminal wall stop was silently retried");
}

} // namespace

int main(int argc, char** argv) {
    try {
        const Scratch scratch;
        if (argc == 3 && std::string_view(argv[1]) == "--e03") {
            e03_contract(argv[2], scratch.path);
            std::cout << "E03 checkpoint ancestry, migration, continuation, and admission passed\n";
            return 0;
        }
        if (argc == 3 && std::string_view(argv[1]) == "--e03-analysis") {
            e03_analysis_contract(argv[2], scratch.path);
            std::cout << "E03 budget, paired analysis, stability, and wall stop passed\n";
            return 0;
        }
        require(argc == 2, "expected a fixture manifest, --calibration, or --e03 MANIFEST");
        if (std::string_view(argv[1]) == "--calibration") {
            calibration_contract(scratch.path);
            std::cout << "E02 registration, replay, assessment isolation, and budget caps passed\n";
            return 0;
        }
        bandit_contract();
        rate_contract();
        replay_contract(load_manifest(argv[1]), scratch.path);
        std::cout << "T02 controls, scheduler, fork, and interruption replay passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

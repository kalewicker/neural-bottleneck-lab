#include "nbl/calibration.hpp"
#include "nbl/campaign.hpp"
#include "nbl/n03.hpp"
#include "nbl/pilot.hpp"

#include <charconv>
#include <iostream>
#include <locale>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

constexpr auto usage =
    "nbl campaign --manifest FILE --out DIR [--workers N] [--stop-after N]\n"
    "nbl resume --run DIR [--workers N] [--stop-after N]\n"
    "nbl fork --ancestor DIR --out DIR\n"
    "nbl verify --run DIR [--workers N]\n"
    "nbl report --run DIR [--format markdown|csv]\n"
    "nbl assay --suite n03\n"
    "nbl calibrate --manifest FILE --out DIR [--workers N]\n"
    "nbl e03-plan --manifest FILE\n"
    "nbl e03 --manifest FILE --out DIR [--workers N]\n"
    "nbl verify-e03 --run DIR [--workers N]\n"
    "nbl e03-cross --run DIR [--workers N]\n"
    "nbl e03-blocks --run DIR --cross-cells FILE [--workers N]\n"
    "nbl e03-resets --run DIR --cross-cells FILE [--workers N]\n"
    "nbl e03-recurrence --run DIR --cross-cells FILE [--workers N]\n"
    "nbl e03-attenuation --run DIR --cross-cells FILE [--workers N]\n"
    "nbl e03-evidence-readout --run DIR --attenuation-cells FILE [--workers N]\n"
    "nbl e03-gate-transfer --run DIR --readout-cells FILE [--workers N]\n"
    "nbl e03-gate-routing --run DIR --readout-cells FILE [--workers N]\n"
    "nbl e03-gate-localization --run DIR --routing-cells FILE [--workers N]\n"
    "nbl e03-reset-timing --run DIR --recurrence-cells FILE [--workers N]\n"
    "nbl e03-switch-state --run DIR --reset-cells FILE [--workers N]\n";

class Args {
public:
    Args(int argc, char** argv) {
        for (int i = 2; i < argc; i += 2) {
            const std::string_view key(argv[i]);
            if (!key.starts_with("--") || i + 1 == argc || std::string_view(argv[i + 1]).starts_with("--") ||
                !options_.emplace(key, argv[i + 1]).second) {
                throw std::invalid_argument("expected a unique option and value: " + std::string(key));
            }
        }
    }

    std::optional<std::string> take(const char* name) {
        const auto entry = options_.find(name);
        if (entry == options_.end()) {
            return {};
        }
        auto value = entry->second;
        options_.erase(entry);
        return value;
    }

    std::string required(const char* name) {
        auto value = take(name);
        if (!value || value->empty()) {
            throw std::invalid_argument("missing value for " + std::string(name));
        }
        return *value;
    }

    std::optional<std::uint32_t> number(const char* name) {
        const auto value = take(name);
        if (!value) {
            return {};
        }
        std::uint32_t result{};
        const auto [end, error] = std::from_chars(value->data(), value->data() + value->size(), result);
        if (error != std::errc{} || end != value->data() + value->size()) {
            throw std::invalid_argument("expected an unsigned integer for " + std::string(name));
        }
        return result;
    }

    nbl::RunOptions run_options() {
        return {.workers = number("--workers").value_or(1), .stop_after = number("--stop-after")};
    }

    void finish() const {
        if (!options_.empty()) {
            throw std::invalid_argument("unknown option: " + options_.begin()->first);
        }
    }

private:
    std::map<std::string, std::string> options_;
};

int run_command(std::string_view command, Args& args) {
    if (command == "campaign") {
        const auto manifest = args.required("--manifest");
        const auto output = args.required("--out");
        const auto options = args.run_options();
        args.finish();
        nbl::write_status(std::cout, nbl::start(output, nbl::load_manifest(manifest), options));
    } else if (command == "resume") {
        const auto path = args.required("--run");
        const auto options = args.run_options();
        args.finish();
        nbl::write_status(std::cout, nbl::resume(path, options));
    } else if (command == "fork") {
        const auto ancestor = args.required("--ancestor");
        const auto output = args.required("--out");
        args.finish();
        nbl::write_status(std::cout, nbl::fork_run(ancestor, output));
    } else if (command == "verify") {
        const auto path = args.required("--run");
        const auto workers = args.number("--workers").value_or(1);
        args.finish();
        const auto run = nbl::read_run(path);
        nbl::verify_replay(run, workers);
        std::cout << "replay matched ";
        nbl::write_status(std::cout, run);
    } else if (command == "report") {
        const auto path = args.required("--run");
        const auto format = args.take("--format").value_or("markdown");
        args.finish();
        if (format == "markdown") {
            nbl::write_report(std::cout, nbl::read_run(path));
        } else if (format == "csv") {
            nbl::write_metrics(std::cout, nbl::read_run(path));
        } else {
            throw std::invalid_argument("report format must be markdown or csv");
        }
    } else if (command == "assay") {
        const auto suite = args.required("--suite");
        args.finish();
        if (suite != "n03") {
            throw std::invalid_argument("unknown fixture assay: " + suite);
        }
        return nbl::write_n03_fixture(std::cout) ? 0 : 1;
    } else if (command == "calibrate") {
        const auto manifest = args.required("--manifest");
        const auto output = args.required("--out");
        const auto workers = args.number("--workers").value_or(1);
        args.finish();
        const auto status = nbl::run_calibration(manifest, output, workers);
        std::cout << "E02 " << status.complete << " complete, " << status.failed << " failed, "
                  << status.budget_excluded << " budget-excluded\n";
        return status.failed == 0 ? 0 : 1;
    } else if (command == "e03-plan") {
        const auto manifest = args.required("--manifest");
        args.finish();
        nbl::write_e03_plan(manifest, std::cout);
    } else if (command == "e03-cross") {
        const auto path = args.required("--run");
        const auto workers = args.number("--workers").value_or(1);
        args.finish();
        nbl::write_e03_cross(path, std::cout, workers);
    } else if (command == "e03-blocks") {
        const auto path = args.required("--run");
        const auto cells = args.required("--cross-cells");
        const auto workers = args.number("--workers").value_or(1);
        args.finish();
        nbl::write_e03_blocks(path, cells, std::cout, workers);
    } else if (command == "e03-resets" || command == "e03-recurrence" || command == "e03-attenuation") {
        const auto path = args.required("--run");
        const auto cells = args.required("--cross-cells");
        const auto workers = args.number("--workers").value_or(1);
        args.finish();
        auto write = nbl::write_e03_resets;
        if (command == "e03-recurrence") {
            write = nbl::write_e03_recurrence;
        } else if (command == "e03-attenuation") {
            write = nbl::write_e03_attenuation;
        }
        write(path, cells, std::cout, workers);
    } else if (command == "e03-evidence-readout") {
        const auto path = args.required("--run");
        const auto cells = args.required("--attenuation-cells");
        const auto workers = args.number("--workers").value_or(1);
        args.finish();
        nbl::write_e03_evidence_readout(path, cells, std::cout, workers);
    } else if (command == "e03-gate-transfer" || command == "e03-gate-routing") {
        const auto path = args.required("--run");
        const auto cells = args.required("--readout-cells");
        const auto workers = args.number("--workers").value_or(1);
        args.finish();
        const auto write = command == "e03-gate-transfer" ? nbl::write_e03_gate_transfer : nbl::write_e03_gate_routing;
        write(path, cells, std::cout, workers);
    } else if (command == "e03-gate-localization") {
        const auto path = args.required("--run");
        const auto cells = args.required("--routing-cells");
        const auto workers = args.number("--workers").value_or(1);
        args.finish();
        nbl::write_e03_gate_localization(path, cells, std::cout, workers);
    } else if (command == "e03-reset-timing") {
        const auto path = args.required("--run");
        const auto cells = args.required("--recurrence-cells");
        const auto workers = args.number("--workers").value_or(1);
        args.finish();
        nbl::write_e03_reset_timing(path, cells, std::cout, workers);
    } else if (command == "e03-switch-state") {
        const auto path = args.required("--run");
        const auto cells = args.required("--reset-cells");
        const auto workers = args.number("--workers").value_or(1);
        args.finish();
        nbl::write_e03_switch_state(path, cells, std::cout, workers);
    } else if (command == "e03" || command == "verify-e03") {
        const auto workers = args.number("--workers").value_or(1);
        nbl::PilotStatus status{};
        if (command == "e03") {
            const auto manifest = args.required("--manifest");
            const auto output = args.required("--out");
            args.finish();
            status = nbl::run_e03(manifest, output, workers);
        } else {
            const auto path = args.required("--run");
            args.finish();
            status = nbl::verify_e03(path, workers);
            std::cout << "replay matched ";
        }
        std::cout << "E03 " << status.established << '/' << status.planned << " ancestors established, "
                  << status.complete_branches << " branches complete, " << status.failed << " failed, "
                  << status.budget_excluded << " budget-excluded";
        if (status.wall_limited != 0) {
            std::cout << ", " << status.wall_limited << " wall-limited";
        }
        std::cout << '\n';
        return status.failed == 0 && status.wall_limited == 0 ? 0 : 1;
    } else {
        throw std::invalid_argument("unknown command: " + std::string(command));
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2 || (argc == 2 && std::string_view(argv[1]) == "--help")) {
        std::cout << usage;
        return argc < 2 ? 2 : 0;
    }
    try {
        std::cout.imbue(std::locale::classic());
        std::cout.exceptions(std::ios::badbit | std::ios::failbit);
        Args args(argc, argv);
        const auto result = run_command(argv[1], args);
        std::cout.flush();
        return result;
    } catch (const std::exception& error) {
        std::cerr << "nbl: " << error.what() << '\n';
        return 2;
    }
}

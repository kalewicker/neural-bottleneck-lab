#include "nbl/campaign.hpp"
#include "manifest.hpp"
#include "ordered_jobs.hpp"
#include "run_files.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <system_error>

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace nbl {
namespace {

namespace fs = std::filesystem;
using detail::check_workers;
using detail::create_run_directory;
using detail::integer;
using detail::read_file;
constexpr auto format = "NBL-E00-v1";
constexpr auto checkpoint_name = "checkpoint.state";
constexpr std::size_t max_checkpoint_bytes = 4 * 1024 * 1024;

template<class Config, class Visit>
void config_fields(Config& c, Visit visit) {
    visit(c.seed, c.lifetimes, c.bandit.blocks, c.bandit.choices,
          c.donor_choices, c.batch_lifetimes, c.max_env_steps);
}

template<class Case, class Visit>
void result_fields(Case& c, Visit visit) {
    for (auto& r : c.rollouts) {
        for (auto* t : {&r.overall, &r.first, &r.early, &r.late, &r.switch_late}) {
            visit(t->choices, t->suboptimal, t->rewards);
        }
        visit(r.trajectory);
    }
    for (auto& t : c.transplants) {
        for (auto& choices : t.first_choice) {
            visit(choices[0], choices[1]);
        }
        visit(t.restore_exact[0], t.restore_exact[1], t.donor_trajectory[0], t.donor_trajectory[1]);
    }
    auto& w = c.work;
    visit(w.env_steps, w.syn_ops, w.neuron_ops, w.plastic_ops, w.tabular_updates, w.probe_steps);
}

std::uint32_t checksum(std::string_view bytes) {
    auto crc = 0xffffffffU;
    for (const char byte : bytes) {
        crc ^= static_cast<unsigned char>(byte);
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1U) ^ ((0U - (crc & 1U)) & 0xedb88320U);
        }
    }
    return crc ^ 0xffffffffU;
}

std::string encode_payload(const Run& run) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << format << '\n' << NBL_BUILD_ID << '\n';
    if (run.parent_crc) {
        out << *run.parent_crc << '\n';
    } else {
        out << "-\n";
    }
    const auto write = [&](const auto&... values) { ((out << values << ' '), ...); };
    config_fields(run.config, write);
    out << '\n' << run.lifetimes.size() << '\n';
    for (const auto& result : run.lifetimes) {
        result_fields(result, write);
        out << '\n';
    }
    return out.str();
}

void check_result(const CaseResult& result, const FixtureConfig& cfg) {
    const std::uint64_t total = std::uint64_t{cfg.bandit.blocks} * cfg.bandit.choices;
    const std::uint64_t window = cfg.bandit.choices / 4;
    for (const auto& r : result.rollouts) {
        if (r.overall.choices != total || r.first.choices != cfg.bandit.blocks ||
            r.early.choices != cfg.bandit.blocks * window || r.late.choices != r.early.choices ||
            r.switch_late.choices > (cfg.bandit.blocks - 1) * window || r.switch_late.choices % window != 0 ||
            r.switch_late.choices != result.rollouts.front().switch_late.choices) {
            throw std::invalid_argument("invalid checkpoint denominators");
        }
        for (const auto* tally : {&r.overall, &r.first, &r.early, &r.late, &r.switch_late}) {
            if (tally->suboptimal > tally->choices || tally->rewards > tally->choices) {
                throw std::invalid_argument("invalid checkpoint tally");
            }
        }
    }
    for (const auto& t : result.transplants) {
        for (const auto& choices : t.first_choice) {
            if (choices[0] > 1 || choices[1] > 1) {
                throw std::invalid_argument("invalid checkpoint probe action");
            }
        }
        if (t.restore_exact[0] > 1 || t.restore_exact[1] > 1) {
            throw std::invalid_argument("invalid checkpoint restore result");
        }
    }
    if (result.work.env_steps != cfg.env_steps_per_case() ||
        result.work.probe_steps != 2 * solver_names.size() * probe_names.size() ||
        result.work.tabular_updates != total) {
        throw std::invalid_argument("invalid checkpoint work");
    }
}

Run decode(const std::string& bytes) {
    if (bytes.size() < 2 || bytes.back() != '\n') {
        throw std::invalid_argument("truncated checkpoint");
    }
    const auto boundary = bytes.rfind('\n', bytes.size() - 2);
    if (boundary == std::string::npos) {
        throw std::invalid_argument("missing checkpoint checksum");
    }
    const std::string_view footer(bytes.data() + boundary + 1, bytes.size() - boundary - 2);
    const std::string payload = bytes.substr(0, boundary + 1);
    if (checksum(payload) != integer<std::uint32_t>(footer)) {
        throw std::invalid_argument("checkpoint checksum mismatch");
    }
    std::istringstream in(payload);
    in.imbue(std::locale::classic());
    std::string magic, build, parent;
    if (!(in >> magic >> build >> parent) || magic != format || build != NBL_BUILD_ID) {
        throw std::invalid_argument("checkpoint version or reference build mismatch");
    }
    Run run{};
    if (parent != "-") {
        run.parent_crc = integer<std::uint32_t>(parent);
    }
    const auto read = [&](auto&... values) {
        if (!(in >> ... >> values)) {
            throw std::invalid_argument("invalid checkpoint payload");
        }
    };
    config_fields(run.config, read);
    run.config.validate();
    std::uint32_t lifetimes{};
    read(lifetimes);
    if (lifetimes > run.config.affordable_lifetimes()) {
        throw std::invalid_argument("checkpoint exceeds the registered horizon");
    }
    run.lifetimes.resize(lifetimes);
    for (auto& result : run.lifetimes) {
        result_fields(result, read);
        check_result(result, run.config);
    }
    if (payload != encode_payload(run)) {
        throw std::invalid_argument("noncanonical checkpoint payload");
    }
    return run;
}

[[noreturn]] void file_error(const char* operation) {
    throw std::system_error(errno, std::generic_category(), operation);
}

class WriterLock {
public:
    explicit WriterLock(const fs::path& directory) {
        fd_ = ::open((directory / "writer.lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd_ < 0) {
            file_error("open writer lock");
        }
        if (::flock(fd_, LOCK_EX | LOCK_NB) != 0) {
            const auto error = errno;
            ::close(fd_);
            throw std::system_error(error, std::generic_category(), "lock run for writing");
        }
    }
    ~WriterLock() { ::close(fd_); }
    WriterLock(const WriterLock&) = delete;
    WriterLock& operator=(const WriterLock&) = delete;

private:
    int fd_;
};

void publish(const fs::path& directory, const Run& run, void (*before_publish)() = nullptr) {
    std::string bytes = encode_payload(run);
    bytes += std::to_string(checksum(bytes)) + '\n';
    auto pending = (directory / "checkpoint.pending-XXXXXX").string();
    const int fd = ::mkstemp(pending.data());
    if (fd < 0) {
        file_error("create checkpoint staging file");
    }
    std::string_view unwritten(bytes);
    while (!unwritten.empty()) {
        const auto count = ::write(fd, unwritten.data(), unwritten.size());
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count <= 0) {
            const auto error = count < 0 ? errno : EIO;
            ::close(fd);
            throw std::system_error(error, std::generic_category(), "write checkpoint");
        }
        unwritten.remove_prefix(static_cast<std::size_t>(count));
    }
    if (::close(fd) != 0) {
        file_error("close checkpoint");
    }
    if (before_publish) {
        before_publish();
    }
    // All outcomes, the logical cursor, and charged work become visible in one rename.
    fs::rename(pending, directory / checkpoint_name);
}

std::vector<CaseResult> evaluate_batch(const FixtureConfig& config, std::uint32_t begin,
                                       std::uint32_t count, std::uint32_t workers) {
    return detail::evaluate_ordered(count, workers, [&](auto i) {
        return evaluate_lifetime(config, begin + i);
    });
}

Run advance(const fs::path& directory, Run run, RunOptions options) {
    auto cursor = static_cast<std::uint32_t>(run.lifetimes.size());
    const auto end = std::min(run.config.affordable_lifetimes(), options.stop_after.value_or(run.config.lifetimes));
    if (end < cursor) {
        throw std::invalid_argument("stop-after precedes the committed cursor");
    }
    while (cursor < end) {
        // Reserve the whole paired job before starting any policy or probe in the batch.
        const auto count = std::min(end - cursor, run.config.batch_lifetimes);
        const auto batch = evaluate_batch(run.config, cursor, count, options.workers);
        for (const auto& result : batch) {
            check_result(result, run.config);
        }
        run.lifetimes.insert(run.lifetimes.end(), batch.begin(), batch.end());
        publish(directory, run, options.before_publish);
        cursor += count;
    }
    return run;
}

} // namespace

FixtureConfig load_manifest(const std::filesystem::path& manifest) {
    detail::Manifest fields(read_file(manifest, 16384));
    const FixtureConfig config{
        .seed = fields.number<std::uint64_t>("seed"),
        .lifetimes = fields.number<std::uint32_t>("lifetimes"),
        .bandit = {fields.number<std::uint32_t>("blocks"), fields.number<std::uint32_t>("choices")},
        .donor_choices = fields.number<std::uint32_t>("donor_choices"),
        .batch_lifetimes = fields.number<std::uint32_t>("batch_lifetimes"),
        .max_env_steps = fields.number<std::uint64_t>("max_env_steps"),
    };
    fields.finish();
    config.validate();
    return config;
}

Run start(const std::filesystem::path& directory, const FixtureConfig& config, RunOptions options) {
    config.validate();
    check_workers(options.workers);
    create_run_directory(directory);
    const WriterLock lock(directory);
    const Run initial{config, {}, {}};
    publish(directory, initial);
    return advance(directory, initial, options);
}

Run resume(const std::filesystem::path& directory, RunOptions options) {
    check_workers(options.workers);
    const WriterLock lock(directory);
    return advance(directory, read_run(directory), options);
}

Run fork_run(const std::filesystem::path& ancestor, const std::filesystem::path& directory) {
    auto run = read_run(ancestor);
    run.parent_crc = checksum(encode_payload(run));
    create_run_directory(directory);
    const WriterLock lock(directory);
    publish(directory, run);
    return run;
}

Run read_run(const std::filesystem::path& directory) {
    return decode(read_file(directory / checkpoint_name, max_checkpoint_bytes));
}

void verify_replay(const Run& run, std::uint32_t workers) {
    check_workers(workers);
    const auto end = static_cast<std::uint32_t>(run.lifetimes.size());
    for (std::uint32_t cursor = 0; cursor < end;) {
        const auto count = std::min(end - cursor, run.config.batch_lifetimes);
        const auto replay = evaluate_batch(run.config, cursor, count, workers);
        if (!std::equal(replay.begin(), replay.end(), run.lifetimes.begin() + cursor)) {
            throw std::runtime_error("checkpoint replay differs at batch beginning at lifetime " +
                                     std::to_string(cursor));
        }
        cursor += count;
    }
}

} // namespace nbl

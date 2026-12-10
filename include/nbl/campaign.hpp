#pragma once

#include "nbl/n02.hpp"

#include <filesystem>
#include <iosfwd>
#include <optional>
#include <vector>

namespace nbl {

struct Run {
    FixtureConfig config;
    std::vector<CaseResult> lifetimes;
    std::optional<std::uint32_t> parent_crc;
    bool operator==(const Run&) const = default;
};

struct RunOptions {
    std::uint32_t workers{1};
    std::optional<std::uint32_t> stop_after;
    // Allows the recovery fixture to interrupt a process at its actual commit boundary.
    void (*before_publish)(){};
};

FixtureConfig load_manifest(const std::filesystem::path& manifest);
Run start(const std::filesystem::path& directory, const FixtureConfig& config, RunOptions options = {});
Run resume(const std::filesystem::path& directory, RunOptions options = {});
Run fork_run(const std::filesystem::path& ancestor, const std::filesystem::path& directory);
Run read_run(const std::filesystem::path& directory);
void verify_replay(const Run& run, std::uint32_t workers);
void write_status(std::ostream& out, const Run& run);
bool fixture_passes(const Run& run);
void write_report(std::ostream& out, const Run& run);
void write_metrics(std::ostream& out, const Run& run);

} // namespace nbl

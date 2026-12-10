#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>

namespace nbl {

struct PilotStatus {
    std::size_t planned{}, established{}, complete_branches{}, failed{}, budget_excluded{};
};

PilotStatus run_e03(const std::filesystem::path& manifest, const std::filesystem::path& directory,
                    std::uint32_t workers);
PilotStatus verify_e03(const std::filesystem::path& directory, std::uint32_t workers);

} // namespace nbl

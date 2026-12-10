#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>

namespace nbl {

struct CalibrationStatus {
    std::size_t complete{}, failed{}, budget_excluded{};
};

CalibrationStatus run_calibration(const std::filesystem::path& manifest,
                                  const std::filesystem::path& directory, std::uint32_t workers);

} // namespace nbl

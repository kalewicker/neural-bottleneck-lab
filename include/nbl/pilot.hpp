#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iosfwd>

namespace nbl {

struct PilotStatus {
    std::size_t planned{}, established{}, complete_branches{}, failed{}, budget_excluded{}, wall_limited{};
};

void write_e03_plan(const std::filesystem::path& manifest, std::ostream& out);
PilotStatus run_e03(const std::filesystem::path& manifest, const std::filesystem::path& directory,
                    std::uint32_t workers);
PilotStatus verify_e03(const std::filesystem::path& directory, std::uint32_t workers);
void write_e03_cross(const std::filesystem::path& directory, std::ostream& out, std::uint32_t workers);
void write_e03_blocks(const std::filesystem::path& directory, const std::filesystem::path& cross_cells,
                      std::ostream& out, std::uint32_t workers);
void write_e03_resets(const std::filesystem::path& directory, const std::filesystem::path& cross_cells,
                      std::ostream& out, std::uint32_t workers);
void write_e03_recurrence(const std::filesystem::path& directory, const std::filesystem::path& cross_cells,
                          std::ostream& out, std::uint32_t workers);
void write_e03_attenuation(const std::filesystem::path& directory, const std::filesystem::path& cross_cells,
                           std::ostream& out, std::uint32_t workers);
void write_e03_evidence_readout(const std::filesystem::path& directory, const std::filesystem::path& attenuation_cells,
                                std::ostream& out, std::uint32_t workers);
void write_e03_gate_transfer(const std::filesystem::path& directory, const std::filesystem::path& readout_cells,
                             std::ostream& out, std::uint32_t workers);
void write_e03_gate_routing(const std::filesystem::path& directory, const std::filesystem::path& readout_cells,
                            std::ostream& out, std::uint32_t workers);
void write_e03_gate_localization(const std::filesystem::path& directory, const std::filesystem::path& routing_cells,
                                 std::ostream& out, std::uint32_t workers);
void write_e03_reset_timing(const std::filesystem::path& directory, const std::filesystem::path& recurrence_cells,
                            std::ostream& out, std::uint32_t workers);
void write_e03_switch_state(const std::filesystem::path& directory, const std::filesystem::path& reset_cells,
                            std::ostream& out, std::uint32_t workers);

} // namespace nbl

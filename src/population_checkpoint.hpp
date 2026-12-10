#pragma once

#include "search.hpp"

#include <filesystem>
#include <string>
#include <string_view>

namespace nbl::detail {

struct ForkOrigin {
    std::uint32_t crc, generation;
};

struct PopulationCheckpoint {
    SearchSpec spec;
    Population population;
    SearchWork training;
    Treatment treatment{Treatment::static_policy};
    std::optional<ForkOrigin> origin;
};

std::string encode_population(const PopulationCheckpoint& checkpoint);
PopulationCheckpoint read_population(const std::filesystem::path& file);
PopulationCheckpoint read_population(const std::filesystem::path& file, std::string_view reference_build);
void write_population(const std::filesystem::path& file, const PopulationCheckpoint& checkpoint);
PopulationCheckpoint fork_population(const PopulationCheckpoint& ancestor, Treatment treatment);

} // namespace nbl::detail

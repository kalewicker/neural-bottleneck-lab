#pragma once

#include "search.hpp"

#include <filesystem>
#include <string>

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
void write_population(const std::filesystem::path& file, const PopulationCheckpoint& checkpoint);
PopulationCheckpoint fork_population(const PopulationCheckpoint& ancestor, Treatment treatment);

} // namespace nbl::detail

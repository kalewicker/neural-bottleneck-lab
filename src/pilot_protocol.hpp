#pragma once

#include "search.hpp"

#include <array>
#include <string>

namespace nbl::detail {

inline constexpr std::array pilot_treatments{
    Treatment::static_policy, Treatment::hebbian, Treatment::reward_modulated, Treatment::sham
};
inline constexpr std::array pilot_treatment_names{"static", "hebbian", "reward_modulated", "sham"};
inline constexpr std::uint64_t assessment_panel = 19456;
inline constexpr std::uint64_t stable_panel = 19457;

struct PilotSettings {
    SearchSpec spec;
    std::uint32_t baseline_generations, minimum_reward_ppm;
    SearchWork per_case, caps;
    std::vector<std::uint64_t> seeds;
    std::uint32_t admitted{};
    std::uint32_t stable_lifetimes{};
    std::optional<std::uint32_t> wall_seconds;
};

PilotSettings parse_pilot_settings(const std::string& manifest);

} // namespace nbl::detail

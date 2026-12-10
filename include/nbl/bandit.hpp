#pragma once

#include <array>
#include <cstdint>
#include <optional>

namespace nbl {

enum class Arm : std::uint8_t { left, right };
using Observation = std::array<float, 5>;

struct BanditShape {
    std::uint32_t blocks{};
    std::uint32_t choices{};
    bool operator==(const BanditShape&) const = default;
};

struct BanditKey {
    std::uint64_t seed;
    std::uint64_t panel;
    std::uint32_t lifetime;
};

inline constexpr Observation neutral_observation{1.0F, 0.0F, 0.0F, 0.0F, 0.0F};

// Clock and mapping are available to the evaluator. Policies receive Observation and reward.
class Bandit {
public:
    Bandit(BanditKey key, BanditShape shape, std::optional<Arm> fixed_mapping = {});
    const Observation& observation() const { return observation_; }
    Arm best_arm() const;
    bool done() const;
    bool step(Arm arm);

private:
    BanditKey key_;
    BanditShape shape_;
    std::optional<Arm> fixed_mapping_;
    std::uint32_t block_{};
    std::uint32_t choice_{};
    Observation observation_{neutral_observation};
};

} // namespace nbl

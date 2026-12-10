#include "nbl/bandit.hpp"
#include "random.hpp"

#include <stdexcept>

namespace nbl {
namespace {

std::uint64_t draw(BanditKey key, std::uint64_t domain, std::uint32_t block,
                   std::uint32_t choice = 0, Arm arm = Arm::left, std::uint64_t attempt = 0) {
    auto word = detail::mix(key.seed ^ domain);
    for (const auto coordinate : {key.panel, std::uint64_t{key.lifetime}, std::uint64_t{block},
                                  std::uint64_t{choice}, attempt, static_cast<std::uint64_t>(arm)}) {
        word = detail::mix(word + detail::seed_stride + coordinate);
    }
    return word;
}

} // namespace

Bandit::Bandit(BanditKey key, BanditShape shape, std::optional<Arm> fixed_mapping)
    : key_(key), shape_(shape), fixed_mapping_(fixed_mapping) {
    if (shape_.blocks == 0 || shape_.choices == 0 ||
        (fixed_mapping && *fixed_mapping != Arm::left && *fixed_mapping != Arm::right)) {
        throw std::invalid_argument("invalid bandit shape or mapping");
    }
}

bool Bandit::done() const { return block_ == shape_.blocks; }

Arm Bandit::best_arm() const {
    if (done()) {
        throw std::logic_error("bandit lifetime is complete");
    }
    if (fixed_mapping_) {
        return *fixed_mapping_;
    }
    return (draw(key_, 1, block_) & 1U) == 0 ? Arm::left : Arm::right;
}

bool Bandit::step(Arm arm) {
    if (arm != Arm::left && arm != Arm::right) {
        throw std::invalid_argument("invalid arm");
    }
    const std::uint64_t successes = arm == best_arm() ? 4 : 1;
    std::uint64_t attempt = 0;
    auto word = draw(key_, 2, block_, choice_, arm, attempt);
    // Reject the extra residue, then redraw at a distinct counter coordinate.
    while (word == 0) {
        word = draw(key_, 2, block_, choice_, arm, ++attempt);
    }
    const bool reward = word % 5U < successes;
    observation_ = neutral_observation;
    const auto previous_choice = static_cast<std::size_t>(arm);
    observation_[1 + 2 * previous_choice + static_cast<std::size_t>(reward)] = 1.0F;
    if (++choice_ == shape_.choices) {
        choice_ = 0;
        ++block_;
    }
    return reward;
}

} // namespace nbl

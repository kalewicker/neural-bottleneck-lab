#pragma once

#include "nbl/bandit.hpp"

#include <algorithm>

namespace nbl::detail {

class ResetDetector {
public:
    bool observe(Arm arm, bool reward) {
        constexpr int threshold = 3;
        const auto vote = (arm == Arm::left) == reward ? 1 : -1;
        evidence_ = std::clamp(evidence_ + vote, -threshold, threshold);
        if (evidence_ == threshold || evidence_ == -threshold) {
            const bool switched = belief_ == -evidence_;
            belief_ = evidence_;
            return switched;
        }
        return false;
    }

private:
    int evidence_{};
    int belief_{};
};

} // namespace nbl::detail

#pragma once

#include "nbl/bandit.hpp"

#include <algorithm>

namespace nbl::detail {

enum class ResetSignal { none, uncertainty, reversal };

class ResetDetector {
public:
    static constexpr int threshold = 3;

    bool locked() const { return belief_ != 0; }
    int evidence() const { return evidence_; }

    ResetSignal observe(Arm arm, bool reward) {
        const auto vote = (arm == Arm::left) == reward ? 1 : -1;
        evidence_ = std::clamp(evidence_ + vote, -threshold, threshold);
        if (evidence_ == threshold || evidence_ == -threshold) {
            const bool switched = belief_ == -evidence_;
            belief_ = evidence_;
            armed_ = true;
            return switched ? ResetSignal::reversal : ResetSignal::none;
        }
        if (armed_ && evidence_ == 0) {
            armed_ = false;
            return ResetSignal::uncertainty;
        }
        return ResetSignal::none;
    }

private:
    int evidence_{};
    int belief_{};
    bool armed_{};
};

} // namespace nbl::detail

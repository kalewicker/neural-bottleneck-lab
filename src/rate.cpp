#include "nbl/rate.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace nbl {
namespace {

bool in(float value, float lo, float hi) {
    return value >= lo && value <= hi;
}

void validate_rule(const Rule& rule) {
    if (!in(rule.eta, 0.0F, 0.05F) || !in(rule.trace_decay, 0.0F, 0.99F) ||
        !in(rule.weight_decay, 0.0F, 1.0F) ||
        !in(rule.pre_post, -1.0F, 1.0F) || !in(rule.pre, -1.0F, 1.0F) ||
        !in(rule.post, -1.0F, 1.0F) || !in(rule.offset, -1.0F, 1.0F) ||
        (rule.modulation != Modulation::constant && rule.modulation != Modulation::reward_baseline &&
         rule.modulation != Modulation::signed_choice_reward)) {
        throw std::invalid_argument("invalid plasticity rule");
    }
}

} // namespace

RateNetwork::RateNetwork(Genome genome) : genome_(std::move(genome)) {
    if (genome_.inputs == 0 || genome_.inputs > 64 || genome_.units.size() < 2 ||
        genome_.units.size() > 128 || genome_.synapses.size() > 2048 ||
        !in(genome_.baseline_rate, 0.0F, 1.0F)) {
        throw std::invalid_argument("invalid network dimensions or baseline rate");
    }
    const auto nodes = genome_.inputs + genome_.units.size();
    for (const auto motor : genome_.motors) {
        if (motor < genome_.inputs || motor >= nodes) {
            throw std::invalid_argument("invalid motor index");
        }
    }
    if (genome_.motors[0] == genome_.motors[1]) {
        throw std::invalid_argument("duplicate motor index");
    }
    for (const auto& unit : genome_.units) {
        if (!std::isfinite(unit.bias) || !in(unit.leak, 0.0F, 1.0F) || unit.leak == 0.0F ||
            (unit.activation != Activation::tanh && unit.activation != Activation::linear)) {
            throw std::invalid_argument("invalid rate unit");
        }
    }
    std::ranges::sort(genome_.synapses, {}, &Synapse::id);
    for (std::size_t i = 0; i < genome_.synapses.size(); ++i) {
        const auto& edge = genome_.synapses[i];
        if ((i > 0 && edge.id == genome_.synapses[i - 1].id) || edge.source >= nodes ||
            edge.target < genome_.inputs || edge.target >= nodes || !in(edge.initial_weight, -4.0F, 4.0F)) {
            throw std::invalid_argument("invalid synapse");
        }
        validate_rule(edge.rule);
        weights_.push_back(edge.initial_weight);
        if (edge.rule.eta > 0.0F) {
            plastic_edges_.push_back(i);
        }
    }
    activations_.resize(nodes);
    next_.resize(nodes);
    sums_.resize(genome_.units.size());
    eligibility_.resize(weights_.size());
}

Arm RateNetwork::act(std::span<const float> input) {
    return act_with_omission(input, genome_.synapses.size());
}

Arm RateNetwork::act_without_synapse(std::span<const float> input, std::size_t slot) {
    if (slot >= genome_.synapses.size()) {
        throw std::invalid_argument("invalid omitted synapse slot");
    }
    return act_with_omission(input, slot);
}

Arm RateNetwork::act_with_omission(std::span<const float> input, std::size_t omitted) {
    require_boundary();
    if (input.size() != genome_.inputs || !std::ranges::all_of(input, [](float x) { return std::isfinite(x); })) {
        throw std::invalid_argument("invalid network observation");
    }
    std::ranges::copy(input, activations_.begin());
    for (std::size_t i = 0; i < sums_.size(); ++i) {
        sums_[i] = genome_.units[i].bias;
    }
    const auto accumulate = [&](std::size_t start, std::size_t stop) {
        for (std::size_t i = start; i < stop; ++i) {
            const auto& edge = genome_.synapses[i];
            sums_[edge.target - genome_.inputs] += double(weights_[i]) * activations_[edge.source];
        }
    };
    accumulate(0, omitted);
    if (omitted < genome_.synapses.size()) {
        accumulate(omitted + 1, genome_.synapses.size());
    }
    for (std::size_t i = 0; i < sums_.size(); ++i) {
        const auto node = genome_.inputs + i;
        const auto& unit = genome_.units[i];
        const double signal = unit.activation == Activation::linear ? sums_[i] : std::tanh(sums_[i]);
        const double value = (1.0 - unit.leak) * activations_[node] + unit.leak * signal;
        if (!std::isfinite(value) || std::abs(value) > std::numeric_limits<float>::max()) {
            throw std::runtime_error("nonfinite network activation");
        }
        next_[node] = static_cast<float>(value);
    }
    previous_arm_ = next_[genome_.motors[1]] > next_[genome_.motors[0]] ? Arm::right : Arm::left;
    activations_.swap(next_);
    awaiting_feedback_ = true;
    return previous_arm_;
}

void RateNetwork::feedback(bool reward, bool learn) {
    if (!awaiting_feedback_) {
        throw std::logic_error("feedback requires a preceding action");
    }
    if (learn && !plastic_edges_.empty()) {
        const double modulator = std::tanh(static_cast<double>(reward) - reward_baseline_);
        for (const auto i : plastic_edges_) {
            const auto& edge = genome_.synapses[i];
            const auto& rule = edge.rule;
            const double pre = next_[edge.source]; // State and observation used by act.
            const double post = activations_[edge.target];
            const double trace = rule.trace_decay * double(eligibility_[i]) +
                                 rule.pre_post * pre * post + rule.pre * pre + rule.post * post + rule.offset;
            eligibility_[i] = static_cast<float>(std::clamp(trace, -8.0, 8.0));
            double modulation = modulator;
            if (rule.modulation == Modulation::constant) {
                modulation = 1.0;
            } else if (rule.modulation == Modulation::signed_choice_reward && previous_arm_ == Arm::right) {
                modulation = -modulator;
            }
            const double weight = (1.0 - rule.weight_decay) * weights_[i] +
                                  rule.eta * modulation * eligibility_[i];
            weights_[i] = static_cast<float>(std::clamp(weight, -4.0, 4.0));
        }
        reward_baseline_ += genome_.baseline_rate * (static_cast<double>(reward) - reward_baseline_);
    }
    awaiting_feedback_ = false;
}

void RateNetwork::require_boundary() const {
    if (awaiting_feedback_) {
        throw std::logic_error("finish feedback before the next action or state change");
    }
}

void RateNetwork::reset_lifetime() {
    require_boundary();
    std::ranges::fill(activations_, 0.0F);
    std::ranges::fill(next_, 0.0F);
    std::ranges::fill(eligibility_, 0.0F);
    for (std::size_t i = 0; i < weights_.size(); ++i) {
        weights_[i] = genome_.synapses[i].initial_weight;
    }
    reward_baseline_ = 0.5;
    previous_arm_ = Arm::left;
}

void RateNetwork::reset_plastic_state() {
    require_boundary();
    for (const auto i : plastic_edges_) {
        weights_[i] = genome_.synapses[i].initial_weight;
        eligibility_[i] = 0.0F;
    }
    reward_baseline_ = 0.5;
}

void RateNetwork::scale_recurrence(float gain) {
    require_boundary();
    if (!in(gain, 0.0F, 1.0F)) {
        throw std::invalid_argument("invalid recurrence gain");
    }
    for (auto& activation : std::span(activations_).subspan(genome_.inputs)) {
        activation *= gain;
    }
}

std::array<float, 2> RateNetwork::output() const {
    return {activations_[genome_.motors[0]], activations_[genome_.motors[1]]};
}

void RateNetwork::set_activations(std::span<const float> values) {
    require_boundary();
    if (values.size() != activations_.size() ||
        !std::ranges::all_of(values, [](float x) { return std::isfinite(x); })) {
        throw std::invalid_argument("invalid activation transplant");
    }
    std::ranges::copy(values, activations_.begin());
}

void RateNetwork::set_weights(std::span<const float> values) {
    require_boundary();
    if (values.size() != weights_.size() ||
        !std::ranges::all_of(values, [](float w) { return in(w, -4.0F, 4.0F); })) {
        throw std::invalid_argument("invalid weight transplant");
    }
    std::ranges::copy(values, weights_.begin());
}

} // namespace nbl

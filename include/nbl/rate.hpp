#pragma once

#include "nbl/bandit.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace nbl {

enum class Activation { tanh, linear };
enum class Modulation { constant, reward_baseline, signed_choice_reward };

struct Rule {
    float eta{};
    float trace_decay{};
    float weight_decay{};
    float pre_post{};
    float pre{};
    float post{};
    float offset{1.0F};
    Modulation modulation{Modulation::reward_baseline};
    bool operator==(const Rule&) const = default;
};

struct Unit {
    float bias{};
    float leak{1.0F};
    Activation activation{Activation::tanh};
};

struct Synapse {
    std::uint32_t id;
    std::uint32_t source;
    std::uint32_t target;
    float initial_weight;
    Rule rule{};
};

struct Genome {
    std::uint32_t inputs;
    // Input indices precede the computed units. Edges and motors use the same index space.
    std::vector<Unit> units;
    std::vector<Synapse> synapses;
    std::array<std::uint32_t, 2> motors;
    float baseline_rate{};
};

class RateNetwork {
public:
    explicit RateNetwork(Genome genome);
    Arm act(std::span<const float> input);
    // Omit one synapse in sorted edge order during this forward pass.
    Arm act_without_synapse(std::span<const float> input, std::size_t slot);
    void feedback(bool reward, bool learn = true);
    void reset_lifetime();
    void reset_plastic_state();
    void scale_recurrence(float gain);
    std::array<float, 2> output() const;
    std::span<const float> activations() const { return activations_; }
    std::span<const float> weights() const { return weights_; }
    void set_activations(std::span<const float> values);
    void set_weights(std::span<const float> values);
    std::uint64_t synapse_count() const { return genome_.synapses.size(); }
    std::uint64_t unit_count() const { return genome_.units.size(); }
    std::uint64_t plastic_count() const { return plastic_edges_.size(); }

private:
    Arm act_with_omission(std::span<const float> input, std::size_t omitted);
    void require_boundary() const;
    Genome genome_;
    std::vector<float> activations_;
    std::vector<float> next_;
    std::vector<double> sums_;
    std::vector<float> weights_;
    std::vector<float> eligibility_;
    std::vector<std::size_t> plastic_edges_;
    double reward_baseline_{0.5};
    Arm previous_arm_{Arm::left};
    bool awaiting_feedback_{};
};

} // namespace nbl

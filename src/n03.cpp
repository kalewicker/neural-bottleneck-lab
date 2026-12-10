#include "nbl/n03.hpp"

#include "nbl/rate.hpp"

#include <bit>
#include <cstdint>
#include <optional>
#include <ostream>
#include <stdexcept>

namespace nbl {
namespace {

enum class Edit : std::size_t { identity, residual, invalid };
constexpr std::array edit_names{"identity", "zero-gated residual", "invalid target"};
constexpr std::uint32_t adaptation_examples = 8;
constexpr Unit linear{0.0F, 1.0F, Activation::linear};
constexpr Rule rule{.eta = 0.05F, .pre = 1.0F, .offset = 0.0F,
                    .modulation = Modulation::signed_choice_reward};

Genome founder() {
    // Only the first feature is used for the old skill. The next two are zero on old examples.
    return Genome{3, {linear, linear}, {{0, 0, 3, 1.0F}, {1, 1, 3, 0.0F, rule}}, {3, 4}};
}

Genome propose(const Genome& parent, Edit edit) {
    Genome child = parent;
    if (edit != Edit::identity) {
        child.units.push_back(linear);
        child.synapses.push_back({2, 2, 5, 1.0F});
        // The learned outgoing weight is the residual gate. Its presynaptic feature is nonzero.
        child.synapses.push_back({3, 5, edit == Edit::residual ? 3U : 0U, 0.0F, rule});
    }
    return child;
}

struct Example {
    std::array<float, 3> input;
    Arm target;
};

Example example(float value, bool old, bool parent_has_feature) {
    return {{old ? value : 0.0F, !old && parent_has_feature ? value : 0.0F, old ? 0.0F : value},
            value > 0.0F ? Arm::left : Arm::right};
}

struct Readout {
    std::array<std::uint32_t, 2> warm_outputs;
    std::array<std::uint32_t, 2> outputs;
    bool correct;
    bool operator==(const Readout&) const = default;
};

std::array<std::uint32_t, 2> bits(const RateNetwork& net) {
    const auto y = net.output();
    return {std::bit_cast<std::uint32_t>(y[0]), std::bit_cast<std::uint32_t>(y[1])};
}

Readout present(RateNetwork& net, const Example& sample, bool learn) {
    // Both arms get the same two ticks per example, including the residual's one-tick delay.
    net.act(sample.input);
    const auto warm = bits(net);
    net.feedback(false, false);
    const auto action = net.act(sample.input);
    const auto output = bits(net);
    const bool correct = action == sample.target;
    net.feedback(correct, learn);
    return {warm, output, correct};
}

struct Scores {
    std::uint32_t old{}, acquired{};
};

Scores score(RateNetwork net, bool parent_has_feature) {
    Scores scores{};
    for (const float value : {-0.75F, 0.75F}) {
        scores.old += present(net, example(value, true, parent_has_feature), false).correct;
        scores.acquired += present(net, example(value, false, parent_has_feature), false).correct;
    }
    return scores;
}

void adapt(RateNetwork& net, bool parent_has_feature) {
    for (std::uint32_t i = 0; i < adaptation_examples; ++i) {
        const float value = i % 2 == 0 ? -1.0F : 1.0F;
        present(net, example(value, false, parent_has_feature), true);
    }
}

bool preserves(RateNetwork parent, RateNetwork child, bool parent_has_feature) {
    for (const auto old : {false, true}) {
        for (const float value : {-0.75F, 0.75F}) {
            const auto sample = example(value, old, parent_has_feature);
            if (present(parent, sample, false) != present(child, sample, false)) {
                return false;
            }
        }
    }
    return true;
}

bool retained_gain(Scores before, Scores after) {
    // Both old cases must stay correct and at least one additional new case must be solved.
    return before.old == 2 && after.old == 2 && after.acquired > before.acquired;
}

struct Trial {
    bool valid{}, preserved{}, edit_gain{}, identity_gain{}, gate_learned{};
    std::uint64_t edit_syn_ops{}, identity_syn_ops{};
    std::uint64_t edit_plastic_ops{}, identity_plastic_ops{};
};

Trial compare(const Genome& parent, Edit edit, bool parent_has_feature) {
    RateNetwork unchanged(parent);
    const auto before = score(unchanged, parent_has_feature);
    RateNetwork identity = unchanged;
    adapt(identity, parent_has_feature);
    Trial trial{.identity_gain = retained_gain(before, score(identity, parent_has_feature)),
                .identity_syn_ops = 2 * adaptation_examples * identity.synapse_count(),
                .identity_plastic_ops = adaptation_examples * identity.plastic_count()};
    std::optional<RateNetwork> candidate;
    try {
        candidate.emplace(propose(parent, edit));
    } catch (const std::invalid_argument&) {
        return trial;
    }

    trial.valid = true;
    trial.preserved = preserves(unchanged, *candidate, parent_has_feature);
    adapt(*candidate, parent_has_feature);
    trial.edit_gain = retained_gain(before, score(*candidate, parent_has_feature));
    trial.edit_syn_ops = 2 * adaptation_examples * candidate->synapse_count();
    trial.edit_plastic_ops = adaptation_examples * candidate->plastic_count();
    if (edit == Edit::residual) {
        trial.gate_learned = candidate->weights().back() > 0.0F;
    }
    return trial;
}

} // namespace

bool write_n03_fixture(std::ostream& out) {
    out << "# N03 paired identity-edit fixture\n\n"
        << "The fixed panel uses an authored parent and two contexts. Each valid child and its unchanged "
           "parent clone receive the same eight feedback examples. Every proposal, including the invalid target, "
           "contributes one paired observation. The work columns cover adaptation.\n\n"
        << "| Context | Proposal | Valid | Initial outputs preserved | Child J₁ | Identity J₁ | Paired difference "
           "| Child / identity synapse operations | Child / identity plastic updates |\n"
        << "|---|---|---:|---:|---:|---:|---:|---:|---:|\n";
    bool pass = true;
    const auto parent = founder();
    for (const bool parent_has_feature : {true, false}) {
        int child_gains = 0;
        int identity_gains = 0;
        int valid = 0;
        int preserved = 0;
        for (const auto edit : {Edit::identity, Edit::residual, Edit::invalid}) {
            const auto trial = compare(parent, edit, parent_has_feature);
            const int difference = static_cast<int>(trial.edit_gain) - static_cast<int>(trial.identity_gain);
            out << "| " << (parent_has_feature ? "parent feature active" : "parent feature absent") << " | "
                << edit_names[static_cast<std::size_t>(edit)] << " | " << trial.valid << " | ";
            if (trial.valid) {
                out << trial.preserved;
            } else {
                out << "—";
            }
            out << " | " << trial.edit_gain << " | " << trial.identity_gain << " | " << difference << " | "
                << trial.edit_syn_ops << " / " << trial.identity_syn_ops << " | "
                << trial.edit_plastic_ops << " / " << trial.identity_plastic_ops << " |\n";
            child_gains += static_cast<int>(trial.edit_gain);
            identity_gains += static_cast<int>(trial.identity_gain);
            valid += static_cast<int>(trial.valid);
            preserved += static_cast<int>(trial.preserved);

            const bool expected_gain = edit == Edit::residual || (edit == Edit::identity && parent_has_feature);
            pass &= trial.valid == (edit != Edit::invalid) && trial.preserved == trial.valid &&
                    trial.edit_gain == expected_gain && trial.identity_gain == parent_has_feature &&
                    trial.gate_learned == (edit == Edit::residual);
        }
        out << "| " << (parent_has_feature ? "parent feature active" : "parent feature absent")
            << " | All attempts | " << valid << "/3 | " << preserved << "/" << valid << " valid | "
            << child_gains << "/3 | " << identity_gains << "/3 | "
            << child_gains - identity_gains << "/3 | — | — |\n";
    }
    out << "\nFixture gate **" << (pass ? "PASS" : "FAIL") << "**\n";
    return pass;
}

} // namespace nbl

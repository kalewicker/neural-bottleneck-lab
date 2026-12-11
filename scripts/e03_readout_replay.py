"""Reconstruct the binary32 evidence gate and score a saved choice tape."""

from collections import Counter
from math import tanh
from struct import Struct

from e03_reset_replay import CHOICES, STEPS, bandit_draws, fold, read_bandit_tape, sign_bits, sign_fingerprint
from e03_statistics import require


FLOAT32 = Struct("=f")
UINT32 = Struct("=I")
WINDOW = CHOICES // 4
FIRST = tuple(i for i in range(STEPS) if i % CHOICES < WINDOW)
LAST = tuple(i for i in range(STEPS) if i % CHOICES >= CHOICES - WINDOW)


def f32(value):
    return FLOAT32.unpack(FLOAT32.pack(value))[0]


def gate_value(bits):
    return FLOAT32.unpack(UINT32.pack(bits))[0]


def evidence_states(tape):
    evidence, previous_vote = 0.0, 0
    decay, vote_weight = map(f32, (0.9, 0.1))
    for symbol in tape:
        yield evidence, previous_vote
        evidence = f32(vote_weight * previous_vote + decay * evidence)
        previous_vote = 1 if symbol in (1, 2) else -1


def gate_trace(tape, bits, initial_gain, learn, sham=False):
    gain = initial_gain
    weight_hash = 0
    magnitude = tanh(0.5)
    eta = f32(0.05)
    for symbol, flip, (evidence, _) in zip(tape, bits, evidence_states(tape), strict=True):
        vote = 1 if symbol in (1, 2) else -1
        if learn:
            signed_reward = -vote if sham and flip else vote
            total = gain + eta * (magnitude * signed_reward) * evidence
            gain = f32(max(-4.0, min(4.0, total)))
        gain_bits = UINT32.unpack(FLOAT32.pack(gain))[0]
        weight_hash = fold(weight_hash, gain_bits)
    return gain, {"gate_bits": gain_bits, "gate_trajectory": weight_hash, "changed_weights": int(gain != initial_gain)}


def count_score(tape, mappings, switches):
    good = [symbol // 2 == mappings[step // CHOICES] for step, symbol in enumerate(tape)]
    return Counter(choices=len(good), optimal=sum(good), switch_n=len(switches) * WINDOW,
                   switch_good=sum(sum(good[start:start + WINDOW]) for start in switches))


def draws(seed, panel, life, key, fixed_arm=None):
    mappings, switches, potentials = bandit_draws(seed, panel, life, key, fixed_arm=fixed_arm)
    bits = tuple(sign_bits(seed, panel, life, key))
    return mappings, switches, potentials, bits, sign_fingerprint(bits)


def verify_readout_trial(row, seed, environment, key, initial_bits, neurons, inherited_edges, *,
                         has_gate, learns, sham=False, muted_choices=0):
    mappings, switches, potentials, bits, signs = environment
    tape = read_bandit_tape(row, seed, mappings, potentials, key)
    counts = {
        "choices": STEPS,
        "syn_ops": STEPS * (inherited_edges + 6 if has_gate else inherited_edges) - muted_choices,
        "neuron_ops": STEPS * (neurons + int(has_gate)),
        "plastic_ops": STEPS * (1 if has_gate else inherited_edges) if learns else 0,
        "sign_draws": STEPS if learns else 0,
    }
    if has_gate:
        gain, gate = gate_trace(tape, bits, gate_value(initial_bits), learns, sham)
    else:
        gain, gate = 0.0, {"gate_bits": 0, "gate_trajectory": 0}
        require(0 <= int(row["changed_weights"]) <= inherited_edges, f"invalid inherited weight count at {key}")
    profiles = {"early_choices": len(FIRST), "late_choices": len(LAST),
                "early_suboptimal": sum(tape[i] // 2 != mappings[i // CHOICES] for i in FIRST),
                "late_suboptimal": sum(tape[i] // 2 != mappings[i // CHOICES] for i in LAST)}
    expected = {**counts, **gate, **profiles, "initial_gate_bits": initial_bits, "sign_trajectory": signs if learns else 0}
    for field, value in expected.items():
        require(int(row[field]) == value, f"{field} mismatch at {key}")
    return counts, count_score(tape, mappings, switches), gain

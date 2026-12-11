"""Reconstruct the binary32 evidence gate and score a saved choice tape."""

from collections import Counter
from math import tanh
from struct import Struct

from e03_reset_replay import CHOICES, fold


FLOAT32 = Struct("=f")
UINT32 = Struct("=I")
WINDOW = CHOICES // 4


def f32(value):
    return FLOAT32.unpack(FLOAT32.pack(value))[0]


def gate_value(bits):
    return FLOAT32.unpack(UINT32.pack(bits))[0]


def gate_trace(tape, bits, initial_gain, learn, sham=False):
    gain = initial_gain
    evidence, previous_vote = 0.0, 0
    weight_hash = 0
    magnitude = tanh(0.5)
    eta, decay, vote_weight = map(f32, (0.05, 0.9, 0.1))
    for symbol, flip in zip(tape, bits, strict=True):
        vote = 1 if symbol in (1, 2) else -1
        if learn:
            signed_reward = -vote if sham and flip else vote
            total = gain + eta * (magnitude * signed_reward) * evidence
            gain = f32(max(-4.0, min(4.0, total)))
        gain_bits = UINT32.unpack(FLOAT32.pack(gain))[0]
        weight_hash = fold(weight_hash, gain_bits)
        evidence = f32(vote_weight * previous_vote + decay * evidence)
        previous_vote = vote
    return gain, {"gate_bits": gain_bits, "gate_trajectory": weight_hash, "changed_weights": int(gain != initial_gain)}


def count_score(tape, mappings, switches):
    good = [symbol // 2 == mappings[step // CHOICES] for step, symbol in enumerate(tape)]
    return Counter(choices=len(good), optimal=sum(good), switch_n=len(switches) * WINDOW,
                   switch_good=sum(sum(good[start:start + WINDOW]) for start in switches))

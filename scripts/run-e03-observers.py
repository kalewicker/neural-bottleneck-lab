"""Run the four authored evidence policies on the registered E03 lifetimes."""

import argparse
import csv
from itertools import product
from pathlib import Path
import sys
import tomllib

from e03_reset_replay import ATTENUATION_PANELS, CHOICES, LIFETIMES, assessment_seeds, bandit_draws


POLICIES = ("clipped_count", "stationary", "hazard", "block_clock")


def rollout(policy, potentials):
    tape = []
    evidence = 0
    left, right = 1, 1
    for step, potential in enumerate(potentials):
        if policy == "block_clock" and step % CHOICES == 0:
            left, right = 1, 1
        arm = int(evidence < 0) if policy == "clipped_count" else int(right > left)
        reward = potential[arm]
        tape.append(2 * arm + int(reward))
        vote = arm if reward else 1 - arm
        if policy == "clipped_count":
            evidence = max(-3, min(3, evidence + (1 if vote == 0 else -1)))
        else:
            # Likelihoods have a common denominator of five. The transition has denominator 48.
            if vote == 0:
                left *= 4
            else:
                right *= 4
            if policy == "hazard":
                left, right = 47 * left + right, left + 47 * right
    return tape


def write_cells(manifest, out):
    seeds = assessment_seeds(manifest)
    writer = csv.writer(out, lineterminator="\n")
    writer.writerow(("case", "seed", "panel", "lifetime", "policy", "choices", "suboptimal", "rewards", "feedback_tape"))
    for (case, seed), (panel, panel_key), life in product(enumerate(seeds), ATTENUATION_PANELS.items(), range(LIFETIMES)):
        mappings, _, potentials = bandit_draws(seed, panel, life, panel_key)
        for policy in POLICIES:
            tape = rollout(policy, potentials)
            suboptimal = sum(symbol // 2 != mappings[step // CHOICES] for step, symbol in enumerate(tape))
            writer.writerow((case, seed, panel, life, policy, len(tape), suboptimal,
                             sum(symbol % 2 for symbol in tape), "".join(map(str, tape))))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    args = parser.parse_args()
    write_cells(tomllib.loads(args.manifest.read_text()), sys.stdout)

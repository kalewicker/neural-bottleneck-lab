"""Audit the E03 evidence benchmarks, score saved histories, and derive Bayes references."""

import argparse
from collections import Counter, defaultdict
from fractions import Fraction
from itertools import product
from math import comb
from pathlib import Path
from statistics import mean
import tomllib

from e03_reset_replay import ATTENUATION_PANELS, CHOICES, LIFETIMES, ORIGINS, STEPS, assessment_seeds, bandit_draws
from e03_statistics import index_rows, interval, pp, require, resamples, rows


POLICIES = ("clipped_count", "stationary", "hazard", "block_clock")
ARCHIVED = ("continuous", "frozen", "early_joint", "oracle")
READOUT = "hazard_readout"
WINDOW = CHOICES // 4
HALF = Fraction(1, 2)
CONTRASTS = (
    ("changing", "lifetime", "hazard", "early_joint"),
    ("changing", "lifetime", "hazard", "frozen"),
    ("changing", "lifetime", "hazard", "clipped_count"),
    ("changing", "lifetime", "block_clock", "hazard"),
    ("changing", "first_six", "hazard", "early_joint"),
    ("changing", "first_six", "hazard", "frozen"),
    ("changing", "first_six", "block_clock", "hazard"),
    ("changing", "lifetime", READOUT, "early_joint"),
    ("changing", "first_six", READOUT, "early_joint"),
    ("stable", "lifetime", "hazard", "continuous"),
    ("stable", "lifetime", "hazard", "stationary"),
    ("stable", "lifetime", READOUT, "early_joint"),
)


def predictions(policy, tape):
    if policy == "hazard":
        posterior = HALF
        for symbol in tape:
            yield int(posterior < HALF)
            # 1 and 2 are the two ways to observe a vote for left.
            if symbol in (1, 2):
                posterior = 4 * posterior / (1 + 3 * posterior)
            else:
                posterior = posterior / (4 - 3 * posterior)
            posterior = (1 + 46 * posterior) / 48
        return

    count = 0
    for step, symbol in enumerate(tape):
        if policy == "block_clock" and step % CHOICES == 0:
            count = 0
        yield int(count < 0)
        count += 1 if symbol in (1, 2) else -1
        if policy == "clipped_count":
            count = max(-3, min(3, count))


def read_tape(row, seed, mappings, potentials, key):
    tape = row["feedback_tape"]
    require(row["seed"] == str(seed), f"wrong seed at {key}")
    require(len(tape) == STEPS and all(symbol in "0123" for symbol in tape), f"invalid feedback tape at {key}")
    outcomes = tuple(map(int, tape))
    correct, rewards = 0, 0
    for step, symbol in enumerate(outcomes):
        arm, reward = divmod(symbol, 2)
        require(potentials[step][arm] == reward, f"reward differs from its paired draw at {key}, choice {step}")
        correct += arm == mappings[step // CHOICES]
        rewards += reward
    require((int(row["choices"]), int(row["suboptimal"]), int(row["rewards"])) == (STEPS, STEPS - correct, rewards),
            f"choice tally mismatch at {key}")
    return outcomes


def tally(arms, mappings, switches):
    good = [arm == mappings[step // CHOICES] for step, arm in enumerate(arms)]
    return Counter(lifetime_n=len(good), lifetime_good=sum(good),
                   first_n=len(switches), first_good=sum(good[start] for start in switches),
                   first_six_n=len(switches) * WINDOW,
                   first_six_good=sum(sum(good[start:start + WINDOW]) for start in switches))


def validate(manifest, archived_file, benchmark_file):
    seeds = assessment_seeds(manifest)
    cases = tuple(map(str, range(len(seeds))))
    benchmark = index_rows(rows(benchmark_file), ("case", "panel", "lifetime", "policy"))
    archived = index_rows(rows(archived_file), ("case", "origin", "panel", "lifetime", "condition"))
    schedule = tuple(product(cases, ATTENUATION_PANELS, range(LIFETIMES)))
    expected = {(case, panel, str(life), mode) for (case, panel, life), mode in product(schedule, POLICIES)}
    require(benchmark.keys() == expected, "observer schedule differs from registration")
    totals = defaultdict(Counter)
    counts = Counter()
    for case, panel, life in schedule:
        seed = seeds[int(case)]
        mappings, switches, potentials = bandit_draws(seed, panel, life, ATTENUATION_PANELS[panel])
        key = case, panel, str(life)
        for policy in POLICIES:
            cell = (*key, policy)
            tape = read_tape(benchmark[cell], seed, mappings, potentials, cell)
            played = tuple(symbol // 2 for symbol in tape)
            require(tuple(predictions(policy, tape)) == played, f"policy action mismatch at {cell}")
            totals[case, panel, policy].update(tally(played, mappings, switches))
            counts.update(benchmark_lifetimes=1, benchmark_choices=STEPS)
        for origin in ORIGINS:
            source = case, origin, panel, str(life)
            winner = archived[*source, "early_joint"]["winner"]
            for policy in ARCHIVED:
                cell = (*source, policy)
                row = archived[cell]
                require(row["winner"] == winner, f"archived winner mismatch at {cell}")
                tape = read_tape(row, seed, mappings, potentials, cell)
                totals[case, panel, policy].update(tally((symbol // 2 for symbol in tape), mappings, switches))
                counts.update(archive_lifetimes=1, archive_choices=STEPS)
                if policy == "early_joint":
                    totals[case, panel, READOUT].update(tally(predictions("hazard", tape), mappings, switches))
                    counts.update(readout_choices=STEPS)
    return cases, totals, counts


def map_accuracy(observations):
    # Correct votes follow Binomial(observations, 4/5). Half of tied histories select the better arm.
    numerator = sum(comb(observations, k) * 4 ** k * (2 if 2 * k > observations else 1)
                    for k in range((observations + 1) // 2, observations + 1))
    return Fraction(numerator, 2 * 5 ** observations)


def rate(totals, panel, window):
    n = totals[f"{window}_n"]
    if not n:
        return None
    optimal = Fraction(totals[f"{window}_good"], n)
    return Fraction(1, 5) + Fraction(3, 5) * optimal if panel == "stable" else optimal


def display(value):
    return f"{100 * float(value):.2f}%" if value is not None else "—"


def report(manifest, archived_file, benchmark_file):
    cases, totals, counts = validate(manifest, archived_file, benchmark_file)
    print("# E03 observable evidence benchmark\n")
    for field in ("benchmark_lifetimes", "benchmark_choices", "archive_lifetimes", "archive_choices", "readout_choices"):
        print(f"- {field.replace('_', ' ').capitalize()} {counts[field]:,}")

    modes = (*POLICIES, *ARCHIVED, READOUT)
    changes = ("lifetime", "first", "first_six")
    endpoints = {(case, panel, window, mode): rate(totals[case, panel, mode], panel, window)
                 for case, (panel, window), mode in product(
                     cases, [("changing", window) for window in changes] + [("stable", "lifetime")], modes)}
    columns = [("changing", window) for window in changes] + [("stable", "lifetime")]
    print("\n## Performance by policy\n")
    print("| Policy | Changing full lifetime | First switched choice | First six switched choices | Stable expected reward |")
    print("|---|---:|---:|---:|---:|")
    for mode in modes:
        values = []
        for panel, window in columns:
            present = [endpoints[case, panel, window, mode] for case in cases
                       if endpoints[case, panel, window, mode] is not None]
            values.append(display(mean(present) if present else None))
        print(f"| {mode} | " + " | ".join(values) + " |")

    print("\n## Paired effects in percentage points\n")
    print("| Panel | Window | Contrast | Ancestors | Mean | 95% interval |")
    print("|---|---|---|---:|---:|---:|")
    samples = {}
    for panel, window, treatment, baseline in CONTRASTS:
        pairs = [(endpoints[case, panel, window, treatment], endpoints[case, panel, window, baseline]) for case in cases]
        values = [left - right for left, right in pairs if left is not None and right is not None]
        n = len(values)
        if n not in samples:
            samples[n] = resamples(n) if n else []
        estimate = pp(mean(values)) if n else "—"
        print(f"| {panel} | {window} | {treatment} minus {baseline} | {n} | {estimate} | {interval(values, samples[n])} |")

    print("\n## Exact Bayes references\n")
    block_accuracy = mean(map_accuracy(n) for n in range(CHOICES))
    early_accuracy = mean(map_accuracy(n) for n in range(WINDOW))
    stable_accuracy = mean(map_accuracy(n) for n in range(STEPS))
    print(f"- Changing optimal choices with known block boundaries {display(block_accuracy)}")
    print(f"- First six choices under that same policy {display(early_accuracy)}")
    print(f"- Stable expected reward under the stationary model {display(Fraction(1, 5) + Fraction(3, 5) * stable_accuracy)}")
    print("\n| Prior observations in a fresh block | 0 | 1 | 2 | 3 | 4 | 5 |")
    print("|---|---:|---:|---:|---:|---:|---:|")
    print("| Exact optimal-choice rate | " + " | ".join(display(map_accuracy(n)) for n in range(WINDOW)) + " |")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("archived_cells", type=Path)
    parser.add_argument("benchmark_cells", type=Path)
    args = parser.parse_args()
    report(tomllib.loads(args.manifest.read_text()), args.archived_cells, args.benchmark_cells)

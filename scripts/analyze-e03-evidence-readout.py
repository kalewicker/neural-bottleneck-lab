"""Audit local evidence readout learning on paired E03 winners."""

import argparse
from collections import Counter, defaultdict
from fractions import Fraction
from itertools import product
from pathlib import Path
from statistics import mean
import tomllib

from e03_readout_replay import WINDOW, count_score, gate_trace
from e03_reset_replay import (ATTENUATION_PANELS, CHOICES, LIFETIMES, ORIGINS, STEPS, assessment_seeds,
                              bandit_draws, read_bandit_tape, sign_bits, sign_fingerprint)
from e03_statistics import index_rows, percentile_bounds, pp, require, resamples, rows


MODES = ("frozen", "reward", "sham", "fixed")
ARCHIVED = ("continuous", "early_joint")
KEY = ("case", "origin", "panel", "lifetime", "condition")
FIRST = tuple(step for step in range(STEPS) if step % CHOICES < WINDOW)
LAST = tuple(step for step in range(STEPS) if step % CHOICES >= CHOICES - WINDOW)
IDENTITY_FIELDS = ("choices", "suboptimal", "rewards", "early_choices", "early_suboptimal", "late_choices",
                   "late_suboptimal", "trajectory", "changed_weights", "sign_trajectory", "feedback_tape")
CONTRASTS = (
    ("changing", "reward", "sham"), ("changing", "reward", "frozen"), ("changing", "fixed", "frozen"),
    ("changing", "reward", "fixed"), ("changing", "reward", "early_joint"), ("changing", "reward", "hazard"),
    ("stable", "reward", "continuous"), ("stable", "reward", "frozen"), ("stable", "reward", "sham"),
)


def validate(manifest, archived_file, observer_file, readout_file):
    seeds = assessment_seeds(manifest)
    cases = tuple(map(str, range(len(seeds))))
    neurons = manifest["hidden"] + 2
    inherited_edges = neurons * (3 + manifest["hidden"] // 8)
    archived = index_rows(rows(archived_file), KEY)
    observers = index_rows(rows(observer_file), ("case", "panel", "lifetime", "policy"))
    cells = index_rows(rows(readout_file), KEY)
    expected = {(case, origin, panel, str(life), mode)
                for case, origin, panel, life, mode in product(cases, ORIGINS, ATTENUATION_PANELS,
                                                               range(LIFETIMES), MODES)}
    require(cells.keys() == expected, "evidence readout schedule differs from registration")

    work = Counter()
    scores = defaultdict(Counter)
    gates = defaultdict(list)
    for case, (panel, panel_key), life in product(cases, ATTENUATION_PANELS.items(), range(LIFETIMES)):
        seed = seeds[int(case)]
        mappings, switches, potentials = bandit_draws(seed, panel, life, panel_key)
        bits = tuple(sign_bits(seed, panel, life, panel_key))
        signs = sign_fingerprint(bits)
        observer_key = case, panel, str(life), "hazard"
        observer = read_bandit_tape(observers[observer_key], seed, mappings, potentials, observer_key)
        scores[case, panel, "hazard"].update(count_score(observer, mappings, switches))

        for origin in ORIGINS:
            source = case, origin, panel, str(life)
            parent = archived[*source, "frozen"]
            frozen = cells[*source, "frozen"]
            require(all(frozen[field] == parent[field] for field in IDENTITY_FIELDS),
                    f"frozen readout changed the parent trajectory at {source}")
            for mode in ARCHIVED:
                key = (*source, mode)
                row = archived[key]
                require(row["winner"] == parent["winner"], f"wrong archived winner at {key}")
                tape = read_bandit_tape(row, seed, mappings, potentials, key)
                scores[case, panel, mode].update(count_score(tape, mappings, switches))
            for mode in MODES:
                key = (*source, mode)
                row = cells[key]
                require(row["winner"] == parent["winner"], f"wrong edited winner at {key}")
                require(row["first_two"] == frozen["first_two"] and row["feedback_tape"][:2] == frozen["feedback_tape"][:2],
                        f"premature two-choice output change at {key}")
                if mode != "fixed":
                    require(row["first_three"] == frozen["first_three"] and
                            row["feedback_tape"][:3] == frozen["feedback_tape"][:3],
                            f"premature three-choice output change at {key}")
                tape = read_bandit_tape(row, seed, mappings, potentials, key)
                learning = mode in ("reward", "sham")
                gain, gate = gate_trace(tape, bits, 2.0 if mode == "fixed" else 0.0, learning, mode == "sham")
                counts = {"choices": STEPS, "syn_ops": STEPS * (inherited_edges + 6), "neuron_ops": STEPS * (neurons + 1),
                          "plastic_ops": STEPS if learning else 0, "sign_draws": STEPS if learning else 0}
                good = [symbol // 2 == mappings[step // CHOICES] for step, symbol in enumerate(tape)]
                windows = {"early_choices": len(FIRST), "early_suboptimal": len(FIRST) - sum(good[i] for i in FIRST),
                           "late_choices": len(LAST), "late_suboptimal": len(LAST) - sum(good[i] for i in LAST)}
                for field, value in {**gate, **counts, **windows, "sign_trajectory": signs if learning else 0}.items():
                    require(int(row[field]) == value, f"{field} mismatch at {key}")
                scores[case, panel, mode].update(count_score(tape, mappings, switches))
                work.update(counts)
                gates[panel, mode].append(gain)
    return cases, scores, work, gates


def endpoint(tally, panel):
    optimal = Fraction(tally["optimal"], tally["choices"])
    return optimal if panel == "changing" else Fraction(1, 5) + Fraction(3, 5) * optimal


def report(manifest, archived_file, observer_file, readout_file):
    cases, scores, work, gates = validate(manifest, archived_file, observer_file, readout_file)
    print("# E03 local evidence readout diagnosis\n")
    print(f"Validated {work['choices'] // STEPS:,} edited lifetimes, including "
          f"{len(gates['changing', 'frozen']) + len(gates['stable', 'frozen']):,} exact frozen-parent controls.\n")
    for field in ("choices", "syn_ops", "neuron_ops", "plastic_ops", "sign_draws"):
        print(f"- {field.replace('_', ' ').capitalize()} {work[field]:,}")

    endpoints = {(case, panel, mode): endpoint(scores[case, panel, mode], panel)
                 for case, panel, mode in product(cases, ATTENUATION_PANELS, (*MODES, *ARCHIVED, "hazard"))}
    print("\n## Policy performance\n")
    print("| Policy | Changing optimal choices | First six switched choices | Stable expected reward |")
    print("|---|---:|---:|---:|")
    for mode in (*MODES, *ARCHIVED, "hazard"):
        changing = mean(endpoints[case, "changing", mode] for case in cases)
        stable = mean(endpoints[case, "stable", mode] for case in cases)
        windows = [scores[case, "changing", mode] for case in cases]
        early = [Fraction(row["switch_good"], row["switch_n"]) for row in windows if row["switch_n"]]
        early_rate = f"{100 * float(mean(early)):.2f}%" if early else "—"
        print(f"| {mode} | {100 * float(changing):.2f}% | {early_rate} | {100 * float(stable):.2f}% |")

    print("\n## Paired effects in percentage points\n")
    print("| Panel | Contrast | Ancestors | Mean | 95% interval |")
    print("|---|---|---:|---:|---:|")
    samples = resamples(len(cases))
    effects, limits = {}, {}
    for panel, policy, baseline in CONTRASTS:
        differences = [endpoints[case, panel, policy] - endpoints[case, panel, baseline] for case in cases]
        contrast = panel, policy, baseline
        estimate = effects[contrast] = mean(differences)
        bounds = limits[contrast] = percentile_bounds(differences, samples)
        display = f"[{pp(bounds[0])}, {pp(bounds[1])}]" if bounds else "—"
        print(f"| {panel} | {policy} minus {baseline} | {len(cases)} | {pp(estimate)} | {display} |")

    reward_sham = "changing", "reward", "sham"
    sham_interval = limits[reward_sham]
    checks = (
        ("Changing gain over sham is at least 5 pp", effects[reward_sham] >= Fraction(1, 20)),
        ("Changing reward-minus-sham interval has a positive lower bound", sham_interval and sham_interval[0] > 0),
        ("Changing gain over frozen is at least 5 pp", effects["changing", "reward", "frozen"] >= Fraction(1, 20)),
        ("Stable difference from continuous is at least −3 pp",
         effects["stable", "reward", "continuous"] >= Fraction(-3, 100)),
    )
    print("\n## Development screen\n")
    for label, passed in checks:
        print(f"- {label} — {'pass' if passed else 'fail'}")

    print("\n## Terminal gate state\n")
    print("| Panel | Policy | Mean gate | Positive gates | Lifetimes |")
    print("|---|---|---:|---:|---:|")
    for panel, mode in product(ATTENUATION_PANELS, MODES):
        gains = gates[panel, mode]
        print(f"| {panel} | {mode} | {mean(gains):.4f} | {sum(x > 0 for x in gains):,} | {len(gains):,} |")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("archived_cells", type=Path)
    parser.add_argument("observer_cells", type=Path)
    parser.add_argument("readout_cells", type=Path)
    args = parser.parse_args()
    report(tomllib.loads(args.manifest.read_text()), args.archived_cells, args.observer_cells, args.readout_cells)

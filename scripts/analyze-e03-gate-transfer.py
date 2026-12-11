"""Audit the E03 donor replays and transfer of a single learned gate."""

import argparse
from collections import Counter, defaultdict
from fractions import Fraction
from itertools import product
from pathlib import Path
from statistics import mean
import tomllib

from e03_readout_replay import WINDOW, count_score, gate_trace, gate_value
from e03_reset_replay import (ATTENUATION_PANELS, CHOICES, GATE_TRANSFER_PANELS, LIFETIMES, ORIGINS, STEPS,
                              assessment_seeds, bandit_draws, read_bandit_tape, sign_bits, sign_fingerprint)
from e03_statistics import index_rows, percentile_bounds, pp, require, resamples, rows


DONORS = ("reward", "sham")
MODES = ("zero_frozen", "zero_learning", "reward_frozen", "reward_learning", "sham_frozen", "fixed", "continuous")
KEY = ("case", "origin", "panel", "lifetime", "condition")
FIRST = tuple(i for i in range(STEPS) if i % CHOICES < WINDOW)
LAST = tuple(i for i in range(STEPS) if i % CHOICES >= CHOICES - WINDOW)
FIXED_GAIN = 0x40000000
CONTRASTS = (
    ("reward_frozen", "sham_frozen"), ("reward_frozen", "zero_frozen"), ("reward_frozen", "zero_learning"),
    ("reward_learning", "reward_frozen"), ("reward_learning", "zero_learning"), ("reward_frozen", "fixed"),
    ("fixed", "zero_frozen"), ("reward_frozen", "continuous"),
)


def draws(seed, panel, life, key, fixed_arm=None):
    mappings, switches, potentials = bandit_draws(seed, panel, life, key, fixed_arm=fixed_arm)
    bits = tuple(sign_bits(seed, panel, life, key))
    return mappings, switches, potentials, bits, sign_fingerprint(bits)


def validate_trial(row, seed, environment, key, initial_bits, neurons, inherited_edges):
    mappings, switches, potentials, bits, signs = environment
    mode = key[-1]
    has_gate = mode != "continuous"
    learns = mode in (*DONORS, "zero_learning", "reward_learning", "continuous")
    tape = read_bandit_tape(row, seed, mappings, potentials, key)
    counts = {
        "choices": STEPS,
        "syn_ops": STEPS * (inherited_edges + 6 if has_gate else inherited_edges),
        "neuron_ops": STEPS * (neurons + int(has_gate)),
        "plastic_ops": STEPS * (1 if has_gate else inherited_edges) if learns else 0,
        "sign_draws": STEPS if learns else 0,
    }
    if has_gate:
        gain, gate = gate_trace(tape, bits, gate_value(initial_bits), learns, mode == "sham")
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


def validate(manifest, readout_file, transfer_file):
    seeds = assessment_seeds(manifest)
    cases = tuple(map(str, range(len(seeds))))
    neurons = manifest["hidden"] + 2
    edges = neurons * (3 + manifest["hidden"] // 8)
    archived = index_rows(rows(readout_file), KEY)
    cells = index_rows(rows(transfer_file), KEY)
    schedule = tuple(product(cases, ORIGINS, map(str, range(LIFETIMES))))
    conditions_by_panel = {"donor": DONORS, **dict.fromkeys(GATE_TRANSFER_PANELS, MODES)}
    expected = {(case, origin, panel, life, mode)
                for (case, origin, life), (panel, modes) in product(schedule, conditions_by_panel.items())
                for mode in modes}
    require(cells.keys() == expected, "gate transfer schedule differs from registration")

    work = {"donor": Counter(), "target": Counter()}
    scores = defaultdict(Counter)
    gains = defaultdict(list)
    for case, life in product(cases, range(LIFETIMES)):
        seed = seeds[int(case)]
        donor_environment = draws(seed, "stable", life, ATTENUATION_PANELS["stable"])
        reversed_arm = 1 - (seed & 1)
        target_environments = {
            "changing": draws(seed, "changing", life, GATE_TRANSFER_PANELS["changing"]),
            "stable": draws(seed, "stable", life, GATE_TRANSFER_PANELS["stable"], fixed_arm=reversed_arm),
        }
        for origin in ORIGINS:
            donors = {}
            winner = archived[case, origin, "stable", str(life), "reward"]["winner"]
            for mode in DONORS:
                key = case, origin, "donor", str(life), mode
                row = cells[key]
                saved = archived[case, origin, "stable", str(life), mode]
                require(row["winner"] == winner and all(row[field] == value for field, value in saved.items()
                                                        if field != "panel"), f"donor replay mismatch at {key}")
                counts, _, gain = validate_trial(row, seed, donor_environment, key, 0, neurons, edges)
                donors[mode] = int(row["gate_bits"])
                work["donor"].update(counts)
                gains["donor", mode].append((0.0, gain))
            starts = {"zero_frozen": 0, "zero_learning": 0, "reward_frozen": donors["reward"],
                      "reward_learning": donors["reward"], "sham_frozen": donors["sham"], "fixed": FIXED_GAIN,
                      "continuous": 0}
            for panel, environment in target_environments.items():
                source = case, origin, panel, str(life)
                cohort = {mode: cells[*source, mode] for mode in MODES}
                identity = cohort["zero_frozen"]
                for mode, row in cohort.items():
                    key = (*source, mode)
                    require(row["winner"] == winner, f"wrong target winner at {key}")
                    if mode != "continuous":
                        require(row["first_two"] == identity["first_two"] and
                                row["feedback_tape"][:2] == identity["feedback_tape"][:2],
                                f"target diverged before gate evidence at {key}")
                    if mode in ("zero_learning", "reward_learning"):
                        frozen = cohort[mode.replace("learning", "frozen")]
                        require(row["first_three"] == frozen["first_three"] and
                                row["feedback_tape"][:3] == frozen["feedback_tape"][:3],
                                f"learning changed a protected prefix at {key}")
                    counts, score, terminal = validate_trial(row, seed, environment, key, starts[mode], neurons, edges)
                    work["target"].update(counts)
                    scores[case, panel, mode].update(score)
                    if mode != "continuous":
                        gains[panel, mode].append((gate_value(starts[mode]), terminal))
    return cases, work, scores, gains


def endpoint(tally, panel):
    accuracy = Fraction(tally["optimal"], tally["choices"])
    return accuracy if panel == "changing" else Fraction(1, 5) + Fraction(3, 5) * accuracy


def report(manifest, readout_file, transfer_file):
    cases, work, scores, gains = validate(manifest, readout_file, transfer_file)
    print("# E03 learned gate transfer diagnosis\n")
    donors, targets = (work[role]["choices"] // STEPS for role in ("donor", "target"))
    print(f"Verified {donors:,} archived donors and {targets:,} fresh target lifetimes across {len(cases)} ancestors.\n")
    print("| Work | Donor replay | Targets | Total |")
    print("|---|---:|---:|---:|")
    for field in ("choices", "syn_ops", "neuron_ops", "plastic_ops", "sign_draws"):
        baseline, target = (work[role][field] for role in ("donor", "target"))
        print(f"| {field.replace('_', ' ')} | {baseline:,} | {target:,} | {baseline + target:,} |")

    endpoints = {(case, panel, mode): endpoint(scores[case, panel, mode], panel)
                 for case, panel, mode in product(cases, GATE_TRANSFER_PANELS, MODES)}
    print("\n## Target performance\n")
    print("| Policy | Changing optimal choices | First six switched choices | Reversed stable expected reward |")
    print("|---|---:|---:|---:|")
    for mode in MODES:
        changing, stable = (mean(endpoints[case, panel, mode] for case in cases) for panel in GATE_TRANSFER_PANELS)
        windows = [scores[case, "changing", mode] for case in cases]
        early = [Fraction(row["switch_good"], row["switch_n"]) for row in windows if row["switch_n"]]
        early_rate = f"{100 * float(mean(early)):.2f}%" if early else "—"
        print(f"| {mode} | {100 * float(changing):.2f}% | {early_rate} | {100 * float(stable):.2f}% |")

    print("\n## Paired effects in percentage points\n")
    print("| Panel | Contrast | Ancestors | Mean | 95% interval |")
    print("|---|---|---:|---:|---:|")
    samples = resamples(len(cases))
    effects, intervals = {}, {}
    for panel, (treatment, control) in product(GATE_TRANSFER_PANELS, CONTRASTS):
        values = [endpoints[case, panel, treatment] - endpoints[case, panel, control] for case in cases]
        key = panel, treatment, control
        estimate = effects[key] = mean(values)
        bounds = intervals[key] = percentile_bounds(values, samples)
        display = f"[{pp(bounds[0])}, {pp(bounds[1])}]" if bounds else "—"
        print(f"| {panel} | {treatment} minus {control} | {len(cases)} | {pp(estimate)} | {display} |")

    reward_sham = "changing", "reward_frozen", "sham_frozen"
    limits = intervals[reward_sham]
    checks = (
        ("Changing transfer gain over sham is at least 5 pp", effects[reward_sham] >= Fraction(1, 20)),
        ("Changing transfer-minus-sham interval has a positive lower bound", limits and limits[0] > 0),
        ("Changing transfer gain over zero frozen is at least 5 pp",
         effects["changing", "reward_frozen", "zero_frozen"] >= Fraction(1, 20)),
        ("Reversed stable difference from continuous is at least −3 pp",
         effects["stable", "reward_frozen", "continuous"] >= Fraction(-3, 100)),
    )
    print("\n## Development screen for frozen reward transfer\n")
    for label, passed in checks:
        print(f"- {label} — {'pass' if passed else 'fail'}")

    print("\n## Initial and terminal gate values\n")
    print("| Panel | Policy | Mean initial | Mean terminal | Lifetimes |")
    print("|---|---|---:|---:|---:|")
    keys = [("donor", mode) for mode in DONORS]
    keys.extend(product(GATE_TRANSFER_PANELS, ("reward_frozen", "reward_learning", "zero_learning", "sham_frozen")))
    for panel, mode in keys:
        initial, terminal = zip(*gains[panel, mode], strict=True)
        print(f"| {panel} | {mode} | {mean(initial):.4f} | {mean(terminal):.4f} | {len(initial):,} |")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("readout_cells", type=Path)
    parser.add_argument("transfer_cells", type=Path)
    args = parser.parse_args()
    report(tomllib.loads(args.manifest.read_text()), args.readout_cells, args.transfer_cells)

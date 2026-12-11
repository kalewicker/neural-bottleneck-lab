"""Verify E03 gate muting schedules and score their matched target lifetimes."""

import argparse
from collections import Counter, defaultdict
from fractions import Fraction
from itertools import product
from pathlib import Path
from statistics import mean
import tomllib

from e03_readout_replay import WINDOW, draws, evidence_states, verify_readout_trial
from e03_reset_replay import (ATTENUATION_PANELS, GATE_ROUTING_PANELS, LIFETIMES, ORIGINS, STEPS, assessment_seeds,
                              rotation_offset)
from e03_statistics import index_rows, percentile_bounds, pp, require, resamples, rows


MODES = ("zero_frozen", "always", "conflict", "yoked", "oracle", "continuous")
KEY = ("case", "origin", "panel", "lifetime", "condition")
CONTRASTS = (
    ("changing", "first_six", "conflict", "always"),
    ("changing", "first_six", "conflict", "yoked"),
    ("changing", "first_six", "conflict", "zero_frozen"),
    ("changing", "first_six", "oracle", "always"),
    ("changing", "first_six", "oracle", "zero_frozen"),
    ("changing", "lifetime", "conflict", "always"),
    ("changing", "lifetime", "conflict", "zero_frozen"),
    ("changing", "lifetime", "conflict", "yoked"),
    ("changing", "lifetime", "oracle", "always"),
    ("changing", "lifetime", "always", "zero_frozen"),
    ("stable", "lifetime", "conflict", "always"),
    ("stable", "lifetime", "conflict", "continuous"),
    ("stable", "lifetime", "conflict", "yoked"),
)


def derived_masks(cohort, switches, offset):
    tape = cohort["conflict"]["feedback_tape"]
    require(len(tape) == STEPS and all(symbol in "0123" for symbol in tape), "invalid conflict feedback tape")
    conflict = "".join(str(int(evidence * vote < 0)) for evidence, vote in evidence_states(map(int, tape)))
    oracle = ["0"] * STEPS
    for start in switches:
        oracle[start:start + WINDOW] = ["1"] * WINDOW
    yoked = conflict[0] + conflict[-offset:] + conflict[1:-offset]
    return {"conflict": conflict, "oracle": "".join(oracle), "yoked": yoked}


def check_mask(row, mask, key, offset=0):
    require(row["mute_tape"] == mask, f"mute tape mismatch at {key}")
    mode = key[-1]
    muted = mask.count("1")
    expected = {"muted_choices": muted, "conflict_checks": STEPS if mode == "conflict" else 0,
                "schedule_draws": int(mode == "yoked"), "mute_offset": offset if mode == "yoked" else 0}
    for field, target in expected.items():
        require(int(row[field]) == target, f"{field} mismatch at {key}")
    return expected


def validate(manifest, readout_file, routing_file):
    seeds = assessment_seeds(manifest)
    cases = tuple(map(str, range(len(seeds))))
    neurons = manifest["hidden"] + 2
    edges = neurons * (3 + manifest["hidden"] // 8)
    archived = index_rows(rows(readout_file), KEY)
    cells = index_rows(rows(routing_file), KEY)
    conditions = {"donor": ("reward",), **dict.fromkeys(GATE_ROUTING_PANELS, MODES)}
    sources = tuple(product(cases, ORIGINS, map(str, range(LIFETIMES))))
    expected = {(case, origin, panel, life, mode)
                for (case, origin, life), (panel, modes) in product(sources, conditions.items()) for mode in modes}
    require(cells.keys() == expected, "gate routing schedule differs from registration")

    work = {"donor": Counter(), "target": Counter()}
    scores = defaultdict(Counter)
    coverage = defaultdict(Counter)
    for case, life in product(cases, range(LIFETIMES)):
        seed = seeds[int(case)]
        donor_environment = draws(seed, "stable", life, ATTENUATION_PANELS["stable"])
        environments = {
            panel: draws(seed, panel, life, key, fixed_arm=1 - (seed & 1) if panel == "stable" else None)
            for panel, key in GATE_ROUTING_PANELS.items()
        }
        offsets = {panel: rotation_offset(seed, key, life) for panel, key in GATE_ROUTING_PANELS.items()}
        for origin in ORIGINS:
            source = case, origin, "donor", str(life), "reward"
            donor = cells[source]
            saved = archived[case, origin, "stable", str(life), "reward"]
            require(all(donor[field] == value for field, value in saved.items() if field != "panel"),
                    f"donor replay mismatch at {source}")
            mask_work = check_mask(donor, "", source)
            counts, _, _ = verify_readout_trial(donor, seed, donor_environment, source, 0, neurons, edges,
                                                has_gate=True, learns=True)
            work["donor"].update({**counts, **mask_work})
            initial = int(donor["gate_bits"])
            for panel, environment in environments.items():
                switches = environment[1]
                key = case, origin, panel, str(life)
                cohort = {mode: cells[*key, mode] for mode in MODES}
                always = cohort["always"]
                masks = derived_masks(cohort, switches, offsets[panel])
                for mode, row in cohort.items():
                    cell = (*key, mode)
                    mask = masks.get(mode, "")
                    extra = check_mask(row, mask, cell, offsets[panel])
                    require(row["winner"] == donor["winner"], f"wrong target winner at {cell}")
                    if mode != "continuous":
                        require(row["first_two"] == always["first_two"] and
                                row["feedback_tape"][:2] == always["feedback_tape"][:2],
                                f"protected two-choice prefix changed at {cell}")
                    if mode in masks:
                        first = mask.find("1")
                        if first == -1:
                            require(row["trajectory"] == always["trajectory"] and
                                    row["feedback_tape"] == always["feedback_tape"], f"unmuted trajectory differs at {cell}")
                        else:
                            require(row["feedback_tape"][:first] == always["feedback_tape"][:first],
                                    f"choice changed before its first mute at {cell}")
                    start = 0 if mode in ("zero_frozen", "continuous") else initial
                    counts, score, _ = verify_readout_trial(
                        row, seed, environment, cell, start, neurons, edges, has_gate=mode != "continuous",
                        learns=mode == "continuous", muted_choices=extra["muted_choices"])
                    scores[case, panel, mode].update(score)
                    work["target"].update({**counts, **extra})
                    coverage[panel, mode].update(choices=STEPS, muted=extra["muted_choices"], switches=len(switches),
                                                  covered=sum("1" in mask[i:i + WINDOW] for i in switches))
    return cases, work, scores, coverage


def endpoint(tally, panel, window="lifetime"):
    if window == "first_six":
        return Fraction(tally["switch_good"], tally["switch_n"]) if tally["switch_n"] else None
    accuracy = Fraction(tally["optimal"], tally["choices"])
    return accuracy if panel == "changing" else Fraction(1, 5) + Fraction(3, 5) * accuracy


def report(manifest, readout_file, routing_file):
    cases, work, scores, coverage = validate(manifest, readout_file, routing_file)
    print("# E03 transferred gate routing diagnosis\n")
    print(f"Verified {work['donor']['choices'] // STEPS:,} archived donors and "
          f"{work['target']['choices'] // STEPS:,} target lifetimes across {len(cases)} ancestors.\n")
    print("| Work | Donor replay | Targets | Total |")
    print("|---|---:|---:|---:|")
    for field in ("choices", "syn_ops", "neuron_ops", "plastic_ops", "sign_draws",
                  "muted_choices", "conflict_checks", "schedule_draws"):
        source, target = (work[role][field] for role in ("donor", "target"))
        print(f"| {field.replace('_', ' ')} | {source:,} | {target:,} | {source + target:,} |")

    print("\n## Target performance\n")
    print("| Policy | Changing optimal choices | First six switched choices | Reversed stable expected reward |")
    print("|---|---:|---:|---:|")
    columns = (("changing", "lifetime"), ("changing", "first_six"), ("stable", "lifetime"))
    endpoints = {(case, panel, window, mode): endpoint(scores[case, panel, mode], panel, window)
                 for case, (panel, window), mode in product(cases, columns, MODES)}
    for mode in MODES:
        values = []
        for panel, window in columns:
            observed = [endpoints[case, panel, window, mode] for case in cases
                        if endpoints[case, panel, window, mode] is not None]
            values.append(f"{float(100 * mean(observed)):.2f}%" if observed else "—")
        print(f"| {mode} | " + " | ".join(values) + " |")

    print("\n## Paired effects in percentage points\n")
    print("| Panel | Window | Contrast | Ancestors | Effect | 95% interval |")
    print("|---|---|---|---:|---:|---:|")
    samples, effects, intervals = {}, {}, {}
    for panel, window, treatment, baseline in CONTRASTS:
        pairs = [(endpoints[case, panel, window, treatment], endpoints[case, panel, window, baseline]) for case in cases]
        values = [left - right for left, right in pairs if left is not None and right is not None]
        n = len(values)
        if n not in samples:
            samples[n] = resamples(n) if n else []
        key = panel, window, treatment, baseline
        estimate = effects[key] = mean(values) if n else None
        bounds = intervals[key] = percentile_bounds(values, samples[n])
        displayed = f"[{pp(bounds[0])}, {pp(bounds[1])}]" if bounds else "—"
        print(f"| {panel} | {window} | {treatment} minus {baseline} | {n} | "
              f"{pp(estimate) if estimate is not None else '—'} | {displayed} |")

    early = "changing", "first_six", "conflict"
    early_gain = effects[*early, "always"]
    early_bounds = intervals[*early, "always"]
    timing_bounds = intervals[*early, "yoked"]
    checks = (
        ("First-six gain over always-on is at least 5 pp", early_gain is not None and early_gain >= Fraction(1, 20)),
        ("First-six gain over always-on has a positive lower bound", early_bounds and early_bounds[0] > 0),
        ("First-six gain over the yoke has a positive lower bound", timing_bounds and timing_bounds[0] > 0),
        ("Changing lifetime gain over zero frozen is at least 5 pp",
         effects["changing", "lifetime", "conflict", "zero_frozen"] >= Fraction(1, 20)),
        ("Reversed stable difference from always-on is at least −3 pp",
         effects["stable", "lifetime", "conflict", "always"] >= Fraction(-3, 100)),
    )
    print("\n## Development screen")
    for label, passed in checks:
        print(f"- {label} — {'pass' if passed else 'fail'}")

    print("\n## Mask frequency\n")
    print("| Policy | Changing muted choices | Switches with a mute in the first six | Stable mutes per 1,000 choices |")
    print("|---|---:|---:|---:|")
    for mode in ("conflict", "yoked", "oracle"):
        changing, stable = (coverage[panel, mode] for panel in GATE_ROUTING_PANELS)
        print(f"| {mode} | {changing['muted']:,} | {changing['covered']:,}/{changing['switches']:,} | "
              f"{1000 * stable['muted'] / stable['choices']:.2f} |")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("readout_cells", type=Path)
    parser.add_argument("routing_cells", type=Path)
    args = parser.parse_args()
    report(tomllib.loads(args.manifest.read_text()), args.readout_cells, args.routing_cells)

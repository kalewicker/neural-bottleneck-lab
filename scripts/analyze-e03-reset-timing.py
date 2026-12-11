"""Audit matched E03 reset schedules and locate their early-switch errors."""

import argparse
from collections import Counter, defaultdict
from fractions import Fraction
from itertools import combinations, product
from pathlib import Path
from statistics import mean, median
import tomllib

from e03_reset_replay import (BLOCKS, CHOICES, LIFETIMES, ORIGINS, RECURRENCE_PANELS, STEPS, panel_tape,
                              uncertainty_steps)
from e03_statistics import index_rows, interval, pp, require, resamples, rows


SOURCE = "early_recurrence"
CONDITIONS = (SOURCE, "advanced", "matched", "matched_advanced", "oracle")
REFERENCES = ("continuous", "frozen")
KEY = ("case", "origin", "panel", "condition", "lifetime")
QUARTER = CHOICES // 4
FIRST = tuple(i for i in range(STEPS) if i % CHOICES < QUARTER)
LAST = tuple(i for i in range(STEPS) if i % CHOICES >= CHOICES - QUARTER)
PHASES = ("Initial block", "Repeat blocks", "Switch first six before reset", "Switch first six after reset",
          "Remaining switch choices")
CONTRASTS = (
    ("Advance matched resets", ("advanced",), (SOURCE,)),
    ("Remove unmatched resets", ("matched",), (SOURCE,)),
    ("Remove unmatched resets after advancing", ("matched_advanced",), ("advanced",)),
    ("Advance after removing unmatched resets", ("matched_advanced",), ("matched",)),
    ("Timing and removal interaction", ("matched_advanced", SOURCE), ("matched", "advanced")),
    ("Add switches with no matched reset", ("oracle",), ("matched_advanced",)),
    ("Full oracle gain", ("oracle",), (SOURCE,)),
    ("Advanced minus frozen", ("advanced",), ("frozen",)),
    ("Matched advanced minus frozen", ("matched_advanced",), ("frozen",)),
)


def replay_schedule(resets, switches):
    links = {}
    for start in switches:
        matching = [step for step in resets if start <= step < start + CHOICES // 2]
        if matching:
            links[start] = min(matching)
    unmatched = set(resets).difference(links.values())
    schedules = {
        SOURCE: resets,
        "advanced": sorted(unmatched.union(links)),
        "matched": sorted(links.values()),
        "matched_advanced": sorted(links),
        "oracle": switches,
    }
    require(len(schedules["advanced"]) == len(resets), "advancing a reset changed the reset count")
    return schedules, links


def read_tape(row, mappings, potentials, key):
    tape = row["feedback_tape"]
    require(len(tape) == STEPS and all(symbol in "0123" for symbol in tape), f"invalid tape at {key}")
    outcomes = tuple(map(int, tape))
    optimal = []
    for step, symbol in enumerate(outcomes):
        arm, reward = divmod(symbol, 2)
        require(reward == potentials[step][arm], f"reward draw mismatch at {key}, step {step}")
        optimal.append(arm == mappings[step // CHOICES])
    expected = {"choices": STEPS, "suboptimal": STEPS - sum(optimal), "rewards": sum(x % 2 for x in outcomes),
                "early_choices": len(FIRST), "late_choices": len(LAST),
                "early_suboptimal": len(FIRST) - sum(optimal[i] for i in FIRST),
                "late_suboptimal": len(LAST) - sum(optimal[i] for i in LAST)}
    for field, target in expected.items():
        require(int(row[field]) == target, f"{field} mismatch at {key}")
    return outcomes, optimal


def phase_counts(phases, source, frozen, switches, links):
    for step, (source_good, frozen_good) in enumerate(zip(source, frozen)):
        start = step - step % CHOICES
        if start == 0:
            phase = PHASES[0]
        elif start not in switches:
            phase = PHASES[1]
        elif step < start + QUARTER:
            phase = PHASES[2] if step < links.get(start, STEPS) else PHASES[3]
        else:
            phase = PHASES[4]
        phases[phase].update(choices=1, source=source_good, frozen=frozen_good)


def validate(manifest, recurrence_file, timing_file):
    seeds = tuple(manifest["seeds"])
    cases = tuple(map(str, range(len(seeds))))
    require(seeds and len(set(seeds)) == len(seeds), "invalid seed panel")
    require((manifest["blocks"], manifest["choices"], manifest["assessment_lifetimes"],
             manifest["stable_assessment_lifetimes"]) == (BLOCKS, CHOICES, LIFETIMES, LIFETIMES),
            "archive geometry differs from the timing protocol")
    neurons = manifest["hidden"] + 2
    edges = neurons * (3 + manifest["hidden"] // 8)
    archived = index_rows(rows(recurrence_file), KEY)
    trials = index_rows(rows(timing_file), KEY)
    sources = tuple(product(cases, ORIGINS, RECURRENCE_PANELS))
    expected = {(*source, mode, str(life)) for source, mode, life in product(sources, CONDITIONS, range(LIFETIMES))}
    require(trials.keys() == expected, "timing schedule differs from registration")

    phases = {phase: Counter() for phase in PHASES}
    results = defaultdict(Counter)
    work = Counter()
    diagnostics = {panel: Counter() for panel in RECURRENCE_PANELS}
    lags = []
    for case, (panel, panel_key), life in product(cases, RECURRENCE_PANELS.items(), range(LIFETIMES)):
        seed = seeds[int(case)]
        mappings, switches, potentials, signs = panel_tape(seed, panel, life, panel_key)
        early_switch_steps = [step for start in switches for step in range(start, start + QUARTER)]
        for origin in ORIGINS:
            key = case, origin, panel
            saved = {mode: archived[*key, mode, str(life)] for mode in (SOURCE, "oracle", *REFERENCES)}
            cohort = {mode: trials[*key, mode, str(life)] for mode in CONDITIONS}
            for control in (SOURCE, "oracle"):
                require(cohort[control] == saved[control], f"archive {control} replay differs at {(*key, life)}")
            outcomes, observed = read_tape(saved[SOURCE], mappings, potentials, (*key, life, SOURCE))
            schedules, links = replay_schedule(uncertainty_steps(outcomes), switches)
            schedules.update({mode: [] for mode in REFERENCES})
            diagnostics[panel].update(switches=len(switches), matched=len(links),
                                      unmatched=len(schedules[SOURCE]) - len(links),
                                      moved=sum(start != stop for start, stop in links.items()))
            lags.extend(stop - start for start, stop in links.items())
            records = {**cohort, **{mode: saved[mode] for mode in REFERENCES}}
            for mode, row in records.items():
                cell = (*key, life, mode)
                require(row["winner"] == saved[SOURCE]["winner"] and int(row["seed"]) == seed,
                        f"wrong winner or seed at {cell}")
                plan = schedules[mode]
                require(row["reset_steps"] == "|".join(map(str, plan)), f"reset schedule mismatch at {cell}")
                optimal = observed if mode == SOURCE else read_tape(row, mappings, potentials, cell)[1]
                results[case, panel, mode].update(choices=STEPS, optimal=sum(optimal),
                                                   switch_choices=len(early_switch_steps),
                                                   switch_optimal=sum(optimal[i] for i in early_switch_steps),
                                                   resets=len(plan))
                if panel == "changing" and mode == "frozen":
                    phase_counts(phases, observed, optimal, switches, links)
                if mode in REFERENCES:
                    continue
                expected_work = {
                    "syn_ops": STEPS * edges, "neuron_ops": STEPS * neurons, "plastic_ops": STEPS * edges,
                    "sign_draws": STEPS, "sign_trajectory": signs, "reset_edges": len(plan) * edges,
                    "activation_writes": len(plan) * (neurons + 5),
                    "detector_observations": STEPS if mode == SOURCE else 0, "schedule_draws": 0, "yoke_offset": 0,
                }
                for field, target in expected_work.items():
                    require(int(row[field]) == target, f"{field} mismatch at {cell}")
                require(0 <= int(row["changed_weights"]) <= edges, f"terminal weight count mismatch at {cell}")
                work.update({field: int(row[field]) for field in ("syn_ops", "neuron_ops", "plastic_ops", "sign_draws",
                            "reset_edges", "activation_writes", "detector_observations")})
                work.update(choices=STEPS, resets=len(plan))
            for left, right in combinations((*CONDITIONS, "continuous"), 2):
                changed = set(schedules[left]).symmetric_difference(schedules[right])
                prefix = min(changed, default=STEPS)
                require(records[left]["feedback_tape"][:prefix] == records[right]["feedback_tape"][:prefix],
                        f"tape changed before schedules diverged at {(*key, life, left, right)}")
                if not changed:
                    for field in ("trajectory", "changed_weights"):
                        require(records[left][field] == records[right][field],
                                f"identical schedules have different {field} at {(*key, life, left, right)}")
    require(sum(tally["choices"] for tally in phases.values()) ==
            sum(results[case, "changing", SOURCE]["choices"] for case in cases), "phase denominator does not close")
    for field, mode in (("source", SOURCE), ("frozen", "frozen")):
        require(sum(tally[field] for tally in phases.values()) ==
                sum(results[case, "changing", mode]["optimal"] for case in cases), f"{mode} phase totals do not close")
    return cases, results, phases, work, diagnostics, lags


def endpoint(result, panel):
    optimal = Fraction(result["optimal"], result["choices"])
    return optimal if panel == "changing" else Fraction(1, 5) + Fraction(3, 5) * optimal


def report(manifest, recurrence_file, timing_file):
    cases, results, phases, work, diagnostics, lags = validate(manifest, recurrence_file, timing_file)
    print("# E03 whole-lifetime reset timing diagnosis\n")
    print(f"Validated {work['choices'] // STEPS:,} lifetimes across {len(cases)} ancestors, including both archive controls.\n")
    for field in ("choices", "syn_ops", "neuron_ops", "plastic_ops", "sign_draws", "detector_observations",
                  "resets", "reset_edges", "activation_writes"):
        print(f"- {field.replace('_', ' ').capitalize()} {work[field]:,}")

    changing, stable = (diagnostics[panel] for panel in RECURRENCE_PANELS)
    print(f"\nMatched {changing['matched']:,} of {changing['switches']:,} changing switches and "
          f"advanced {changing['moved']:,} reset times. There were {changing['unmatched']:,} other changing resets "
          f"and {stable['unmatched']:,} stable resets.")
    if lags:
        print(f"The median matched reset followed {median(lags):g} choices in the switched context.")

    endpoints = {(case, panel, mode): endpoint(results[case, panel, mode], panel)
                 for case, panel, mode in product(cases, RECURRENCE_PANELS, (*CONDITIONS, *REFERENCES))}
    print("\n## Policy performance\n")
    print("| Policy | Changing optimal choices | First six switch choices | Stable expected reward | Changing resets | Stable resets |")
    print("|---|---:|---:|---:|---:|---:|")
    for mode in (*CONDITIONS, *REFERENCES):
        means = [100 * mean(endpoints[case, panel, mode] for case in cases) for panel in RECURRENCE_PANELS]
        switch_good = sum(results[case, "changing", mode]["switch_optimal"] for case in cases)
        switch_n = sum(results[case, "changing", mode]["switch_choices"] for case in cases)
        early = f"{100 * switch_good / switch_n:.2f}%" if switch_n else "—"
        resets = [sum(results[case, panel, mode]["resets"] for case in cases) for panel in RECURRENCE_PANELS]
        print(f"| {mode} | {float(means[0]):.2f}% | {early} | {float(means[1]):.2f}% | {resets[0]:,} | {resets[1]:,} |")

    samples = resamples(len(cases))
    print("\n## Paired full-lifetime effects in percentage points\n")
    print("| Contrast | Changing choices | 95% interval | Stable expected reward | 95% interval |")
    print("|---|---:|---:|---:|---:|")
    for label, positive, negative in CONTRASTS:
        estimates = []
        for panel in RECURRENCE_PANELS:
            differences = [sum(endpoints[case, panel, mode] for mode in positive)
                           - sum(endpoints[case, panel, mode] for mode in negative) for case in cases]
            estimates.extend((pp(mean(differences)), interval(differences, samples)))
        print(f"| {label} | " + " | ".join(estimates) + " |")

    print("\n## Archived early joint minus frozen by phase\n")
    print("| Phase | Paired choices | Early joint optimal | Frozen optimal | Contribution to whole-lifetime gap |")
    print("|---|---:|---:|---:|---:|")
    choices = sum(tally["choices"] for tally in phases.values())
    for phase, tally in phases.items():
        n = tally["choices"]
        source = f"{100 * tally['source'] / n:.2f}%" if n else "—"
        frozen = f"{100 * tally['frozen'] / n:.2f}%" if n else "—"
        print(f"| {phase} | {n:,} | {source} | {frozen} | "
              f"{pp(Fraction(tally['source'] - tally['frozen'], choices))} pp |")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("recurrence_cells", type=Path)
    parser.add_argument("timing_cells", type=Path)
    args = parser.parse_args()
    report(tomllib.loads(args.manifest.read_text()), args.recurrence_cells, args.timing_cells)

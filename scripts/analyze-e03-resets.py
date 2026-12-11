"""Reconstruct E03 reset schedules, audit paired lifetimes, and report ancestor-level effects."""

import argparse
from collections import Counter
from dataclasses import dataclass
from fractions import Fraction
from itertools import product
from pathlib import Path
from statistics import mean
import tomllib

from e03_reset_replay import (ATTENUATION_PANELS, BLOCKS, CHOICES, LIFETIMES, ORIGINS, PANELS, RECURRENCE_PANELS,
                              STEPS, attenuation_tape, fold, observable_steps, panel_tape, uncertainty_steps)
from e03_statistics import STRIDE, index_rows, mix, percentile_bounds, pp, require, resamples, rows


CONDITIONS = ("continuous", "observable", "yoked", "oracle", "frozen")
CONTRASTS = (("observable", "yoked"), ("observable", "continuous"), ("observable", "frozen"),
             ("yoked", "continuous"), ("oracle", "continuous"))
EARLY_MODES = ("early_plastic", "early_recurrence")
RECURRENCE_CONTRASTS = (
    ("early_recurrence", "early_plastic"), ("early_recurrence", "yoked"), ("early_recurrence", "continuous"),
    ("early_recurrence", "frozen"), ("early_recurrence", "observable"), ("early_plastic", "observable"),
    ("yoked", "continuous"), ("oracle", "continuous"), ("oracle", "frozen"),
)
ATTENUATION_CONTRASTS = (
    ("soft_confirmed", "confirmed_joint"), ("soft_confirmed", "yoked"), ("soft_confirmed", "continuous"),
    ("soft_confirmed", "frozen"), ("soft_confirmed", "early_joint"), ("soft_early", "early_joint"),
    ("confirmed_joint", "early_joint"), ("oracle", "continuous"), ("oracle", "frozen"),
)
QUARTER = CHOICES // 4
EARLY = tuple(i for i in range(STEPS) if i % CHOICES < QUARTER)
LATE = tuple(i for i in range(STEPS) if i % CHOICES >= CHOICES - QUARTER)
KEY = ("case", "origin", "panel", "condition", "lifetime")
CONTROL_FIELDS = ("choices", "suboptimal", "rewards", "early_choices", "early_suboptimal", "late_choices",
                  "late_suboptimal", "trajectory", "changed_weights", "sign_trajectory", "syn_ops",
                  "plastic_ops", "sign_draws")


@dataclass(frozen=True)
class Design:
    panels: dict[str, int]
    conditions: tuple[str, ...]
    candidate: str
    contrasts: tuple[tuple[str, str], ...]
    confirmed: tuple[str, ...]
    early: tuple[str, ...] = ()
    clears: tuple[str, ...] = ()
    attenuates: tuple[str, ...] = ()
    matched_baseline: str = ""


RESET = Design(PANELS, CONDITIONS, "observable", CONTRASTS, confirmed=("observable",))
RECURRENCE = Design(RECURRENCE_PANELS, (*CONDITIONS, *EARLY_MODES), "early_recurrence", RECURRENCE_CONTRASTS,
                    confirmed=("observable",), early=EARLY_MODES, clears=("early_recurrence", "yoked", "oracle"),
                    matched_baseline="early_plastic")
ATTENUATION = Design(
    ATTENUATION_PANELS, ("continuous", "confirmed_joint", "yoked", "oracle", "frozen", "early_joint",
                         "soft_confirmed", "soft_early"), "soft_confirmed", ATTENUATION_CONTRASTS,
    confirmed=("confirmed_joint", "soft_confirmed"), early=("early_joint", "soft_early"),
    clears=("confirmed_joint", "early_joint", "soft_confirmed", "soft_early", "yoked", "oracle"),
    attenuates=("soft_confirmed", "soft_early"), matched_baseline="confirmed_joint",
)


def rotation_offset(seed, panel_key, lifetime):
    state = fold(mix(seed ^ 0x8F37A420D1CB695E), panel_key, lifetime)
    bound = STEPS - 2
    threshold = (1 << 64) % bound
    while True:
        state += STRIDE
        word = mix(state)
        if word >= threshold:
            return 1 + word % bound


def check_counts(row, expected, key):
    for field, target in expected.items():
        require(int(row[field]) == target, f"{field} mismatch at {key}")


def work_counts(steps, edges, neurons, condition, uses_detector=False, reset_count=0):
    plastic = condition != "frozen"
    return {"choices": steps, "syn_ops": steps * edges, "neuron_ops": steps * neurons,
            "plastic_ops": steps * edges if plastic else 0, "sign_draws": steps if plastic else 0,
            "detector_observations": steps if uses_detector else 0,
            "schedule_draws": int(condition == "yoked"), "reset_edges": reset_count * edges}


def validate(manifest, cross_file, cells_file, design=RESET):
    conditions, panels, candidate = design.conditions, design.panels, design.candidate
    detectors = (*design.confirmed, *design.early)
    seeds = tuple(manifest["seeds"])
    cases = tuple(map(str, range(len(seeds))))
    require(seeds and len(set(seeds)) == len(seeds), "invalid seed panel")
    require((manifest["blocks"], manifest["choices"], manifest["assessment_lifetimes"],
             manifest["stable_assessment_lifetimes"]) == (BLOCKS, CHOICES, LIFETIMES, LIFETIMES),
            "archive geometry differs from the reset protocol")
    neurons = manifest["hidden"] + 2
    edges = neurons * (3 + manifest["hidden"] // 8)
    crossed = index_rows(rows(cross_file), ("case", "origin", "assessment_rule", "panel"))
    cells = index_rows(rows(cells_file), KEY)
    sources = tuple(product(cases, ORIGINS, panels))
    known_controls = {(*source, "archive_control", "all") for source in sources}
    known_lifetimes = {(*source, mode, str(life)) for source, mode, life in
                       product(sources, conditions, range(LIFETIMES))}
    require(cells.keys() == known_controls | known_lifetimes, "cell schedule differs from registration")

    totals = Counter()
    alarms = {(panel, mode): Counter() for panel, mode in product(panels, conditions)}
    winners = {}
    for case, origin, panel in sources:
        source = case, origin, panel
        previous = crossed[case, origin, "reward_modulated", panel]
        row = cells[*source, "archive_control", "all"]
        require(row["seed"] == previous["seed"] == str(seeds[int(case)]) and row["winner"] == previous["winner"],
                f"wrong archive control identity at {source}")
        require(all(row[field] == previous[field] for field in CONTROL_FIELDS), f"archive control mismatch at {source}")
        require(not row["feedback_tape"] and not row["reset_steps"], f"unexpected archive intervention at {source}")
        work = work_counts(STEPS * LIFETIMES, edges, neurons, "archive_control")
        if design.clears:
            work["activation_writes"] = 0
        if design.attenuates:
            require(not row["attenuation_tape"], f"unexpected archive attenuation at {source}")
            work["attenuation_ops"] = 0
        check_counts(row, {**work, "yoke_offset": 0}, source)
        totals.update(work)
        winners[source] = row["winner"]

    for case, panel, life in product(cases, panels, range(LIFETIMES)):
        seed = seeds[int(case)]
        mappings, switches, potentials, signs = panel_tape(seed, panel, life, panels[panel])
        offset = rotation_offset(seed, panels[panel], life)
        for origin in ORIGINS:
            source = case, origin, panel
            cohort = {mode: cells[*source, mode, str(life)] for mode in conditions}
            tapes = {}
            for mode, row in cohort.items():
                tape = row["feedback_tape"]
                require(len(tape) == STEPS and all(symbol in "0123" for symbol in tape),
                        f"invalid feedback tape at {(*source, mode, life)}")
                tapes[mode] = tuple(map(int, tape))

            schedules = {"continuous": [], "oracle": switches, "frozen": []}
            schedules.update({mode: observable_steps(tapes[mode]) for mode in design.confirmed})
            schedules.update({mode: uncertainty_steps(tapes[mode]) for mode in design.early})
            if design is RECURRENCE:
                require(schedules["early_plastic"][:1] == schedules["early_recurrence"][:1],
                        f"the early modes disagree before their first reset at {(*source, life)}")
            schedules["yoked"] = sorted(1 + (step - 1 + offset) % (STEPS - 1) for step in schedules[candidate])
            gains = {mode: attenuation_tape(tapes[mode], schedules[mode]) for mode in design.attenuates}
            if gains:
                source_gains = gains[candidate]
                gains["yoked"] = source_gains[0] + source_gains[-offset:] + source_gains[1:-offset]
            for mode, row in cohort.items():
                key = (*source, mode, life)
                schedule = schedules[mode]
                require(row["seed"] == str(seed) and row["winner"] == winners[source], f"wrong winner at {key}")
                require(row["reset_steps"] == "|".join(map(str, schedule)), f"reset schedule mismatch at {key}")
                work = work_counts(STEPS, edges, neurons, mode, mode in detectors, len(schedule))
                if design.clears:
                    work["activation_writes"] = len(schedule) * (neurons + 5) if mode in design.clears else 0
                attenuated_steps = [step for step, gain in enumerate(gains.get(mode, "")) if gain != "3"]
                if design.attenuates:
                    require(row["attenuation_tape"] == gains.get(mode, ""), f"attenuation tape mismatch at {key}")
                    work["attenuation_ops"] = len(attenuated_steps) * neurons
                check_counts(row, {**work, "yoke_offset": offset if mode == "yoked" else 0}, key)
                totals.update(work)
                totals["resets"] += len(schedule)

                poor_choices = []
                rewards = 0
                for step, symbol in enumerate(tapes[mode]):
                    arm, reward = divmod(symbol, 2)
                    require(reward == potentials[step][arm], f"reward draw mismatch at {key}, step {step}")
                    poor_choices.append(arm != mappings[step // CHOICES])
                    rewards += reward
                check_counts(row, {"suboptimal": sum(poor_choices), "rewards": rewards,
                                   "early_choices": len(EARLY), "late_choices": len(LATE),
                                   "early_suboptimal": sum(poor_choices[i] for i in EARLY),
                                   "late_suboptimal": sum(poor_choices[i] for i in LATE),
                                   "sign_trajectory": 0 if mode == "frozen" else signs}, key)
                require(0 <= int(row["changed_weights"]) <= (0 if mode == "frozen" else edges),
                        f"invalid terminal weight count at {key}")
                first_intervention = min((*schedule, *attenuated_steps), default=STEPS)
                stable_prefix = 1 if mode == "frozen" else first_intervention
                require(tapes[mode][:stable_prefix] == tapes["continuous"][:stable_prefix],
                        f"choice or reward changed before an intervention at {key}")
                if first_intervention == STEPS and mode != "frozen":
                    for field in ("trajectory", "changed_weights"):
                        require(row[field] == cohort["continuous"][field], f"no-reset {field} mismatch at {key}")

                count = alarms[panel, mode]
                count["choices"] += STEPS
                count["resets"] += len(schedule)
                count["attenuated"] += len(attenuated_steps)
                if design.attenuates:
                    response = set(schedule).union(attenuated_steps)
                    count["responded_first_six"] += sum(
                        not response.isdisjoint(range(start, start + QUARTER)) for start in switches)
                count["switches"] += len(switches)
                count["covered"] += sum(any(start <= t < start + 12 for t in schedule) for start in switches)
                count["covered_first_six"] += sum(any(start <= t < start + QUARTER for t in schedule)
                                                  for start in switches)
                count["aligned"] += sum(any(start <= t < start + 12 for start in switches) for t in schedule)
                for start in switches:
                    count["early_good"] += QUARTER - sum(poor_choices[start:start + QUARTER])
                    count["late_good"] += QUARTER - sum(poor_choices[start + CHOICES - QUARTER:start + CHOICES])

    return seeds, cases, cells, totals, alarms


def endpoint(cells, case, panel, mode):
    bad = sum(int(cells[case, origin, panel, mode, str(life)]["suboptimal"])
              for origin, life in product(ORIGINS, range(LIFETIMES)))
    optimal = 1 - Fraction(bad, STEPS * LIFETIMES * len(ORIGINS))
    return optimal if panel == "changing" else Fraction(1, 5) + Fraction(3, 5) * optimal


def report(manifest, cross_file, cells_file, design=RESET):
    conditions, candidate = design.conditions, design.candidate
    seeds, cases, cells, totals, alarms = validate(manifest, cross_file, cells_file, design)
    if design is ATTENUATION:
        print("# E03 whole-lifetime recurrence attenuation diagnosis\n")
    elif design is RECURRENCE:
        print("# E03 whole-lifetime recurrence reset diagnosis\n")
    else:
        print("# E03 whole-lifetime plasticity reset diagnosis\n")
    print(f"Validated {len(cases) * len(ORIGINS) * len(PANELS)} archived trajectories and "
          f"{len(cases) * len(ORIGINS) * len(PANELS) * len(conditions) * LIFETIMES:,} fresh lifetimes "
          f"across {len(seeds)} ancestors.\n")
    for field in ("choices", "syn_ops", "neuron_ops", "plastic_ops", "sign_draws", "detector_observations",
                  "schedule_draws", "resets", "reset_edges"):
        print(f"- {field.replace('_', ' ').capitalize()} {totals[field]:,}")
    if design.clears:
        print(f"- Activation writes {totals['activation_writes']:,}")
    if design.attenuates:
        print(f"- Attenuation multiplications {totals['attenuation_ops']:,}")

    samples = resamples(len(cases))
    endpoints = {(case, panel, mode): endpoint(cells, case, panel, mode)
                 for case, panel, mode in product(cases, PANELS, conditions)}
    print("\n## Mean performance in percent\n")
    print("| Policy | Changing optimal choices | Stable expected reward |")
    print("|---|---:|---:|")
    for mode in conditions:
        values = [f"{float(100 * mean(endpoints[case, panel, mode] for case in cases)):.2f}" for panel in PANELS]
        print(f"| {mode} | " + " | ".join(values) + " |")

    print("\n## Paired contrasts in percentage points\n")
    print("| Panel | Contrast | Ancestors | Mean | 95% interval |")
    print("|---|---|---:|---:|---:|")
    effects, bounds = {}, {}
    for panel, (treatment, baseline) in product(PANELS, design.contrasts):
        contrast = panel, treatment, baseline
        differences = tuple(endpoints[case, panel, treatment] - endpoints[case, panel, baseline] for case in cases)
        effects[contrast] = differences
        limits = bounds[contrast] = percentile_bounds(differences, samples)
        displayed = f"[{pp(limits[0])}, {pp(limits[1])}]" if limits else "—"
        print(f"| {panel} | {treatment} minus {baseline} | {len(cases)} | {pp(mean(differences))} | "
              f"{displayed} |")
    if design.attenuates:
        for panel in PANELS:
            confirmed = effects[panel, "soft_confirmed", "confirmed_joint"]
            early = effects[panel, "soft_early", "early_joint"]
            interaction = tuple(left - right for left, right in zip(confirmed, early))
            limits = percentile_bounds(interaction, samples)
            displayed = f"[{pp(limits[0])}, {pp(limits[1])}]" if limits else "—"
            print(f"| {panel} | Attenuation and reset timing interaction | {len(cases)} | "
                  f"{pp(mean(interaction))} | {displayed} |")

    timing = bounds["changing", candidate, "yoked"]
    continuous_gain = mean(effects["changing", candidate, "continuous"])
    frozen_gain = mean(effects["changing", candidate, "frozen"])
    stable_gain = mean(effects["stable", candidate, "continuous"])
    checks = (("Changing timing interval has a positive lower bound", timing is not None and timing[0] > 0),
              ("Changing gain over continuous is at least 5 pp", continuous_gain >= Fraction(1, 20)),
              ("Changing gain over frozen is at least 5 pp", frozen_gain >= Fraction(1, 20)),
              ("Stable difference from continuous is at least −3 pp", stable_gain >= Fraction(-3, 100)))
    if design.matched_baseline:
        added = bounds["changing", candidate, design.matched_baseline]
        mechanism = "attenuation" if design.attenuates else "recurrence"
        checks = ((f"Changing {mechanism} interval has a positive lower bound", added is not None and added[0] > 0),
                  *checks)
    print("\n## Development screen\n")
    for description, passed in checks:
        print(f"- {description} — {'pass' if passed else 'fail'}")

    print("\n## Preregistered contrasts by ancestor\n")
    primary_rows = [("changing", candidate, baseline) for baseline in ("yoked", "continuous", "frozen")]
    if design.matched_baseline:
        primary_rows.insert(0, ("changing", candidate, design.matched_baseline))
    primary_rows.append(("stable", candidate, "continuous"))
    titles = [f"{panel.capitalize()} {policy} minus {baseline}" for panel, policy, baseline in primary_rows]
    print("| Seed | " + " | ".join(titles) + " |")
    print("|" + "---:|" * (len(titles) + 1))
    for i, seed in enumerate(seeds):
        values = [effects[row][i] for row in primary_rows]
        print(f"| {seed} | " + " | ".join(pp(value) for value in values) + " |")

    print("\n## Timing and switch windows\n")
    extra_coverage = "Switches covered in first six | " if design.clears else ""
    print(f"| Policy | Changing resets | Resets in switch windows | {extra_coverage}Switches covered | "
          "Stable resets per 1,000 choices |")
    print("|---|" + "---:|" * (5 if design.clears else 4))
    timed_modes = ("observable", *EARLY_MODES, "yoked", "oracle") if design is RECURRENCE else (
        *design.confirmed, *design.early, "yoked", "oracle")
    for mode in timed_modes:
        changing = alarms["changing", mode]
        stable = alarms["stable", mode]
        first_six = f"{changing['covered_first_six']:,}/{changing['switches']:,} | " if design.clears else ""
        print(f"| {mode} | {changing['resets']:,} | {changing['aligned']:,} | {first_six}"
              f"{changing['covered']:,}/{changing['switches']:,} | {1000 * stable['resets'] / stable['choices']:.2f} |")
    print("\n| Policy | Optimal choices in first six after switch | Optimal choices in last six of switched block |")
    print("|---|---:|---:|")
    for mode in conditions:
        count = alarms["changing", mode]
        window = QUARTER * count["switches"]
        if window:
            print(f"| {mode} | {100 * count['early_good'] / window:.2f}% | {100 * count['late_good'] / window:.2f}% |")
        else:
            print(f"| {mode} | — | — |")
    if design.attenuates:
        print("\n| Policy | Changing attenuated choices | Switches with reset or attenuation in first six | "
              "Stable attenuated choices per 1,000 |")
        print("|---|---:|---:|---:|")
        for mode in (*design.attenuates, "yoked"):
            changing, stable = (alarms[panel, mode] for panel in PANELS)
            print(f"| {mode} | {changing['attenuated']:,} | "
                  f"{changing['responded_first_six']:,}/{changing['switches']:,} | "
                  f"{1000 * stable['attenuated'] / stable['choices']:.2f} |")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("cross_cells", type=Path)
    parser.add_argument("reset_cells", type=Path)
    designs = parser.add_mutually_exclusive_group()
    designs.add_argument("--recurrence", dest="design", action="store_const", const=RECURRENCE,
                         help="audit the registered early-recurrence matrix")
    designs.add_argument("--attenuation", dest="design", action="store_const", const=ATTENUATION,
                         help="audit the registered recurrence-attenuation matrix")
    parser.set_defaults(design=RESET)
    args = parser.parse_args()
    report(tomllib.loads(args.manifest.read_text()), args.cross_cells, args.reset_cells, args.design)

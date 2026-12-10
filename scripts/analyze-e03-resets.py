"""Reconstruct E03 reset schedules, audit paired lifetimes, and report ancestor-level effects."""

import argparse
from collections import Counter
from fractions import Fraction
from itertools import product
from pathlib import Path
from statistics import mean
import tomllib

from e03_statistics import STRIDE, index_rows, mix, percentile_bounds, pp, require, resamples, rows


ORIGINS = ("reward_modulated", "sham")
PANELS = {"changing": 20480, "stable": 20481}
CONDITIONS = ("continuous", "observable", "yoked", "oracle", "frozen")
CONTRASTS = (("observable", "yoked"), ("observable", "continuous"), ("observable", "frozen"),
             ("yoked", "continuous"), ("oracle", "continuous"))
LIFETIMES, BLOCKS, CHOICES = 64, 8, 24
STEPS = BLOCKS * CHOICES
QUARTER = CHOICES // 4
EARLY = tuple(i for i in range(STEPS) if i % CHOICES < QUARTER)
LATE = tuple(i for i in range(STEPS) if i % CHOICES >= CHOICES - QUARTER)
KEY = ("case", "origin", "panel", "condition", "lifetime")
CONTROL_FIELDS = ("choices", "suboptimal", "rewards", "early_choices", "early_suboptimal", "late_choices",
                  "late_suboptimal", "trajectory", "changed_weights", "sign_trajectory", "syn_ops",
                  "plastic_ops", "sign_draws")


def fold(word, *coordinates):
    for coord in coordinates:
        word = mix(word + STRIDE + coord)
    return word


def panel_tape(seed, panel, lifetime):
    """Recover the hidden mappings, both potential rewards, and the sign fingerprint."""
    key = PANELS[panel]
    mapping_key = fold(mix(seed ^ 1), key, lifetime)
    reward_key = fold(mix(seed ^ 2), key, lifetime)
    mappings = [fold(mapping_key, block, 0, 0, 0) & 1 if panel == "changing" else seed & 1
                for block in range(BLOCKS)]
    switches = [block * CHOICES for block in range(1, BLOCKS) if mappings[block] != mappings[block - 1]]
    potentials = []
    sign_state = fold(mix(seed ^ 0xF6A7692EB81E4A13), key, lifetime)
    signs = 0
    for step in range(STEPS):
        block, choice = divmod(step, CHOICES)
        reward_words = []
        for arm in range(2):
            attempt = 0
            word = fold(reward_key, block, choice, attempt, arm)
            while word == 0:
                attempt += 1
                word = fold(reward_key, block, choice, attempt, arm)
            reward_words.append(word % 5 < (4 if arm == mappings[block] else 1))
        potentials.append(reward_words)
        sign_state += STRIDE
        signs = fold(signs, mix(sign_state) & 1)
    return mappings, switches, potentials, signs


def observable_steps(tape):
    evidence = 0
    accepted = 0
    schedule = []
    for step, symbol in enumerate(tape, 1):
        arm, reward = divmod(symbol, 2)
        evidence = max(-3, min(3, evidence + (1 if arm != reward else -1)))
        if abs(evidence) == 3:
            if accepted == -evidence and step < STEPS:
                schedule.append(step)
            accepted = evidence
    return schedule


def rotation_offset(seed, panel, lifetime):
    state = fold(mix(seed ^ 0x8F37A420D1CB695E), PANELS[panel], lifetime)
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


def work_counts(steps, edges, neurons, condition, reset_count=0, offset=0):
    plastic = condition != "frozen"
    return {"choices": steps, "syn_ops": steps * edges, "neuron_ops": steps * neurons,
            "plastic_ops": steps * edges if plastic else 0, "sign_draws": steps if plastic else 0,
            "detector_observations": steps if condition == "observable" else 0,
            "schedule_draws": int(condition == "yoked"), "reset_edges": reset_count * edges}


def validate(manifest, cross_file, cells_file):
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
    sources = tuple(product(cases, ORIGINS, PANELS))
    known_controls = {(*source, "archive_control", "all") for source in sources}
    known_lifetimes = {(*source, mode, str(life)) for source, mode, life in
                       product(sources, CONDITIONS, range(LIFETIMES))}
    require(cells.keys() == known_controls | known_lifetimes, "cell schedule differs from registration")

    totals = Counter()
    alarms = {(panel, mode): Counter() for panel, mode in product(PANELS, CONDITIONS)}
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
        check_counts(row, {**work, "yoke_offset": 0}, source)
        totals.update(work)
        winners[source] = row["winner"]

    for case, panel, life in product(cases, PANELS, range(LIFETIMES)):
        seed = seeds[int(case)]
        mappings, switches, potentials, signs = panel_tape(seed, panel, life)
        offset = rotation_offset(seed, panel, life)
        for origin in ORIGINS:
            source = case, origin, panel
            cohort = {mode: cells[*source, mode, str(life)] for mode in CONDITIONS}
            tapes = {}
            for mode, row in cohort.items():
                tape = row["feedback_tape"]
                require(len(tape) == STEPS and all(symbol in "0123" for symbol in tape),
                        f"invalid feedback tape at {(*source, mode, life)}")
                tapes[mode] = tuple(map(int, tape))

            observable = observable_steps(tapes["observable"])
            yoked = sorted(1 + (step - 1 + offset) % (STEPS - 1) for step in observable)
            schedules = {"continuous": [], "observable": observable, "yoked": yoked, "oracle": switches, "frozen": []}
            for mode, row in cohort.items():
                key = (*source, mode, life)
                schedule = schedules[mode]
                require(row["seed"] == str(seed) and row["winner"] == winners[source], f"wrong winner at {key}")
                require(row["reset_steps"] == "|".join(map(str, schedule)), f"reset schedule mismatch at {key}")
                work = work_counts(STEPS, edges, neurons, mode, len(schedule))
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
                stable_prefix = 1 if mode == "frozen" else schedule[0] if schedule else STEPS
                require(tapes[mode][:stable_prefix] == tapes["continuous"][:stable_prefix],
                        f"choice or reward changed before an intervention at {key}")
                if not schedule and mode != "frozen":
                    for field in ("trajectory", "changed_weights"):
                        require(row[field] == cohort["continuous"][field], f"no-reset {field} mismatch at {key}")

                count = alarms[panel, mode]
                count["choices"] += STEPS
                count["resets"] += len(schedule)
                count["switches"] += len(switches)
                count["covered"] += sum(any(start <= t < start + 12 for t in schedule) for start in switches)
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


def report(manifest, cross_file, cells_file):
    seeds, cases, cells, totals, alarms = validate(manifest, cross_file, cells_file)
    print("# E03 whole-lifetime plasticity reset diagnosis\n")
    print(f"Validated {len(cases) * len(ORIGINS) * len(PANELS)} archived trajectories and "
          f"{len(cases) * len(ORIGINS) * len(PANELS) * len(CONDITIONS) * LIFETIMES:,} fresh lifetimes "
          f"across {len(seeds)} ancestors.\n")
    for field in ("choices", "syn_ops", "neuron_ops", "plastic_ops", "sign_draws", "detector_observations",
                  "schedule_draws", "resets", "reset_edges"):
        print(f"- {field.replace('_', ' ').capitalize()} {totals[field]:,}")

    samples = resamples(len(cases))
    endpoints = {(case, panel, mode): endpoint(cells, case, panel, mode)
                 for case, panel, mode in product(cases, PANELS, CONDITIONS)}
    print("\n## Mean performance in percent\n")
    print("| Policy | Changing optimal choices | Stable expected reward |")
    print("|---|---:|---:|")
    for mode in CONDITIONS:
        values = [f"{float(100 * mean(endpoints[case, panel, mode] for case in cases)):.2f}" for panel in PANELS]
        print(f"| {mode} | " + " | ".join(values) + " |")

    print("\n## Paired contrasts in percentage points\n")
    print("| Panel | Contrast | Ancestors | Mean | 95% interval |")
    print("|---|---|---:|---:|---:|")
    effects, bounds = {}, {}
    for panel, (treatment, baseline) in product(PANELS, CONTRASTS):
        contrast = panel, treatment, baseline
        differences = tuple(endpoints[case, panel, treatment] - endpoints[case, panel, baseline] for case in cases)
        effects[contrast] = differences
        limits = bounds[contrast] = percentile_bounds(differences, samples)
        displayed = f"[{pp(limits[0])}, {pp(limits[1])}]" if limits else "—"
        print(f"| {panel} | {treatment} minus {baseline} | {len(cases)} | {pp(mean(differences))} | "
              f"{displayed} |")

    timing = bounds["changing", "observable", "yoked"]
    continuous_gain = mean(effects["changing", "observable", "continuous"])
    frozen_gain = mean(effects["changing", "observable", "frozen"])
    stable_gain = mean(effects["stable", "observable", "continuous"])
    checks = (("Changing timing interval has a positive lower bound", timing is not None and timing[0] > 0),
              ("Changing gain over continuous is at least 5 pp", continuous_gain >= Fraction(1, 20)),
              ("Changing gain over frozen is at least 5 pp", frozen_gain >= Fraction(1, 20)),
              ("Stable difference from continuous is at least −3 pp", stable_gain >= Fraction(-3, 100)))
    print("\n## Development screen\n")
    for description, passed in checks:
        print(f"- {description} — {'pass' if passed else 'fail'}")

    print("\n## Preregistered contrasts by ancestor\n")
    print("| Seed | Changing observable minus yoked | Changing observable minus continuous | "
          "Changing observable minus frozen | Stable observable minus continuous |")
    print("|---:|---:|---:|---:|---:|")
    for i, seed in enumerate(seeds):
        values = [effects["changing", "observable", baseline][i] for baseline in ("yoked", "continuous", "frozen")]
        values.append(effects["stable", "observable", "continuous"][i])
        print(f"| {seed} | " + " | ".join(pp(value) for value in values) + " |")

    print("\n## Timing and switch windows\n")
    print("| Policy | Changing resets | Resets in switch windows | Switches covered | "
          "Stable resets per 1,000 choices |")
    print("|---|---:|---:|---:|---:|")
    for mode in ("observable", "yoked", "oracle"):
        changing = alarms["changing", mode]
        stable = alarms["stable", mode]
        print(f"| {mode} | {changing['resets']:,} | {changing['aligned']:,} | "
              f"{changing['covered']:,}/{changing['switches']:,} | {1000 * stable['resets'] / stable['choices']:.2f} |")
    print("\n| Policy | Optimal choices in first six after switch | Optimal choices in last six of switched block |")
    print("|---|---:|---:|")
    for mode in CONDITIONS:
        count = alarms["changing", mode]
        window = QUARTER * count["switches"]
        if window:
            print(f"| {mode} | {100 * count['early_good'] / window:.2f}% | {100 * count['late_good'] / window:.2f}% |")
        else:
            print(f"| {mode} | — | — |")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("cross_cells", type=Path)
    parser.add_argument("reset_cells", type=Path)
    args = parser.parse_args()
    report(tomllib.loads(args.manifest.read_text()), args.cross_cells, args.reset_cells)

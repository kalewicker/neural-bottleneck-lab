"""Audit matched block probes and report the plastic carry and feedback contrasts."""

import argparse
from collections import Counter
from fractions import Fraction
from itertools import product
from pathlib import Path
from statistics import mean
import tomllib

from e03_statistics import STRIDE, index_rows, interval, mix, pp, require, resamples, rows


DONORS = ("reward_modulated", "sham")
STATES = ("retained", "reset")
FEEDBACK = ("frozen", *DONORS)
PANELS = ("changing", "stable")
CONTEXTS = ("initial", "repeat", "switch")
CONTRASTS = ("Reward carry effect", "Reward minus sham, retained", "Reward minus sham, reset",
             "Carry and feedback interaction", "Reward minus frozen, reset")
KEY = ("case", "origin", "donor_rule", "panel", "plastic_state", "feedback", "context")


def context_counts(seed, panel, lifetimes, blocks):
    """Derive the registered mapping schedule without observing a controller decision."""
    counts = Counter()
    for lifetime in range(lifetimes):
        previous = None
        for block in range(blocks):
            arm = seed & 1
            if panel == "changing":
                word = mix(seed ^ 1)
                for coord in (19456, lifetime, block, 0, 0, 0):
                    word = mix(word + STRIDE + coord)
                arm = word & 1
            context = "initial" if previous is None else "repeat" if arm == previous else "switch"
            counts[context] += 1
            previous = arm
    return counts


def validate(manifest, cross_file, blocks_file):
    seeds = tuple(manifest["seeds"])
    cases = tuple(str(i) for i in range(len(seeds)))
    require(seeds and len(set(seeds)) == len(seeds), "invalid seed panel")
    crossed = index_rows(rows(cross_file), ("case", "origin", "assessment_rule", "panel"))
    cells = index_rows(rows(blocks_file), KEY)
    sources = tuple(product(cases, DONORS, DONORS, PANELS))
    expected = {(*source, *cell) for source in sources for cell in product(STATES, FEEDBACK, CONTEXTS)}
    require(expected == cells.keys(), "block probe schedule differs from registration")
    choices = manifest["choices"]
    blocks = manifest["blocks"]
    hidden = manifest["hidden"]
    edges = (hidden + 2) * (3 + hidden // 8)
    lifetimes = {"changing": manifest["assessment_lifetimes"], "stable": manifest["stable_assessment_lifetimes"]}
    counts = {(case, panel): context_counts(seeds[int(case)], panel, lifetimes[panel], blocks)
              for case, panel in product(cases, PANELS)}
    totals = Counter()
    for source in sources:
        case, origin, donor, panel = source
        previous = crossed[case, origin, donor, panel]
        donor_totals = Counter()
        for state, feedback, context in product(STATES, FEEDBACK, CONTEXTS):
            row = cells[*source, state, feedback, context]
            n = counts[case, panel][context]
            steps = n * choices
            window = n * (choices // 4)
            expected_counts = {
                "blocks": n, "choices": steps, "early_choices": window, "late_choices": window,
                "syn_ops": steps * edges, "plastic_ops": 0 if feedback == "frozen" else steps * edges,
                "sign_draws": 0 if feedback == "frozen" else steps,
                "reset_edges": n * edges if state == "reset" else 0,
            }
            require(int(row["seed"]) == seeds[int(case)] and row["winner"] == previous["winner"],
                    f"wrong archived winner at {source}")
            require(row["donor_trajectory"] == previous["trajectory"] and
                    row["donor_sign_trajectory"] == previous["sign_trajectory"], f"wrong donor hashes at {source}")
            for metric, target in expected_counts.items():
                require(int(row[metric]) == target, f"{metric} mismatch at {(*source, state, feedback, context)}")
                totals[metric] += target
            for metric, limit in (("rewards", steps), ("suboptimal", steps), ("first_suboptimal", n),
                                  ("early_suboptimal", window), ("late_suboptimal", window)):
                require(0 <= int(row[metric]) <= limit, f"{metric} outside denominator at {source}")
            require(row["first_suboptimal"] == cells[*source, state, "frozen", context]["first_suboptimal"],
                    f"feedback changed first choices at {source}")
            if context == "initial":
                retained = cells[*source, "retained", feedback, context]
                require(row["trajectory"] == retained["trajectory"] and row["suboptimal"] == retained["suboptimal"],
                        f"reset changed an initial-block result at {source}")
            if state == "retained" and feedback == donor:
                for name in ("choices", "suboptimal", "rewards", "early_choices", "early_suboptimal",
                             "late_choices", "late_suboptimal"):
                    donor_totals[name] += int(row[name])
        require(all(value == int(previous[name]) for name, value in donor_totals.items()),
                f"donor context totals did not reproduce the crossover at {source}")
    return seeds, cases, cells, sources, totals


def effects(cells, case, panel, context, window):
    bad_field, count_field = (f"{window}_suboptimal", f"{window}_choices") if window else ("suboptimal", "choices")
    representative = cells[case, DONORS[0], DONORS[0], panel, "retained", "frozen", context]
    if int(representative[count_field]) == 0:
        return None

    def endpoint(state, feedback):
        selected = [cells[case, o, d, panel, state, feedback, context] for o, d in product(DONORS, repeat=2)]
        choices = sum(int(row[count_field]) for row in selected)
        bad = sum(int(row[bad_field]) for row in selected)
        fraction = Fraction(bad, choices)
        return 1 - fraction if panel == "changing" else Fraction(4, 5) - Fraction(3, 5) * fraction

    kept_reward = endpoint("retained", "reward_modulated")
    reset_reward = endpoint("reset", "reward_modulated")
    kept_gap = kept_reward - endpoint("retained", "sham")
    reset_gap = reset_reward - endpoint("reset", "sham")
    return (kept_reward - reset_reward, kept_gap, reset_gap, kept_gap - reset_gap,
            reset_reward - endpoint("reset", "frozen"))


def report(manifest, cross_file, blocks_file):
    seeds, cases, cells, sources, totals = validate(manifest, cross_file, blocks_file)
    print("# E03 block-start plasticity diagnosis\n")
    print(f"Validated {len(sources)} archived donor trajectories and {totals['blocks']:,} block assessments "
          f"across {len(seeds)} ancestors.")
    print(f"Charged {totals['choices']:,} choices, {totals['syn_ops']:,} synapse operations, "
          f"{totals['plastic_ops']:,} plastic updates, {totals['sign_draws']:,} sign draws, "
          f"and {totals['reset_edges']:,} plastic edge resets.\n")
    print("## Paired contrasts in percentage points\n")
    print("| Panel | Context | Contrast | Ancestors | Mean | 95% interval |")
    print("|---|---|---|---:|---:|---:|")
    for panel, context in (("changing", "switch"), ("changing", "repeat"), ("stable", "repeat")):
        measured = [value for case in cases if (value := effects(cells, case, panel, context, "")) is not None]
        samples = resamples(len(measured)) if measured else []
        for i, contrast in enumerate(CONTRASTS):
            values = tuple(row[i] for row in measured)
            average = pp(mean(values)) if values else "—"
            print(f"| {panel} | {context} | {contrast} | {len(values)} | {average} | {interval(values, samples)} |")

    print("\n## Changing-context switch windows\n")
    print("| Window | Reward carry effect | Reward minus sham, retained | Reward minus sham, reset |")
    print("|---|---:|---:|---:|")
    for window in ("early", "late"):
        values = [value for case in cases if (value := effects(cells, case, "changing", "switch", window)) is not None]
        summary = [pp(mean(column)) for column in list(zip(*values))[:3]] if values else ["—"] * 3
        print(f"| {window} | " + " | ".join(summary) + " |")

    print("\n## Switch effects by ancestor\n")
    print("| Seed | " + " | ".join(CONTRASTS) + " |")
    print("|---:|---:|---:|---:|---:|---:|")
    for case, seed in zip(cases, seeds):
        values = effects(cells, case, "changing", "switch", "")
        summary = [pp(value) for value in values] if values is not None else ["—"] * len(CONTRASTS)
        print(f"| {seed} | " + " | ".join(summary) + " |")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("cross_cells", type=Path)
    parser.add_argument("block_cells", type=Path)
    args = parser.parse_args()
    report(tomllib.loads(args.manifest.read_text()), args.cross_cells, args.block_cells)

"""Check a saved-winner crossover against its E03 archive and report paired effects."""

import argparse
from fractions import Fraction
from pathlib import Path
from statistics import mean
import tomllib

from e03_statistics import index_rows, interval, pp, require, resamples, rows

RULES = ("static", "hebbian", "reward_modulated", "sham")
PANELS = ("changing", "stable")
CONTRASTS = ("Original gap", "Selected genome", "Assessment rule", "Interaction")


def validate(archive, cells_path):
    manifest = tomllib.loads((archive / "registration/manifest.toml").read_text())
    seeds = tuple(manifest["seeds"])
    cases = tuple(str(i) for i in range(len(seeds)))
    require(seeds and len(set(seeds)) == len(seeds), "invalid seed panel")
    ticks = manifest["blocks"] * manifest["choices"]
    choices = {"changing": ticks * manifest["assessment_lifetimes"],
               "stable": ticks * manifest["stable_assessment_lifetimes"]}
    quarter = {panel: choices[panel] // manifest["choices"] * (manifest["choices"] // 4) for panel in PANELS}
    edges = (manifest["hidden"] + 2) * (3 + manifest["hidden"] // 8)
    results = archive / "results"
    case_records = rows(results / "cases.csv")
    require([(r["case"], int(r["seed"]), r["status"]) for r in case_records]
            == list(zip(cases, seeds, ("complete",) * len(seeds))), "archive case schedule changed")
    branches = index_rows(rows(results / "branches.csv"), ("case", "treatment"))
    windows = index_rows(rows(results / "assessment_windows.csv"), ("case", "treatment"))
    cells = index_rows(rows(cells_path), ("case", "origin", "assessment_rule", "panel"))
    expected_branches = {(case, rule) for case in cases for rule in RULES}
    expected_cells = {(case, origin, rule, panel)
                      for case in cases for origin in RULES for rule in RULES for panel in PANELS}
    require(branches.keys() == windows.keys() == expected_branches, "archive branch schedule is incomplete")
    require(cells.keys() == expected_cells, "crossover matrix is incomplete")

    checked = 0
    totals = {name: 0 for name in ("choices", "syn_ops", "plastic_ops", "sign_draws")}
    outcomes = {}
    for (case, origin, rule, panel), cell in cells.items():
        branch = branches[case, origin]
        window = windows[case, origin]
        require(branch["status"] == window["status"] == "complete", "archive branch is incomplete")
        require(int(cell["seed"]) == seeds[int(case)] and cell["winner"] == branch["winner"],
                "crossover winner differs from archive")
        steps = choices[panel]
        count = int(cell["suboptimal"])
        require(0 <= count <= steps and 0 <= int(cell["rewards"]) <= steps and steps > 0, "invalid choice count")
        for position in ("early", "late"):
            require(int(cell[f"{position}_choices"]) == quarter[panel] and
                    0 <= int(cell[f"{position}_suboptimal"]) <= quarter[panel], "invalid block window")
        synapses = steps * edges
        expected = {"choices": steps, "syn_ops": synapses,
                    "plastic_ops": synapses if rule != "static" else 0,
                    "sign_draws": steps if rule in ("reward_modulated", "sham") else 0}
        for metric, amount in expected.items():
            require(int(cell[metric]) == amount, f"crossover {metric} differs from plan")
            totals[metric] += amount

        control = origin == rule or (panel == "changing" and rule == "static")
        require(int(cell["archive_control"]) == control, "incorrect archive control marker")
        if control:
            checked += 1
            if panel == "stable":
                require(cell["choices"] == window["stable_choices"] and cell["suboptimal"] == window["stable_suboptimal"],
                        "fixed-context diagonal differs from archive")
            else:
                for state, compare in (("intact", origin == rule), ("frozen", rule == "static")):
                    if compare:
                        require(cell["choices"] == branch["choices"] and
                                cell["suboptimal"] == branch[f"{state}_suboptimal"] and
                                cell["trajectory"] == branch[f"{state}_trajectory"] and
                                cell["early_suboptimal"] == window[f"{state}_early_suboptimal"] and
                                cell["late_suboptimal"] == window[f"{state}_late_suboptimal"],
                                f"changing-context {state} control differs from archive")
                if origin == rule:
                    require(cell["changed_weights"] == branch["changed_weights"] and
                            cell["sign_trajectory"] == branch["assessment_sign_trajectory"],
                            "changing-context update control differs from archive")

        inferior = Fraction(count, steps)
        outcomes[case, origin, rule, panel] = (
            1 - inferior if panel == "changing" else Fraction(4, 5) - Fraction(3, 5) * inferior
        )
    require(checked == 11 * len(seeds), "archive control denominator changed")
    return cases, seeds, outcomes, checked, totals


def paired_components(outcomes, cases, reference, panel):
    focal = "reward_modulated"
    effects = []
    for case in cases:
        rr = outcomes[case, focal, focal, panel]
        rs = outcomes[case, focal, reference, panel]
        sr = outcomes[case, reference, focal, panel]
        ss = outcomes[case, reference, reference, panel]
        genome = ((rr - sr) + (rs - ss)) / 2
        rule = ((rr - rs) + (sr - ss)) / 2
        require(genome + rule == rr - ss, "paired decomposition did not reconcile")
        effects.append((rr - ss, genome, rule, (rr - rs) - (sr - ss)))
    return effects


def report(archive, cells_path):
    cases, seeds, outcomes, checked, totals = validate(archive, cells_path)
    print("# E03 saved-winner crossover\n")
    print(f"Validated {len(outcomes)} cells, {checked} archive controls, and {len(seeds)} ancestors.")
    print(f"Measured {totals['choices']:,} environment choices, {totals['syn_ops']:,} synapse operations, "
          f"{totals['plastic_ops']:,} plastic updates, and {totals['sign_draws']:,} sign draws.\n")
    for panel in PANELS:
        endpoint = "Optimal choices" if panel == "changing" else "Expected reward"
        print(f"## {panel.title()} panel\n")
        print(f"| {endpoint} by origin and assessment rule | " + " | ".join(RULES) + " |")
        print("|---|---:|---:|---:|---:|")
        for origin in RULES:
            values = [mean(outcomes[case, origin, rule, panel] for case in cases) for rule in RULES]
            print(f"| {origin} | " + " | ".join(f"{float(v * 100):.2f}%" for v in values) + " |")
        print()

    sample_indices = resamples(len(cases))
    print("## Paired contrasts in percentage points\n")
    print("| Panel | Reward reference | Contrast | Mean | 95% interval |")
    print("|---|---|---|---:|---:|")
    for panel in PANELS:
        for reference in ("sham", "static"):
            values_by_seed = paired_components(outcomes, cases, reference, panel)
            for name, values in zip(CONTRASTS, zip(*values_by_seed)):
                print(f"| {panel} | {reference} | {name} | {pp(mean(values))} | {interval(values, sample_indices)} |")

    print("\n## Primary effects by ancestor\n")
    print("| Seed | " + " | ".join(CONTRASTS) + " |")
    print("|---:|---:|---:|---:|---:|")
    for seed, values in zip(seeds, paired_components(outcomes, cases, "sham", "changing")):
        print(f"| {seed} | " + " | ".join(pp(value) for value in values) + " |")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("cells", type=Path)
    args = parser.parse_args()
    report(args.archive, args.cells)

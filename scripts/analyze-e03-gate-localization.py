"""Verify the four E03 gate mask partitions and estimate their paired effects."""

import argparse
from collections import Counter, defaultdict
from fractions import Fraction
from itertools import product
from pathlib import Path
from statistics import mean
import tomllib

from e03_readout_replay import WINDOW, draws, evidence_states, verify_readout_trial
from e03_reset_replay import GATE_ROUTING_PANELS, LIFETIMES, ORIGINS, STEPS, assessment_seeds
from e03_statistics import index_rows, percentile_bounds, pp, require, resamples, rows


MODES = ("always", "all", "first_six", "outside")
WINDOWS = ("lifetime", "first_six", "outside")
KEY = ("case", "origin", "panel", "lifetime", "condition")
CONTRASTS = (
    ("Remove outside mutes with early mutes applied", {"first_six": 1, "all": -1}),
    ("Add early mutes with outside mutes absent", {"first_six": 1, "always": -1}),
    ("Add early mutes with outside mutes applied", {"all": 1, "outside": -1}),
    ("Add outside mutes with early mutes absent", {"outside": 1, "always": -1}),
    ("Interaction of early and outside mutes", {"all": 1, "first_six": -1, "outside": -1, "always": 1}),
    ("Early-only schedule minus archived zero gate", {"first_six": 1, "zero_frozen": -1}),
)


def partition(archived, switches, key):
    feedback = archived["conflict"]["feedback_tape"]
    require(len(feedback) == STEPS and all(symbol in "0123" for symbol in feedback),
            f"invalid archived conflict feedback at {key}")
    conflict = "".join(str(int(evidence * vote < 0)) for evidence, vote in evidence_states(map(int, feedback)))
    early = {step for start in switches for step in range(start, start + WINDOW)}
    switch_mask = "".join("1" if step in early else "0" for step in range(STEPS))
    require(conflict == archived["conflict"]["mute_tape"] and switch_mask == archived["oracle"]["mute_tape"],
            f"source mask does not match reconstructed feedback or switch times at {key}")
    return {
        "always": "",
        "all": conflict,
        "first_six": "".join(bit if step in early else "0" for step, bit in enumerate(conflict)),
        "outside": "".join("0" if step in early else bit for step, bit in enumerate(conflict)),
    }, early


def check_prefix(row, reference, mask, baseline, key):
    different = next((step for step, (a, b) in enumerate(zip(mask, baseline, strict=True)) if a != b), STEPS)
    require(row["feedback_tape"][:different] == reference["feedback_tape"][:different],
            f"feedback changed before the masks diverged at {key}")
    if different == STEPS:
        require(row["trajectory"] == reference["trajectory"], f"identical masks changed the trajectory at {key}")


def validate(manifest, routing_file, localization_file):
    seeds = assessment_seeds(manifest)
    cases = tuple(map(str, range(len(seeds))))
    neurons = manifest["hidden"] + 2
    edges = neurons * (3 + manifest["hidden"] // 8)
    archive = index_rows(rows(routing_file), KEY)
    cells = index_rows(rows(localization_file), KEY)
    groups = tuple(product(cases, ORIGINS, ("changing",), map(str, range(LIFETIMES))))
    require(cells.keys() == {(*group, mode) for group, mode in product(groups, MODES)}, "incomplete localization matrix")
    work, mutes = defaultdict(Counter), defaultdict(Counter)
    scores = defaultdict(Counter)
    environments = {(case, str(life)): draws(seeds[int(case)], "changing", life, GATE_ROUTING_PANELS["changing"])
                    for case, life in product(cases, range(LIFETIMES))}
    for group in groups:
        case, origin, _, life = group
        seed = seeds[int(case)]
        environment = environments[case, life]
        source = {mode: archive[*group, mode] for mode in ("always", "conflict", "oracle", "zero_frozen")}
        masks, early = partition(source, environment[1], group)
        donor = archive[case, origin, "donor", life, "reward"]
        initial = int(donor["gate_bits"])
        cohort = {mode: cells[*group, mode] for mode in MODES}
        zero = source["zero_frozen"]
        require(zero["winner"] == donor["winner"], f"wrong zero-gate winner at {group}")
        _, score, _ = verify_readout_trial(zero, seed, environment, (*group, "zero_frozen"), 0, neurons, edges,
                                          has_gate=True, learns=False)
        scores[case, "zero_frozen"].update(score)
        for mode, row in cohort.items():
            key = (*group, mode)
            mask = masks[mode]
            muted = mask.count("1")
            require(row["winner"] == donor["winner"], f"wrong localization winner at {key}")
            require(row["mute_tape"] == mask and int(row["muted_choices"]) == muted, f"partition mismatch at {key}")
            require(all(int(row[field]) == 0 for field in ("conflict_checks", "schedule_draws", "mute_offset")),
                    f"unexpected online scheduling work at {key}")
            require(row["first_two"] == cohort["always"]["first_two"], f"two-choice motor prefix changed at {key}")
            if mode in ("always", "all"):
                reference = source["always" if mode == "always" else "conflict"]
                require(all(row[field] == value for field, value in reference.items()
                            if field not in ("condition", "conflict_checks")), f"archived trajectory mismatch at {key}")
            else:
                check_prefix(row, cohort["always"], mask, "0" * STEPS, key)
                check_prefix(row, cohort["all"], mask, masks["all"], key)
            counts, score, _ = verify_readout_trial(row, seed, environment, key, initial, neurons, edges,
                                                   has_gate=True, learns=False, muted_choices=muted)
            scores[case, mode].update(score)
            work["replay" if mode in ("always", "all") else "partition"].update(counts)
            early_mutes = sum(mask[step] == "1" for step in early) if mask else 0
            mutes[mode].update(first_six=early_mutes, outside=muted - early_mutes)
    return cases, scores, work, mutes


def accuracy(score, window):
    total, early = score["choices"], score["switch_n"]
    good, early_good = score["optimal"], score["switch_good"]
    counts = {"lifetime": (good, total), "first_six": (early_good, early),
              "outside": (good - early_good, total - early)}
    hits, choices = counts[window]
    return Fraction(hits, choices) if choices else None


def report(manifest, routing_file, localization_file):
    cases, scores, work, mutes = validate(manifest, routing_file, localization_file)
    print("# E03 gate mask localization\n")
    print(f"Verified {work['replay']['choices'] // STEPS:,} archived trajectory replays and "
          f"{work['partition']['choices'] // STEPS:,} partitioned lifetimes across {len(cases)} ancestors.\n")
    print("| Work | Archived replays | Partitioned lifetimes | Total |")
    print("|---|---:|---:|---:|")
    for field in ("choices", "syn_ops", "neuron_ops", "plastic_ops", "sign_draws"):
        replay, partitioned = work["replay"][field], work["partition"][field]
        print(f"| {field.replace('_', ' ')} | {replay:,} | {partitioned:,} | {replay + partitioned:,} |")

    print("\n| Mask | First-six mutes | Outside mutes | Changing optimal choices | First six | Outside |")
    print("|---|---:|---:|---:|---:|---:|")
    endpoints = {(case, mode, window): accuracy(scores[case, mode], window)
                 for case, mode, window in product(cases, (*MODES, "zero_frozen"), WINDOWS)}
    for mode in (*MODES, "zero_frozen"):
        values = []
        for window in WINDOWS:
            eligible = [endpoints[case, mode, window] for case in cases if endpoints[case, mode, window] is not None]
            values.append(f"{float(100 * mean(eligible)):.2f}%" if eligible else "—")
        print(f"| {mode} | {mutes[mode]['first_six']:,} | {mutes[mode]['outside']:,} | " + " | ".join(values) + " |")

    print("\n## Paired effects in percentage points\n")
    print("| Contrast | Window | Ancestors | Effect | Descriptive 95% interval |")
    print("|---|---|---:|---:|---:|")
    samples, effects = {}, {}
    for (contrast, terms), window in product(CONTRASTS, WINDOWS):
        values = []
        for case in cases:
            choices = [endpoints[case, mode, window] for mode in terms]
            if all(value is not None for value in choices):
                values.append(sum(weight * value for weight, value in zip(terms.values(), choices, strict=True)))
        n = len(values)
        if n not in samples:
            samples[n] = resamples(n) if n else []
        effect = mean(values) if n else None
        bounds = percentile_bounds(values, samples[n])
        effects[contrast, window] = effect, bounds
        interval = f"[{pp(bounds[0])}, {pp(bounds[1])}]" if bounds else "—"
        print(f"| {contrast} | {window} | {n} | {pp(effect) if effect is not None else '—'} | {interval} |")

    primary, recovery = CONTRASTS[:2]
    checks = (
        (primary[0], "lifetime", Fraction(1, 100), "Lifetime recovery from removing outside mutes"),
        (recovery[0], "first_six", Fraction(1, 20), "Early improvement from early mutes alone"),
    )
    print("\n## Registered diagnostic checks\n")
    for contrast, window, margin, label in checks:
        effect, bounds = effects[contrast, window]
        passed = effect is not None and effect >= margin and bounds is not None and bounds[0] > 0
        print(f"- {label} of at least {float(100 * margin):g} pp with positive lower bound — "
              f"{'pass' if passed else 'fail'}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("routing_cells", type=Path)
    parser.add_argument("localization_cells", type=Path)
    args = parser.parse_args()
    report(tomllib.loads(args.manifest.read_text()), args.routing_cells, args.localization_cells)

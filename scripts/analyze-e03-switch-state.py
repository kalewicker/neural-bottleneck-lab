"""Audit matched six-choice E03 switch-state probes and report their paired contrasts."""

import argparse
from collections import Counter, defaultdict
from fractions import Fraction
from itertools import product
from pathlib import Path
from statistics import mean
import tomllib

from e03_reset_replay import (BLOCKS, CHOICES, LIFETIMES, ORIGINS, PANELS, STEPS, detector_state,
                              observable_steps, panel_tape, sign_bits, sign_fingerprint)
from e03_statistics import index_rows, interval, iter_rows, pp, require, resamples, rows


WINDOW = CHOICES // 4
MODES = ("retained", "plastic", "recurrent", "plastic_recurrent", "observation", "plastic_observation",
         "recurrent_observation", "plastic_recurrent_observation")
FROZEN = "archived_frozen"
SCOPES = (("changing", "switch"), ("changing", "repeat"), ("stable", "repeat"))
CONTRASTS = (
    ("Immediate plastic reset", ("plastic",), ("retained",)),
    ("Clear both remaining carriers after plastic reset", (MODES[-1],), ("plastic",)),
    ("Clear recurrence after plastic reset", ("plastic_recurrent",), ("plastic",)),
    ("Neutralize first input after plastic reset", ("plastic_observation",), ("plastic",)),
    ("Recurrence and input interaction after plastic reset", (MODES[-1], "plastic"),
     ("plastic_recurrent", "plastic_observation")),
)


def tape_values(tape, choices, key):
    require(len(tape) == choices and all(symbol in "0123" for symbol in tape), f"invalid feedback tape at {key}")
    return tuple(map(int, tape))


def read_tally(tape, mapping, potential, key):
    good, rewards = [], 0
    for offset, symbol in enumerate(tape):
        arm, reward = divmod(symbol, 2)
        require(reward == potential[offset][arm], f"reward differs from its paired draw at {key}, choice {offset}")
        good.append(arm == mapping)
        rewards += reward
    return Counter(blocks=1, optimal=sum(good), first=int(good[0]), rewards=rewards)


def comparable(row):
    return row["trajectory"], row["feedback_tape"], row["detector_reset_mask"]


def validate(manifest, reset_file, probes_file):
    seeds = tuple(manifest["seeds"])
    cases = tuple(map(str, range(len(seeds))))
    require(seeds and len(set(seeds)) == len(seeds), "invalid seed list")
    require((manifest["blocks"], manifest["choices"], manifest["assessment_lifetimes"],
             manifest["stable_assessment_lifetimes"]) == (BLOCKS, CHOICES, LIFETIMES, LIFETIMES),
            "archive geometry differs from the switch-state protocol")
    neurons = manifest["hidden"] + 2
    edges = neurons * (3 + manifest["hidden"] // 8)
    archived = index_rows(rows(reset_file), ("case", "origin", "panel", "lifetime", "condition"))
    probes = iter_rows(probes_file)
    counts = defaultdict(Counter)
    totals = Counter()
    for case, origin, panel, life in product(cases, ORIGINS, PANELS, range(LIFETIMES)):
        seed = seeds[int(case)]
        lifetime = str(life)
        key = case, origin, panel, lifetime
        donor = archived[*key, "observable"]
        frozen = archived[*key, "frozen"]
        require(donor["seed"] == frozen["seed"] == str(seed) and donor["winner"] == frozen["winner"],
                f"wrong source identifiers at {key}")
        donor_tape = tape_values(donor["feedback_tape"], STEPS, key)
        frozen_tape = tape_values(frozen["feedback_tape"], STEPS, key)
        mappings, switches, potentials, signs = panel_tape(seed, panel, life)
        sign_tape = tuple(sign_bits(seed, panel, life))
        schedule = observable_steps(donor_tape)
        require("|".join(map(str, schedule)) == donor["reset_steps"], f"archive detector schedule mismatch at {key}")
        require(int(donor["sign_trajectory"]) == signs and int(donor["choices"]) == STEPS,
                f"archive sign or choice count mismatch at {key}")
        totals["donors"] += 1
        totals["donor_steps"] += STEPS
        totals["donor_resets"] += len(schedule)
        state = (0, 0)
        for block in range(BLOCKS):
            start = block * CHOICES
            early = slice(start, start + WINDOW)
            mapping = mappings[block]
            context = "initial" if block == 0 else "switch" if start in switches else "repeat"
            group = case, panel, context
            totals["block_starts"] += 1
            totals["already_reset"] += start in schedule
            counts[*group, FROZEN].update(read_tally(frozen_tape[early], mapping, potentials[early], key))
            window_signs = sign_fingerprint(sign_tape[early])
            block_probes = []
            for mode, intervention in enumerate(MODES):
                row = next(probes, None)
                probe_key = (*key, str(block), intervention)
                require(row is not None and tuple(row[col] for col in (
                    "case", "origin", "panel", "lifetime", "block", "intervention")) == probe_key,
                    f"missing or out-of-order switch-state trial at {probe_key}")
                require(row["seed"] == donor["seed"] and row["winner"] == donor["winner"],
                        f"wrong trial source identifiers at {probe_key}")
                tape = tape_values(row["feedback_tape"], WINDOW, probe_key)
                tally = read_tally(tape, mapping, potentials[early], probe_key)
                scheduled = observable_steps(tape, state)
                forced = bool(mode & 1)
                writes = neurons + 5 if mode & 2 else 0
                expected = {
                    "choices": WINDOW, "suboptimal": WINDOW - tally["optimal"], "rewards": tally["rewards"],
                    "sign_trajectory": window_signs, "syn_ops": WINDOW * edges, "neuron_ops": WINDOW * neurons,
                    "plastic_ops": WINDOW * edges, "sign_draws": WINDOW,
                    "reset_edges": edges * (forced + len(scheduled)), "activation_writes": writes,
                    "detector_reset_mask": sum(1 << step for step in scheduled),
                }
                for field, target in expected.items():
                    require(int(row[field]) == target, f"{field} mismatch at {probe_key}")
                if mode == 0:
                    require(tape == donor_tape[early], f"unaltered probe diverged from its donor at {probe_key}")
                if block == 0 and mode:
                    require(comparable(row) == comparable(block_probes[0]), f"initial intervention changed {probe_key}")
                if forced and start in schedule:
                    require(comparable(row) == comparable(block_probes[mode ^ 1]),
                            f"repeated plastic reset changed {probe_key}")
                block_probes.append(row)
                counts[*group, intervention].update(tally)
                totals.update(probes=1, probe_steps=WINDOW, detector_probe_resets=len(scheduled),
                              extra_plastic_resets=int(forced), probe_reset_edges=expected["reset_edges"],
                              activation_writes=writes, neutral_inputs=int(bool(mode & 4)))
            for symbol in donor_tape[start:start + CHOICES]:
                state = detector_state(state, symbol)
    require(next(probes, None) is None, "unexpected trailing switch-state probe")
    return seeds, cases, counts, totals


def endpoint(counts, key, field):
    tally = counts[key]
    if tally["blocks"] == 0:
        return None
    return Fraction(tally[field], tally["blocks"] * (WINDOW if field == "optimal" else 1))


def paired_effects(counts, cases, panel, context, field, positive, negative):
    effects = []
    for case in cases:
        group = case, panel, context
        if counts[*group, "retained"]["blocks"]:
            gains = sum(endpoint(counts, (*group, mode), field) for mode in positive)
            losses = sum(endpoint(counts, (*group, mode), field) for mode in negative)
            effects.append(gains - losses)
    return effects


def report(manifest, reset_file, probes_file):
    seeds, cases, counts, totals = validate(manifest, reset_file, probes_file)
    print("# E03 early switch-state diagnosis\n")
    print(f"Validated {totals['donors']:,} observable donor lifetimes and {totals['probes']:,} probes "
          f"from {totals['block_starts']:,} block starts across {len(seeds)} ancestors.\n")
    for field in ("donor_steps", "probe_steps", "donor_resets", "already_reset", "detector_probe_resets",
                  "extra_plastic_resets", "probe_reset_edges", "activation_writes", "neutral_inputs"):
        print(f"- {field.replace('_', ' ').capitalize()} {totals[field]:,}")

    print("\n## Contexts and denominators\n")
    print("| Panel | Context | Matched blocks | Ancestors |")
    print("|---|---|---:|---:|")
    for panel, context in product(PANELS, ("initial", "repeat", "switch")):
        blocks = [counts[case, panel, context, "retained"]["blocks"] for case in cases]
        print(f"| {panel} | {context} | {sum(blocks):,} | {sum(n > 0 for n in blocks)} |")

    print("\n## Optimal choices in switched blocks\n")
    print("| Intervention | First choice | First six choices |")
    print("|---|---:|---:|")
    for mode in (*MODES, FROZEN):
        rates = []
        for field in ("first", "optimal"):
            values = [endpoint(counts, (case, "changing", "switch", mode), field) for case in cases]
            observed = [value for value in values if value is not None]
            rates.append(f"{100 * float(mean(observed)):.2f}%" if observed else "—")
        print(f"| {mode.replace('_', ' ')} | " + " | ".join(rates) + " |")

    print("\n## Paired effects in percentage points\n")
    print("| Panel and context | Contrast | Choices per probe | Ancestors | Mean | 95% interval |")
    print("|---|---|---:|---:|---:|---:|")
    samples = {}
    for (panel, context), (label, positive, negative), field in product(SCOPES, CONTRASTS, ("first", "optimal")):
        values = paired_effects(counts, cases, panel, context, field, positive, negative)
        n = len(values)
        if n not in samples:
            samples[n] = resamples(n) if n else []
        estimate = pp(mean(values)) if n else "—"
        print(f"| {panel} {context} | {label} | {1 if field == 'first' else WINDOW} | {n} | "
              f"{estimate} | {interval(values, samples[n])} |")

    print("\n## Six-choice switch effects by ancestor\n")
    print("| Seed | Immediate plastic reset | Clear both remaining carriers after plastic reset |")
    print("|---:|---:|---:|")
    for case, seed in zip(cases, seeds):
        estimates = [paired_effects(counts, (case,), "changing", "switch", "optimal", positive, negative)
                     for _, positive, negative in CONTRASTS[:2]]
        print(f"| {seed} | " + " | ".join(pp(effect[0]) if effect else "—" for effect in estimates) + " |")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("reset_cells", type=Path)
    parser.add_argument("probe_cells", type=Path)
    args = parser.parse_args()
    report(tomllib.loads(args.manifest.read_text()), args.reset_cells, args.probe_cells)

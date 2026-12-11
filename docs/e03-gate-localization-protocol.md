# E03 gate mask localization protocol

The conflict rule improved the first six choices after a switch by 15.29 percentage points over the always-on gate. A descriptive split of the archived changing runs puts the rest of the choices 3.91 points below always-on. Of the 55,067 conflict mutes, 40,935 occurred outside the early switch window. Replay the same schedules with each group of mutes independently enabled to measure their full-lifetime effects. [Gate routing closeout](e03-gate-routing-closeout.md)

## Fixed schedules

Reuse changing panel 24576 and all 1,024 matched winner and lifetime combinations from the gate routing run. There are eight ancestors 54001–54008, two winner origins per ancestor, and 64 lifetimes per winner. Pin the scored manifest SHA-256 `75c783b267f7dabd6b24efb3005f2dce29f07542621e63968e616fa4bb9c0feb` and the verified routing cells and report SHA-256 digests `243aed229cb6caffe98f6f6472133919304cf085bb5b5cfc79e52fec301e8f2d` and `5282f4ead412e40e2a153e1635eb4fe9fb00be4bf1f6352932eae4bec7f7724c`, respectively.

Each matched group reuses the exact transferred weight from its archived donor. Start from fresh lifetime state with frozen weights. Construct two disjoint masks from the archived conflict mask. The first retains mutes in the first six choices of blocks whose better arm actually changed. The second retains every other mute, including those in the opening block, in blocks that repeat the previous mapping, and later within switched blocks. The archived oracle mask identifies these evaluation windows. Each run uses its fixed mask and receives feedback for its own choices from the shared potential reward draws.

| Condition | First-six conflict mutes | Outside-window conflict mutes |
|---|---|---|
| `always` | Omitted from schedule | Omitted from schedule |
| `all` | Applied | Applied |
| `first_six` | Applied | Omitted from schedule |
| `outside` | Omitted from schedule | Applied |

The all-mutes schedule must replay the archived closed-loop trajectory exactly. The two partitions continue to follow their saved indices if their subsequent feedback differs. The partition uses the realized switch times and the conflict trajectory from the previous run. It measures interventions on these archived lifetimes.

## Readouts and checks

The primary contrast is first-six only minus all mutes in full-lifetime optimal choices. Read out each condition's full lifetime, first six choices after actual switches, and all other choices. For each window, report the effect of enabling each part of the mask with the other part both present and absent. Report the interaction as all minus first-six only minus outside-only plus always-on. Also compare first-six only with the archived frozen zero gate on these same draws. Pool both origins and all their lifetimes within each ancestor. Weight ancestors equally and use the established descriptive 95% percentile intervals from 10,000 paired ancestor resamples with seed `0x4530332d50414952`.

1. Removing the outside mutes while keeping the early mutes must recover at least one percentage point of full-lifetime accuracy over all mutes, with a positive interval lower bound.
2. Keeping only the early mutes must improve first-six accuracy by at least five points over always-on, with a positive interval lower bound.

Report both diagnostic checks and every contrast after the single fixed run. The verified stable results from the routing assay provide context. All stable mutes are outside switch windows by definition.

## Work and verification

| Quantity | Archived trajectory replays | Partitioned lifetimes | Total |
|---|---:|---:|---:|
| Lifetimes | 2,048 | 2,048 | 4,096 |
| Choices | 393,216 | 393,216 | 786,432 |
| Synapse operations before omission | 18,087,936 | 18,087,936 | 36,175,872 |
| Neuron operations | 4,325,376 | 4,325,376 | 8,650,752 |
| Scheduled mutes | 55,067 | 55,067 | 110,134 |
| Synapse operations after omission | 18,032,869 | 18,032,869 | 36,065,738 |

Partition 196,608 saved mask positions before execution. Count one avoided synapse operation per mute. The replay uses the archived terminal weight with zero online plastic updates and zero policy or schedule draws.

Pin the protocol, worker, audit sources, and archive digests. Require the always-on and full-conflict trajectory fingerprints, feedback and gate bits to match the prior assay. Reconstruct the original conflict mask from archived feedback, reconstruct the switch window from the panel keys, and check every applied mask and chosen reward. Require feedback agreement until the first mask difference and exact trajectory fingerprints when masks coincide. Require unchanged inputs and a single byte-identical serial replay. Preserve any incomplete outcome with its receipt.

```sh
mkdir runs/e03-gate-localization-001
build/release/nbl e03-gate-localization --run runs/e03-pilot-001 --routing-cells runs/e03-gate-routing-001/cells.csv --workers 4 > runs/e03-gate-localization-001/cells.csv
build/release/nbl e03-gate-localization --run runs/e03-pilot-001 --routing-cells runs/e03-gate-routing-001/cells.csv --workers 1 > runs/e03-gate-localization-001/serial.csv
cmp runs/e03-gate-localization-001/cells.csv runs/e03-gate-localization-001/serial.csv
python3 -B scripts/analyze-e03-gate-localization.py runs/e03-pilot-001/registration/manifest.toml runs/e03-gate-routing-001/cells.csv runs/e03-gate-localization-001/cells.csv > runs/e03-gate-localization-001/report.md
```

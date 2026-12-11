# E03 whole-lifetime reset timing protocol

The early joint reset gained 2.38 percentage points over frozen weights, short of the five-point development criterion. Its accuracy still lagged frozen weights in the first six choices after a switch. This diagnosis tests how much of the gap to immediate oracle resets comes from the timing of an existing reset, other resets, and switches with no matched reset. [Recurrence reset closeout](e03-recurrence-closeout.md)

## Matched schedules

Use the same 16 archived winners from ancestors 54001 through 54008 and the exact changing and stable lifetimes from the recurrence experiment. Pin the scored pilot manifest SHA-256 `75c783b267f7dabd6b24efb3005f2dce29f07542621e63968e616fa4bb9c0feb` and the recurrence cells SHA-256 `010efb9f3e85d5d2f997a4c2c290df6bf215897e8e87a6ff1ff686313c845c7b`.

Replay the early joint detector and the oracle at each winner, panel, and lifetime. For each true switch, match the first applied early joint reset before any of the first twelve choices in the switched block. A reset immediately before the first choice qualifies. Match at most one reset per switch. Call the remaining resets unmatched. This group can include late responses and additional resets in a switch window.

| CSV condition | Applied schedule |
|---|---|
| `early_recurrence` | Replay the observable detector on its own outcomes |
| `advanced` | Move each matched reset to the first switched choice and keep all unmatched reset times |
| `matched` | Keep the matched resets at their original times |
| `matched_advanced` | Keep the matched resets and move them to the first switched choice |
| `oracle` | Replay the reset immediately before the first choice of every true switch |

The three edited schedules are fixed from the source replay before the intervention lifetime starts. Advance preserves the exact reset count and matched switch set in each lifetime. Removing unmatched resets and advancing matched times form a crossed comparison. The final step from matched advanced to oracle adds resets only at switches that had no match.

Each reset restores inherited weights, clears eligibility, restores the baseline and zeroes recurrent activations. Every condition keeps the normal prior-action and reward observation and learns from its own actual rewards. Intervention schedules may use the true switch times. The network continues to receive the normal observations. Potential rewards, inherited weights, and sign draws are paired.

| Quantity | Registered workload |
|---|---:|
| Archive control lifetimes | 4,096 |
| Edited schedule lifetimes | 6,144 |
| Environment choices | 1,966,080 |
| Synapse operations and plastic updates, each | 78,643,200 |
| Neuron operations | 19,660,800 |
| Sign draws | 1,966,080 |
| Detector observations | 393,216 |
| Applied joint resets | At most 148,480 |
| Plastic edge restores and trace clears | At most 5,939,200 |
| Activation zero writes | At most 2,227,200 |

The early joint source and its advanced schedule have at most 31 resets per lifetime. Each of the other three schedules has at most seven resets in changing lifetimes and zero in stable lifetimes. The frozen and continuous references used by the audit come from the archived tapes.

## Readouts

The primary contrast is advanced minus the early joint source in whole-lifetime changing optimal choices. Report removal at the original timings, removal after advancing, advancing after removal, the interaction, and the effect of adding the missing switches. The last three steps along the advance, remove and add path sum to the full oracle gap. Report rates against the frozen reference to locate effects relative to the prior five-point development margin. The stable endpoint is expected reward, computed as 0.2 plus 0.6 times the optimal-choice fraction. Pool both origins within ancestor, weight ancestors equally, and use descriptive 95% intervals from 10,000 whole-ancestor resamples with seed `0x4530332d50414952`.

Report matched, missed, advanced and unmatched reset counts, the median matched delay, and optimal choices in the first six switched decisions. Separately partition the original early-joint-minus-frozen changing result into initial blocks, repeated blocks, the first six switched choices before and after the first matched reset, and the remaining switched choices. Use the same source-defined positions for both tapes. Normalize every contribution by the full changing-panel denominator so the contributions sum to the archived 2.38-point gain. The phase partition is descriptive. The edited schedule contrasts measure the effects of the specified interventions on these saved controllers.

## Verification

Require all early joint and oracle replays to match the recorded rows before publishing results. The independent audit reconstructs reward streams, switch times, early triggers and edited schedules, checks reset and work counts, and verifies that decisions agree before schedules diverge. Identical schedules must reproduce trajectories exactly. Check exact serial replay and unchanged source digests. Preserve failed or incomplete evidence and its diagnostics.

```sh
mkdir runs/e03-reset-timing-001
build/release/nbl e03-reset-timing --run runs/e03-pilot-001 --recurrence-cells runs/e03-recurrence-001/cells.csv --workers 4 > runs/e03-reset-timing-001/cells.csv
build/release/nbl e03-reset-timing --run runs/e03-pilot-001 --recurrence-cells runs/e03-recurrence-001/cells.csv --workers 1 > runs/e03-reset-timing-001/serial.csv
cmp runs/e03-reset-timing-001/cells.csv runs/e03-reset-timing-001/serial.csv
python3 -B scripts/analyze-e03-reset-timing.py runs/e03-pilot-001/registration/manifest.toml runs/e03-recurrence-001/cells.csv runs/e03-reset-timing-001/cells.csv > runs/e03-reset-timing-001/report.md
```

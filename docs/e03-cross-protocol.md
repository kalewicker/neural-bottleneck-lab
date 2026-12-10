# E03 saved-winner crossover protocol

The scored T02 pilot found a −7.40 percentage-point reward-versus-sham gap. This diagnostic uses all 32 final winners from that run to measure how genome selection and the assessment rule contribute to the gap. The eight ancestors and the two public assessment panels are the same as in the scored pilot. [Pilot closeout](e03-pilot-closeout.md)

## Fixed schedule

The source is `runs/e03-pilot-001/` at the recorded scored build `6a6a15b6b755539a803328621c1b06e4450e60c716ad3bc30ed77d27e2f09d25`. The manifest SHA-256 is `75c783b267f7dabd6b24efb3005f2dce29f07542621e63968e616fa4bb9c0feb`. The source archive is read-only. Each final checkpoint supplies the winner recorded by the scored pilot.

For each of seeds 54001 through 54008, assess each of the four archived winners under static, Hebbian, reward-modulated, and sham rules. Each cell uses the same 64 changing-context and 64 fixed-context lifetimes as E03. Each lifetime starts with the archived genome and fresh lifetime state. Within a cell, feedback and observations follow its own actions against the shared environment draws. The reward and sham rules use the registered sign stream. Static is the frozen-weight assessment.

Before scoring new combinations, the runner reproduces 88 unique archive controls. These are the original-rule diagonal on both panels and the changing-context static column. Changing-context controls compare choice counts, trajectories and block windows. Fixed-context controls compare the saved choice counts. An archive mismatch terminates the assessment. Every source winner must match the registered seed, ancestor and final generation.

| Work | Fixed count |
|---|---:|
| Ancestors | 8 |
| Saved winners | 32 |
| Assessment cells | 256 |
| Environment choices | 3,145,728 |
| Synapse operations | 125,829,120 |
| Plastic updates | 94,371,840 |
| Reward and sham sign draws | 1,572,864 |

## Contrasts

Let `Y(origin, rule)` be a winner's optimal-arm choice fraction on the changing-context panel. For the primary reward-versus-sham contrast, use `R` for reward and `S` for sham. Compute each contrast within an ancestor.

| Contrast | Formula |
|---|---|
| Original gap | `Y(R,R) − Y(S,S)` |
| Selected-genome component | `[Y(R,R) − Y(S,R) + Y(R,S) − Y(S,S)] / 2` |
| Assessment-rule component | `[Y(R,R) − Y(R,S) + Y(S,R) − Y(S,S)] / 2` |
| Interaction | `[Y(R,R) − Y(R,S)] − [Y(S,R) − Y(S,S)]` |

The two components sum to the original gap. The interaction measures how much the rule contrast changes between the two saved genomes. The same contrasts against static and on the fixed-context panel are secondary. The fixed-context endpoint is expected reward `0.8 − 0.6 × inferior-arm fraction`.

Report all cells, each ancestor's primary components, and the mean and descriptive 95% percentile interval for each contrast. Resample whole ancestors 10,000 times using the E03 bootstrap stream `0x4530332d50414952`. The contrasts condition on the saved winners and reuse the E03 development panels. The horizon and cohort end with the last scheduled cell.

## Reproduction

```sh
mkdir runs/e03-cross-001
build/release/nbl e03-cross --run runs/e03-pilot-001 --workers 4 > runs/e03-cross-001/cells.csv
python3 scripts/analyze-e03-cross.py runs/e03-pilot-001 runs/e03-cross-001/cells.csv > runs/e03-cross-001/report.md
```

The analysis uses Python 3.11 or later and checks the archive controls, schedule and counters independently from the runner.

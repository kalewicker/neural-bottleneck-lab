# E03-T02 scored pilot closeout

Reward modulation yielded fewer optimal-arm choices than the matched sham in **all eight ancestors**. The mean paired effect was **−7.40 percentage points**, with a descriptive 95% bootstrap interval of **[−12.14, −3.46]**. The preregistered development margin was **+5.00 points**. [Frozen protocol](https://github.com/kalewicker/neural-bottleneck-lab/blob/93f2e91e9ba4cdfe6eeb82a6055055a1c5957939/docs/e03-pilot.md)

## Execution

The four-worker Release run on arm64 macOS established all eight ancestors and completed all 32 branches. Each ancestral elite chose the optimal arm on all 12,288 choices of its fixed-context establishment panel. Execution took 15.77 seconds against the 900-second evaluation cap.

| Counter | Reserved | Recorded |
|---|---:|---:|
| Environment choices | 166,920,192 | 166,920,192 |
| Synapse operations | 6,676,807,680 | 6,676,807,680 |
| Plastic updates | 4,742,184,960 | 4,742,184,960 |

The frozen migration trajectories matched across all four forks within each ancestor. Reward and sham matched sign draws, assessment sign streams, synapse operations and plastic-update counts. The final assessments supplied all eight complete four-arm cases.

## Paired effects

All entries are percentage-point differences averaged over ancestors. The first three contrasts measure optimal-arm choice fraction on the changing-context panel. The stability contrast measures expected reward on the separate fixed-context panel. Intervals come from the registered 10,000 bootstrap resamples of whole ancestors.

| Contrast | Mean | Median | 95% interval | Development margin |
|---|---:|---:|---:|---:|
| Reward minus sham | −7.40 | −4.85 | [−12.14, −3.46] | +5.00 |
| Reward minus static | −9.91 | −8.95 | [−14.91, −4.98] | +5.00 |
| Reward intact minus frozen | −1.86 | −1.73 | [−3.68, +0.01] | +5.00 |
| Reward stable minus ancestor | −4.47 | −3.57 | [−6.34, −2.93] | −3.00 |

The reward arm's intact-minus-frozen interval spans zero. The stable-context mean fell below the allowed 3-point loss, and the interval includes that guardrail. The arm comparisons measure evolution and assessment under each rule. The freeze comparison measures the effect of assessment-time updates on the selected reward-arm genome.

| Ancestor seed | Reward minus sham | Reward minus static | Reward intact minus frozen | Reward stable minus ancestor |
|---:|---:|---:|---:|---:|
| 54001 | −2.74 | −5.66 | −0.06 | −4.19 |
| 54002 | −18.81 | +1.03 | −5.37 | −2.94 |
| 54003 | −5.78 | −11.32 | −3.87 | −2.39 |
| 54004 | −6.47 | −11.06 | +0.33 | −9.87 |
| 54005 | −16.96 | −20.06 | +2.67 | −4.82 |
| 54006 | −3.91 | −3.97 | −1.06 | −2.61 |
| 54007 | −1.99 | −6.84 | −2.39 | −6.82 |
| 54008 | −2.57 | −21.43 | −5.10 | −2.14 |

## Assessment profiles

These means describe the intact winners. Early and late denote the first and last six choices per block. The static arm increased from 67.84% to 87.03% within blocks using fixed weights.

| Treatment | Optimal choices overall | Early | Late | Fixed-context expected reward |
|---|---:|---:|---:|---:|
| Static | 81.57% | 67.84% | 87.03% | 76.72% |
| Hebbian | 57.52% | 56.58% | 57.86% | 57.74% |
| Reward-modulated | 71.66% | 62.25% | 77.65% | 75.53% |
| Sham | 79.06% | 65.82% | 83.87% | 68.01% |

This is a negative development result for the registered reward-modulated rule in T02.

## Provenance and verification

The scored run used source revision `93f2e91e9ba4cdfe6eeb82a6055055a1c5957939` and reference build `6a6a15b6b755539a803328621c1b06e4450e60c716ad3bc30ed77d27e2f09d25`. All five Release tests passed before launch. A read-only replay with two workers matched the archived run. An independent audit checked 104 checkpoint CRCs and fork origins, reconciled the 3,360 generation records and work totals, and recomputed every paired effect and bootstrap interval.

| Artifact | SHA-256 |
|---|---|
| Registered manifest | `75c783b267f7dabd6b24efb3005f2dce29f07542621e63968e616fa4bb9c0feb` |
| Archived executable | `3046c05e14feb14c6de2483c292317a3a97a8ed0da0714d34c8410bd93803a9d` |
| Registration plan | `32b184fe9b47177a903fa8280aa869322fc386952e3ae92a4588d3db6932fc5a` |
| Case CSV | `09e5823f6fc88169e5d0521470733dc99e572e63a38bb08a0f6006fd40fea3d5` |
| Branch CSV | `4baffae480ba241b5cde4441e0ca50bbfc0094d075282b735a22913d227aa2dd` |
| Assessment windows CSV | `fcfbb6ffd831af9d081c5643b4b99cf1a4afff5365ee96742ee126dacfc3b221` |
| Paired effects CSV | `31c7231e94d60fc41fe0314c99a556a8a5656ed858556b468901b8ebc4606c38` |
| Paired analysis report | `322141eb6da8ed4df58e628d8812061db7abbb2bc11f2145ba0714d335a59d3e` |

The workspace has the full run in `runs/e03-pilot-001/` and the launch receipt, archived executable, replay log and audit in `runs/e03-pilot-001-launch/`.

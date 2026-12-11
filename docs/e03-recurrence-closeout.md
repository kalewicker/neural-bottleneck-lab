# E03 whole-lifetime recurrence reset closeout

Clearing recurrent activations at the early plastic reset improved full-lifetime optimal choices by **0.76 percentage points** over early plastic reset alone. The combined policy used only past actions and rewards and gained **3.53 points** over its time-shifted, count-matched control. Its gain over frozen weights was **2.38 points**, below the registered five-point replication requirement. [Registered protocol](e03-recurrence-protocol.md)

## Whole-lifetime performance

Each of eight ancestors contributed both archived winners. Within ancestor, estimates pool the winners and their 64 paired lifetimes per panel. The reported means weight ancestors equally. Contrasts use unrounded estimates and descriptive 95% intervals from whole-ancestor resampling.

| Policy | Changing optimal choices | Stable expected reward |
|---|---:|---:|
| Continuous reward learning | 71.11% | 75.69% |
| Plastic reset after confirmed reversal | 77.54% | 75.64% |
| Early plastic reset | 79.35% | 73.74% |
| Early plastic and recurrence reset | 80.11% | 73.57% |
| Time-shifted joint reset | 76.58% | 73.54% |
| Oracle joint reset | 84.18% | 75.69% |
| Frozen inherited weights | 77.73% | 67.52% |

| Registered comparison | Effect in points | 95% interval | Criterion | Result |
|---|---:|---:|---|---|
| Joint minus early plastic, changing | +0.76 | [+0.34, +1.21] | Positive lower bound | Pass |
| Joint minus time-shifted, changing | +3.53 | [+2.20, +5.10] | Positive lower bound | Pass |
| Joint minus continuous, changing | +8.99 | [+6.80, +11.06] | At least +5.00 | Pass |
| Joint minus frozen, changing | +2.38 | [+1.30, +3.82] | At least +5.00 | Fail |
| Joint minus continuous, stable | −2.13 | [−2.58, −1.63] | At least −3.00 | Pass |

Changing-context performance rose by 1.81 points when the plastic-only policy moved from confirmed to early resets (95% interval +0.96 to +2.63). Adding recurrence clearing on that early rule supplied the additional 0.76-point gain. These are comparisons between policies that each act on their own histories.

## Timing and switch recovery

| Policy | Switches reset within first six choices | Optimal choices in first six | Optimal choices in last six | Stable resets per 1,000 choices |
|---|---:|---:|---:|---:|
| Plastic reset after confirmed reversal | 315 / 3,512 | 34.70% | 82.63% | 0.29 |
| Early plastic reset | 2,824 / 3,512 | 39.06% | 84.13% | 7.02 |
| Early joint reset | 2,825 / 3,512 | 40.74% | 84.75% | 7.00 |
| Time-shifted joint reset | 502 / 3,512 | 44.89% | 79.43% | 7.00 |
| Oracle joint reset | 3,512 / 3,512 | 66.98% | 85.29% | 0.00 |
| Frozen inherited weights | 0 / 3,512 | 49.50% | 81.93% | 0.00 |

The early joint policy reset before at least one of the first six choices in roughly four of five switches. Several choices could still precede its reset. Over that window it trailed frozen weights, while it outperformed frozen weights in the last six choices. The oracle reset before the first switched choice and gained 6.45 points over frozen weights across the changing panel (95% interval +4.13 to +8.86). The oracle had access to actual switch timing and applied fewer resets than the early joint policy.

## Verification

The protocol was committed at `9ccf1ee` before the run. All 32 archived controls and 14,336 new lifetimes matched the registered schedule. Four-worker and serial output were byte-identical. The independent audit reconstructed rewards, switch times, detector schedules, rotated schedules, and the logical work ledger. All 177 source file digests remained the same. Release and ASan/UBSan suites each passed five tests. The previous reset and switch-state outputs and their audits also reproduced exactly.

The run charged 3,145,728 choices, 25,135 applied plastic resets and 232,950 activation writes. The local `runs/e03-recurrence-001/` directory contains the tapes and receipts. The cells SHA-256 is `010efb9f3e85d5d2f997a4c2c290df6bf215897e8e87a6ff1ff686313c845c7b`. The generated report SHA-256 is `1a10b3d193523e90bff0bcf72fb027100358bcd8418176eed7521c3b8ee42d58`.

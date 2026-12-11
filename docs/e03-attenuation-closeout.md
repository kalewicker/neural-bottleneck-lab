# E03 recurrence attenuation closeout

Discounting recurrent activations on weak reward evidence reduced changing-context accuracy by an estimated **0.55 percentage points** compared with confirmed joint resets alone. The early-switch readout rose from 34.73% to 35.07% optimal choices. The candidate finished **1.42 points below frozen weights** over full changing lifetimes and passed three of five registered development criteria. [Registered protocol](e03-attenuation-protocol.md)

## Whole-lifetime performance

The eight ancestors each contributed both saved winner origins. Full-lifetime estimates pool winners and lifetimes within ancestor and then weight ancestors equally. The first-six-choice readout pools all switched blocks. Intervals are descriptive 95% paired whole-ancestor bootstrap intervals.

| Policy | Changing optimal choices | First six choices after switches | Stable expected reward |
|---|---:|---:|---:|
| Continuous reward learning | 70.79% | 36.88% | 76.01% |
| Confirmed joint reset | 77.36% | 34.73% | 75.95% |
| Early joint reset | 80.18% | 40.45% | 73.92% |
| Attenuation with confirmed reset | 76.82% | 35.07% | 75.90% |
| Attenuation with early reset | 78.79% | 39.98% | 73.87% |
| Time-shifted candidate schedule | 74.80% | 45.24% | 75.45% |
| Oracle joint reset | 84.41% | 67.65% | 76.01% |
| Frozen inherited weights | 78.24% | 49.50% | 67.72% |

| Registered criterion for attenuation with confirmed reset | Effect in points | 95% interval | Result |
|---|---:|---:|---|
| Changing versus confirmed reset. Positive lower bound | −0.55 | [−1.67, +0.49] | Fail |
| Changing versus time-shifted schedule. Positive lower bound | +2.02 | [+0.85, +3.13] | Pass |
| Changing versus continuous. At least +5.00 | +6.03 | [+4.22, +7.78] | Pass |
| Changing versus frozen. At least +5.00 | −1.42 | [−2.88, −0.13] | Fail |
| Stable versus continuous. At least −3.00 | −0.11 | [−1.26, +0.98] | Pass |

## Effect of attenuation and reset confirmation

| Paired contrast | Changing optimal choices in points | Stable expected reward in points |
|---|---:|---:|
| Attenuation under confirmed reset | −0.55 [−1.67, +0.49] | −0.04 [−1.18, +1.02] |
| Attenuation under early reset | −1.39 [−2.97, +0.14] | −0.05 [−1.28, +1.15] |
| Confirmed reset minus early reset, without attenuation | −2.82 [−3.78, −1.79] | +2.03 [+1.55, +2.46] |
| Difference between the two attenuation effects | +0.84 [−0.02, +1.77] | +0.00 [−0.42, +0.48] |

The candidate attenuated or reset state during the first six choices in 3,568 of the 3,570 switched blocks. It used attenuation on 240.73 of every 1,000 stable choices and applied 0.23 stable joint resets per 1,000 choices. Its stable expected reward was close to the confirmed joint control. The gain relative to the rotated schedule shows that placement helped this intervention schedule. The comparison against the confirmed joint control measures the added effect of attenuation under the same reset rule.

The original early joint policy had the highest changing-context score among the observable policies in this assay. The oracle, which used the true switch time, gained 6.17 points over frozen weights (95% interval +3.97 to +8.46). The attenuation candidate reached most early switch windows and left a large gap to that oracle. These effects apply to the fixed gain rule on the archived winners and public panels.

## Verification

The protocol was committed at `926e53f` before execution. All 32 archive controls matched and all 16,384 fresh lifetimes completed. Four-worker and serial output matched byte-for-byte. The independent audit reconstructed potential rewards, trigger schedules, per-choice gains, rotated schedules, and the work ledger. All 195 input file digests remained identical. Release and ASan/UBSan suites each passed five tests. The earlier reset, recurrence, and timing outputs also reproduced exactly.

The run charged 3,538,944 choices, 26,518 joint resets, 397,770 activation zero writes, and 3,328,680 attenuation multiplications and writes each. The local `runs/e03-attenuation-001/` directory contains the tapes and receipts. The cells SHA-256 is `3adf914642e939ad369e40bd0b06330527e9081b11344a7fc89775b04a132190`. The generated report SHA-256 is `2671a84f4012e7af81391f97cca34eebf4e54b36ab2ccc1f0335da7b02da6a9c`.

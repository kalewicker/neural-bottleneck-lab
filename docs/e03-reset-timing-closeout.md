# E03 whole-lifetime reset timing closeout

Advancing the same resets to the true switch time recovered **3.26 of the oracle's 4.07 percentage-point advantage**. The intervention held the number of resets fixed in each lifetime. Removing unmatched resets restored **2.13 points** of stable expected reward. [Registered protocol](e03-reset-timing-protocol.md)

## Whole-lifetime timing effects

The original joint policy matched 3,369 of 3,512 switches within the first twelve choices. The median match came after three choices in the new context. Advancing the matches moved 3,347 reset times and retained all 1,263 unmatched changing-panel resets at their original times.

| Step along the registered path | Changing optimal choices | Added effect in points | 95% interval | Stable expected reward |
|---|---:|---:|---:|---:|
| Observable early joint reset | 80.11% | — | — | 73.57% |
| Advance matched resets | 83.36% | +3.26 | [+1.97, +4.35] | 73.57% |
| Remove unmatched resets after advancing | 83.53% | +0.16 | [−0.21, +0.52] | 75.69% |
| Add the 143 switches with no match | 84.18% | +0.65 | [+0.39, +0.89] | 75.69% |

At their original times, removing unmatched resets changed the changing-context result by less than 0.01 points (95% interval −0.43 to +0.38). Removing the 1,377 stable resets restored the continuous learner's stable outcome of 75.69% expected reward, a gain of 2.13 points (95% interval +1.63 to +2.58). In changing contexts, advancing alone lifted the first-six-choice rate from 40.74% to 66.33%. Its full-lifetime point estimate was 5.64 points above frozen weights, with a 95% interval from +3.47 to +7.81. The schedule editor used true switch times to produce that estimate.

## Where the observable policy lost choices

The table compares the original early joint policy with frozen weights on identical choice positions. The early joint policy's matched reset time determines the before and after groups for both tapes. Unrounded contributions use the full changing-panel denominator and sum to the 2.38-point archived gain.

| Phase | Paired choices | Early joint optimal | Frozen optimal | Contribution in points |
|---|---:|---:|---:|---:|
| Initial block | 24,576 | 80.05% | 78.56% | +0.19 |
| Repeated blocks | 87,744 | 88.40% | 81.58% | +3.05 |
| First six switched choices before reset | 13,389 | 24.12% | 34.49% | −0.71 |
| First six switched choices after reset | 7,683 | 69.69% | 75.65% | −0.23 |
| Remaining switched choices | 63,216 | 81.74% | 81.47% | +0.09 |

The first-six window cost 0.94 points over the full lifetime, with about three quarters of that deficit occurring before a matched reset. The reset timing intervention and this descriptive partition both locate the main changing-context loss in early recovery. The stable comparison isolates a separate cost from applying resets in a context that never changes.

## Verification

The protocol was committed at `57c66c1` before execution. All 4,096 archived lifetimes reproduced exactly and all 6,144 edited-schedule lifetimes completed across eight ancestors. Four-worker and serial outputs matched byte-for-byte. The independent audit checked reward streams, schedules, unchanged prefixes, identical-schedule trajectories, work, and the phase accounting. All 186 input file digests matched before and after. Release and ASan/UBSan suites each passed five tests. The preceding recurrence cells and report also reproduced byte-for-byte.

The run charged 1,966,080 choices, 22,268 resets, and 334,020 activation writes. The local `runs/e03-reset-timing-001/` directory contains the tapes and receipts. The cells SHA-256 is `f709ff6eabc0fd9464e5c157fd2fd7fc831fab15d88a0a12cdb8d4bb81ac22de`. The generated report SHA-256 is `e5bc9ba5cddbf47ee92094c832e00301bd9e921f92b3334e1e1f2df0a0c32715`.

# E03 observable evidence benchmark closeout

The clock-free Bayesian policy reached **90.30%** optimal choices on the changing panel, **10.12 percentage points** above early joint reset. A Bayesian readout on the neural controller's actual action and reward histories gained **9.96 points** on those same decision positions. The advantage appeared over the full lifetime. In the first six choices after a switch, the Bayesian policy scored 38.83% and the early-joint controller scored 40.53%. [Registered protocol](e03-observers-protocol.md)

## Performance

| Policy or readout | Changing full lifetime | First switched choice | First six switched choices | Stable expected reward |
|---|---:|---:|---:|---:|
| Clipped count | 88.91% | 0.72% | 26.85% | 79.09% |
| Stationary Bayesian | 62.93% | 26.17% | 28.20% | 79.60% |
| Clock-free Bayesian | 90.30% | 2.36% | 38.83% | 78.47% |
| Block-clock Bayesian | 94.14% | 50.09% | 79.79% | 76.51% |
| Continuous reward learning | 70.79% | 19.69% | 36.89% | 76.01% |
| Frozen inherited weights | 78.24% | 16.40% | 49.49% | 67.72% |
| Early joint reset | 80.18% | 12.94% | 40.53% | 73.92% |
| Oracle joint reset | 84.41% | 43.15% | 67.68% | 76.01% |
| Clock-free readout on early-joint tapes | 90.14% | 2.10% | 38.15% | 78.48% |

Each result weights the eight ancestors equally, including in the switched windows. The attenuation closeout pooled switched choices across ancestors for its window summaries. Each neural reference includes both winner origins. Every authored on-policy observer shares the potential reward draws with those references and receives its own chosen rewards.

| Paired comparison | Effect in points | 95% interval |
|---|---:|---:|
| Clock-free minus early joint over changing lifetimes | +10.12 | [+7.25, +14.21] |
| Clock-free minus frozen over changing lifetimes | +12.06 | [+9.06, +16.02] |
| Clock-free minus clipped count over changing lifetimes | +1.39 | [+1.23, +1.55] |
| Clock-free minus early joint in the first six switched choices | −1.71 | [−11.65, +6.67] |
| Block clock minus clock-free in the first six switched choices | +40.96 | [+40.07, +41.75] |
| Clock-free readout minus logged early joint actions over changing lifetimes | +9.96 | [+7.10, +14.06] |
| Clock-free minus continuous learning in stable expected reward | +2.46 | [+1.06, +4.10] |

## What the evidence supports

A direct readout of the same action and reward stream captured substantially more correct choices over the full lifetime on these panels. The clock-free readout on archived early-joint trajectories used each logged decision's prior feedback to predict one action. Its posterior then advanced on the logged action and outcome. The on-policy result supplies the separate measurement with feedback from the Bayesian policy's own actions.

The block-clock observer used the known 24-choice boundary to start a fresh prior. It reached 79.79% optimal choices in the first six switched decisions, compared with 38.83% for the clock-free policy. The exact block-clock model gives **94.22%** optimal choices over all 24 decisions and **80.57%** over the first six. With a uniform prior it starts at 50%, rises to 80% after one vote, and reaches 94.21% after five votes. This is an exact reference under the specified known-boundary model. The measured clock-free comparison uses a fixed 1/48 hazard and the observed task draws.

The authored clock-free policy exceeded the earlier five-point changing margin and the stable reward reference. That result establishes performance available to a direct evidence policy on this task. The early switched window still distinguishes the known-boundary and clock-free policies, and evolved use of the evidence remains a separate question.

## Verification

The protocol was committed at `0a39096` before the benchmark. The repeat matched all 4,096 observer lifetimes byte-for-byte. The audit verified the 786,432 observer decisions and 8,192 archived lifetimes, then scored 393,216 predictions on the early-joint tapes. The hazard actions matched the independently represented normalized rational posterior. Explicit enumeration matched the exact calculation after zero through eight votes. All 204 source digests were unchanged, the earlier timing and attenuation reports regenerated exactly, and all five release tests passed.

The local `runs/e03-observers-001/` directory contains the benchmark tapes and receipts. The cells SHA-256 is `e87e0e9e32247dc3ef9f778a58cbdb849fad31e6422d2c9dc1ec29c0686a8c5e`. The generated report SHA-256 is `4cb6af12c557049d2c1490e154991e76cd9ad155ce40a0f0cef4890e3d242a80`.

# E03 local evidence readout closeout

A single zero-initialized output connection learned a positive weight in all 2,048 reward-trained lifetimes. It increased changing-context optimal choices by **2.63 percentage points over sham** and **2.09 points over the frozen parent**. Both gains fell below the registered five-point margins. The same edit with an inherited gain of +2 improved changing performance by **5.72 points over frozen**. [Registered protocol](e03-evidence-readout-protocol.md)

## Performance

The same 16 winners supplied all four edited conditions on both panels. Ancestor-level estimates pool the two origins and their lifetimes, then weight the eight ancestors equally. This also applies to the first-six-choice column. Paired contrasts use unrounded values.

| Condition | Changing optimal choices | First six switched choices | Stable expected reward |
|---|---:|---:|---:|
| Frozen zero-gated edit | 78.24% | 49.49% | 67.72% |
| Reward-trained gate | 80.33% | 41.61% | 72.70% |
| Sham-trained gate | 77.69% | 49.90% | 67.15% |
| Fixed gain of +2 | 83.96% | 24.84% | 76.31% |
| Continuous reward learning | 70.79% | 36.89% | 76.01% |
| Early joint reset | 80.18% | 40.53% | 73.92% |
| Clock-free observer | 90.30% | 38.83% | 78.47% |

| Paired comparison | Effect in points | 95% interval |
|---|---:|---:|
| Reward minus sham, changing | +2.63 | [+1.09, +4.56] |
| Reward minus frozen, changing | +2.09 | [+0.99, +3.27] |
| Fixed gain minus frozen, changing | +5.72 | [+3.17, +8.74] |
| Reward minus fixed gain, changing | −3.64 | [−6.08, −1.74] |
| Reward minus early joint reset, changing | +0.14 | [−0.64, +1.05] |
| Reward minus clock-free observer, changing | −9.97 | [−13.35, −7.57] |
| Reward minus continuous, stable | −3.31 | [−4.80, −1.94] |
| Reward minus frozen, stable | +4.98 | [+2.55, +7.72] |

The reward-trained edit passed one of the four development criteria. Its interval against sham had a positive lower bound. Its changing gains against sham and frozen missed the five-point targets, and its stable estimate was 0.31 points beyond the allowed loss against continuous learning.

## What the gate learned

| Panel | Mean terminal reward gate | Positive reward gates | Mean terminal sham gate | Positive sham gates |
|---|---:|---:|---:|---:|
| Changing | 0.9192 | 1,024 / 1,024 | 0.0014 | 525 / 1,024 |
| Stable | 1.5143 | 1,024 / 1,024 | −0.0039 | 503 / 1,024 |

Actual rewards consistently increased the terminal gain assigned to the authored evidence feature. The frozen inherited weights and matched sham isolate the effect of the local learning signal on the added edge. The fixed-gain condition shows what this feature can contribute when it is stronger from the start. Its full-lifetime gain came with especially low first-six-choice accuracy after switches. The assay measures local learning of one connection to an authored feature on the archived controllers. Acquisition of the feature itself remains open.

## Verification

The protocol was committed at `8faedb5` before the run. All 8,192 edited lifetimes completed. The 2,048 frozen edits reproduced their parents' complete motor fingerprints and action/reward tapes. All required initial prefixes matched. Serial replay reproduced the four-worker output byte-for-byte. The independent audit reconstructed the binary32 gate updates from the tapes and verified the per-lifetime weight fingerprints, reward draws, and work. All 213 archived input digests remained unchanged. Release and ASan/UBSan suites passed all five tests, and the preceding observer report regenerated exactly.

The run charged 1,572,864 environment choices, 72,351,744 synapse operations, 17,301,504 neuron operations, and 786,432 local updates with matched sign draws. The local `runs/e03-evidence-readout-001/` directory contains the tapes and receipts. The cells SHA-256 is `025e66ad2185256c3efd7987b3575bd6454c55a3a0b059230a8098e72bf272b4`. The generated report SHA-256 is `9a5d27f293fc123dc1d1a0246f957da227cadcb7aea6dcc1e06d4bcb707c281d`.

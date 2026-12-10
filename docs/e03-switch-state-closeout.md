# E03 early switch-state closeout

An immediate plastic reset recovered **13.78 percentage points** over the first six choices after a switch. Clearing recurrent activations after that reset added **19.44 points**. The same recurrence clearing cost **10.96 points** when the changing-panel context repeated. Each comparison starts from the same observable-policy history. [Registered protocol](e03-switch-state-protocol.md)

## What changed the first six choices

The 3,612 switched block starts came from both winner origins in each of the eight ancestors. The table reports optimal-choice rates, pooling the two origins within each ancestor and weighting ancestors equally. The archived frozen row uses that policy's own lifetime history.

| Boundary intervention | First choice | First six choices |
|---|---:|---:|
| Observable continuation | 12.32% | 34.23% |
| Immediate plastic reset | 14.84% | 48.01% |
| Clear recurrence | 28.63% | 46.36% |
| Plastic reset and clear recurrence | 42.90% | 67.44% |
| Neutral first observation | 17.07% | 36.97% |
| Plastic reset and neutral first observation | 20.99% | 51.51% |
| Clear recurrence and neutral first observation | 29.70% | 50.24% |
| All three interventions | 49.42% | 69.80% |
| Archived frozen weights | 16.44% | 49.23% |

| Paired effect on switched blocks | First choice, points [95% interval] | First six choices, points [95% interval] |
|---|---:|---:|
| Immediate plastic reset versus observable continuation | +2.52 [+1.23, +4.11] | +13.78 [+10.23, +16.96] |
| Clear recurrence and neutralize first observation after plastic reset | +34.58 [+30.19, +38.37] | +21.80 [+14.32, +28.74] |
| Clear recurrence after plastic reset | +28.06 [+17.79, +36.31] | +19.44 [+11.40, +26.79] |
| Neutralize first observation after plastic reset | +6.15 [−0.53, +13.58] | +3.51 [+1.10, +6.39] |

Immediate plastic reset brought the six-choice rate close to the archived frozen reference. Its first-choice gain was smaller, while clearing recurrent state changed performance substantially before any new reward. With both recurrent state and the previous observation removed, first-choice accuracy reached 49.42%. Both primary six-choice contrasts were positive in all eight ancestors. The intervals use the registered whole-ancestor bootstrap.

## Context dependence

| Paired effect over six choices | Changing switch | Changing repeat | Stable repeat |
|---|---:|---:|---:|
| Immediate plastic reset | +13.78 | −4.11 | −11.44 |
| Clear recurrence after plastic reset | +19.44 | −10.96 | −11.21 |
| Clear recurrence and neutralize first observation after plastic reset | +21.80 | −13.14 | −14.02 |

There were 3,556 changing-panel repeats and 7,168 stable-panel repeats. The sign reversal shows that recurrent carry can help when the previous context still holds. The evaluator scheduled each intervention at a known block boundary. The results concern six-choice recovery from the saved histories and leave performance under a deployable reset schedule open.

## Verification

The preoutcome registration is commit `a802a82`. All 2,048 observable donor lifetimes matched the previous run, and all 131,072 probes completed. All 2,048 initial block starts passed the no-effect control, and all five starts with an already applied donor reset passed the repeat-reset identity check. The independent audit reconstructed the contexts, potential rewards, detector continuations, and sign fingerprints. Four-worker and serial output matched byte-for-byte. All 168 input digests remained identical. Release and ASan/UBSan suites each passed five tests.

The run charged 1,179,648 choices, including 393,216 on the donors. It applied 65,536 additional boundary plastic resets and 2,735 detector-triggered resets inside probes. The complete tapes and receipts are in local `runs/e03-switch-state-001/`. The cells SHA-256 is `0b4766ad37d19baa7d195251275a4aa73c7f687b5a18a87aed8f61d53938c1a4`. The generated report SHA-256 is `645be9c00f43f169c738c0000196105f2c4a56b952608fdf39e21a82e28e6545`.

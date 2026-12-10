# E03 whole-lifetime plasticity reset closeout

The action-and-reward detector improved whole-lifetime optimal choices over continuous reward learning by **6.80 percentage points**. It gained **0.81 points** over the same reset schedule shifted in time and trailed inherited frozen weights by **0.67 points**. The detector passed three of the four registered development criteria. Its changing-context performance against frozen weights fell short of the required five-point gain. [Registered protocol](e03-reset-protocol.md)

## Whole-lifetime performance

All eight ancestors contributed both archived winner origins. Each cell summarizes 64 fresh lifetimes per winner. Reported contrasts pair conditions within each ancestor, then weight ancestors equally. The 95% intervals use the registered whole-ancestor bootstrap.

| Condition | Changing optimal choices | Stable expected reward |
|---|---:|---:|
| Continuous reward learning | 70.69% | 75.94% |
| Observable resets | 77.49% | 75.86% |
| Yoked resets | 76.67% | 75.82% |
| Oracle switch resets | 82.12% | 75.94% |
| Frozen inherited weights | 78.16% | 67.39% |

| Registered criterion | Estimate in points | 95% interval | Result |
|---|---:|---:|---|
| Observable minus yoked, changing. Lower bound above zero | +0.81 | [+0.38, +1.31] | Pass |
| Observable minus continuous, changing. At least +5.00 | +6.80 | [+5.35, +8.34] | Pass |
| Observable minus frozen, changing. At least +5.00 | −0.67 | [−1.26, +0.00] | Fail |
| Observable minus continuous, stable. At least −3.00 | −0.08 | [−0.12, −0.04] | Pass |

The shifted schedule alone gained 5.98 points over continuous learning in changing contexts (95% interval +4.57 to +7.44). The timing contrast favored the observable detector in all eight ancestors. Observable resets reached 2,869 of 3,612 switches within the first 12 choices, compared with 861 for the shifted schedule. Each applied 3,649 resets in changing contexts and 60 in stable contexts.

## Switch response

| Condition | Optimal choices in first six after a switch | Optimal choices in last six of the switched block |
|---|---:|---:|
| Continuous reward learning | 36.72% | 66.85% |
| Observable resets | 34.03% | 82.99% |
| Yoked resets | 40.32% | 79.86% |
| Oracle switch resets | 47.28% | 85.46% |
| Frozen inherited weights | 49.10% | 82.86% |

The observable detector trailed frozen weights by 15.06 points in the first six choices and was 0.12 points ahead in the last six. Immediate resets using the true switch time gained 11.43 points over continuous learning (95% interval +8.68 to +14.11) and reached 3.96 points above frozen weights on the full changing panel. That last comparison is descriptive. The oracle uses hidden context information. The estimates apply to one authored detector, the archived winners, and the registered task geometry.

## Verification

The preoutcome registration is commit `117392c`. All 32 archive controls matched and all 10,240 fresh lifetimes completed. The four-worker and serial outputs matched byte-for-byte. The Python audit reconstructed potential rewards and all reset schedules and verified the readouts, sign fingerprints, and logical work. SHA-256 digests matched for all 159 archived input files before and after the run. Release and ASan/UBSan suites each passed five tests.

| Quantity | Observed |
|---|---:|
| Environment choices including archive controls | 2,359,296 |
| Synapse operations | 94,371,840 |
| Neuron operations | 23,592,960 |
| Plastic updates | 78,643,200 |
| Sign draws | 1,966,080 |
| Detector observations | 393,216 |
| Schedule draws | 2,048 |
| Applied resets | 11,030 |
| Plastic edges restored and eligibility traces cleared | 441,200 |

The local `runs/e03-resets-001/` directory contains the raw tapes, serial output, input inventory, and generated report. The cells SHA-256 is `67faf8f0345e0cd28d48c3b258b567d0a0365cb6ff7125e0f6755bc7625aaed9`. The generated report SHA-256 is `f18fd211d6b874dbdd015e9306bc21f24083003e2a1a04070a00e1cb65e511e5`.

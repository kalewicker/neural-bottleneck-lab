# E03 transferred gate routing closeout

Muting the transferred weight when observed feedback disagreed with stored evidence improved accuracy in the first six choices after a switch by **15.29 percentage points over always-on** and **10.16 points over the shifted mask**. The rule passed four of five registered checks. Its full-lifetime gain over the frozen zero gate was 2.85 points, short of the five-point requirement, so it stopped at the development screen. [Registered protocol](e03-gate-routing-protocol.md)

## Target results

Every target started with fresh activations and traces. The four transfer conditions received the matching donor's exact gate weight. The conflict policy used recent action and reward feedback and the evidence unit's stored activation. It suppressed the gate's contribution for one decision at a time while the evidence unit and inherited recurrence continued. The shifted control used the same number and circular spacing of mutes within each matched lifetime. Results weight the eight archived ancestors equally.

| Policy | Changing optimal choices | First six switched choices | Reversed stable expected reward |
|---|---:|---:|---:|
| Frozen zero gate | 78.37% | 50.21% | 70.84% |
| Transferred gate always on | 83.03% | 29.62% | 76.64% |
| Conflict-triggered muting | 81.22% | 44.91% | 74.16% |
| Shifted conflict mask | 81.59% | 34.75% | 75.53% |
| Mute at known switches | 85.52% | 49.28% | 76.64% |
| Continuous reward learning | 70.83% | 36.73% | 74.83% |

| Registered criterion | Effect in percentage points | Descriptive 95% interval | Result |
|---|---:|---:|---|
| First six versus always-on. At least +5.00 | +15.29 | [+9.91, +20.79] | Pass |
| First six versus always-on. Positive lower bound | +15.29 | [+9.91, +20.79] | Pass |
| First six versus shifted mask. Positive lower bound | +10.16 | [+5.80, +14.46] | Pass |
| Changing lifetime versus zero gate. At least +5.00 | +2.85 | [−0.34, +5.92] | Fail |
| Reversed stable versus always-on. At least −3.00 | −2.47 | [−4.57, −0.71] | Pass |

The conflict mask covered 3,549 of 3,550 switch windows and the shifted mask covered 2,918. Each muted 55,067 changing decisions and 20.10% of reversed stable decisions. Conflict muting still trailed the zero gate by 5.31 points in the first six after switches. Over changing lifetimes, it trailed always-on by 1.81 points (95% interval −3.67 to −0.10).

Muting exclusively during the first six choices of a known switch gained 19.65 points early (95% interval +16.26 to +23.19) and 2.49 points over the full lifetime (+1.94 to +2.99) versus always-on. That reference used the hidden switch times and left the gate on throughout stable lifetimes. The conflict rule's full-lifetime difference from the equal-count shifted mask was −0.37 points (−2.07 to +1.15).

## Verification

The protocol and auditor were committed at `3762d8f` before execution. All 1,024 reward donor replays matched their archived records and all 12,288 targets completed. Four-worker and serial cells matched byte-for-byte. The independent audit reconstructed potential rewards, switch windows, gate bits, mask schedules and logical work. All 231 archived input digests were unchanged. The prior transfer's cells and report, the prior readout cells and the attenuation report each reproduced exactly. Release and ASan/UBSan suites passed five tests each.

The run charged 196,608 donor choices and 2,359,296 target choices. The 210,476 mutes left 115,001,812 synapse operations. The local `runs/e03-gate-routing-001/` directory contains the tapes and receipts. The cells SHA-256 is `243aed229cb6caffe98f6f6472133919304cf085bb5b5cfc79e52fec301e8f2d`. The generated report SHA-256 is `5282f4ead412e40e2a153e1635eb4fe9fb00be4bf1f6352932eae4bec7f7724c`.

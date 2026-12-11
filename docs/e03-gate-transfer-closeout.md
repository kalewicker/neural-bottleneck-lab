# E03 learned gate transfer closeout

Copying just the reward-trained output weight into fresh lifetimes improved changing-context optimal choices by **5.86 percentage points over sham transfer** and **4.79 points over a frozen zero gate**. The frozen reward transfer passed three of the four criteria. Its gain over the zero gate fell 0.21 points short of the registered margin. [Registered protocol](e03-gate-transfer-protocol.md)

## Target results

Each target starts with fresh activations, eligibility traces, and an ordinary neutral observation. The received gate is the exact terminal binary32 weight from the corresponding donor. The reversed stable panel places the better arm opposite the donor's. Results pool both winner origins within each ancestor and weight the eight ancestors equally.

| Target policy | Changing optimal choices | First six switched choices | Reversed stable expected reward |
|---|---:|---:|---:|
| Frozen zero gate | 78.07% | 49.77% | 70.82% |
| Learn from zero | 80.17% | 41.72% | 73.77% |
| Frozen reward transfer | 82.86% | 29.37% | 76.58% |
| Reward transfer with further learning | 83.36% | 25.42% | 77.62% |
| Frozen sham transfer | 77.00% | 49.88% | 70.04% |
| Authored fixed gain of +2 | 83.65% | 24.93% | 77.70% |
| Continuous reward learning | 70.80% | 36.64% | 74.79% |

| Registered criterion | Effect in points | 95% interval | Result |
|---|---:|---:|---|
| Changing transfer versus sham. At least +5.00 | +5.86 | [+3.17, +8.82] | Pass |
| Changing transfer versus sham. Positive lower bound | +5.86 | [+3.17, +8.82] | Pass |
| Changing transfer versus frozen zero gate. At least +5.00 | +4.79 | [+2.96, +6.58] | Fail |
| Reversed stable transfer versus continuous. At least −3.00 | +1.79 | [−1.11, +5.88] | Pass |

On the reversed stable panel, frozen reward transfer improved expected reward by 5.76 points over the zero gate (95% interval +3.05 to +8.89). In the first six switched choices, the transferred gate chose optimally 29.37% of the time, compared with 49.77% for the zero-gate control.

## Continuing to learn after transfer

| Paired comparison | Changing effect in points | Reversed stable effect in points |
|---|---:|---:|
| Frozen reward transfer minus learning from zero | +2.69 [+1.49, +4.08] | +2.81 [+1.24, +4.67] |
| Further learning minus frozen reward transfer | +0.50 [−0.04, +1.15] | +1.04 [+0.50, +1.70] |
| Reward transfer with further learning minus learning from zero | +3.19 [+1.65, +5.16] | +3.85 [+1.81, +6.35] |
| Frozen reward transfer minus authored fixed gain | −0.79 [−1.69, −0.09] | −1.12 [−1.92, −0.44] |

The donor reward gate averaged 1.5143, compared with −0.0039 for sham. Further learning increased the transferred gate to mean terminal values of 2.4239 on the changing panel and 3.0280 on the reversed stable panel. The changing interval for further learning included zero. Entering the lifetime with the learned gate already in use accounted for most of the measured changing-context advantage over learning from zero. This result concerns one transferred weight on an authored evidence unit in the same archived genomes.

## Verification

The protocol was committed at `a9ec3bd` before execution. All 2,048 archived donors matched and all 14,336 target lifetimes completed. Four-worker and serial outputs matched byte-for-byte. The independent audit checked exact source and target gate bits, protected motor prefixes, weight updates, work, and potential rewards. All 222 archived input digests stayed the same. Both the prior readout trajectories and their report also reproduced exactly. Release and ASan/UBSan suites passed five tests each.

The run charged 393,216 donor replay choices and 2,752,512 new target choices. The local `runs/e03-gate-transfer-001/` directory contains the tapes and receipts. The cells SHA-256 is `658eb352b3956319d51a4a096c2c419caa3dcbf456dc5bdac9ae514c0204a2fa`. The generated report SHA-256 is `8fc1bbed145af311372251012e2e86cde4597fe6b5d9426676a22c07d701a62e`.

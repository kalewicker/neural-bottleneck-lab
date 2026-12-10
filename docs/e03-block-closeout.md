# E03 block-start plasticity closeout

After a context switch, restoring inherited weights and clearing eligibility improved optimal choices by **10.40 percentage points** under reward feedback. The descriptive 95% interval was **[8.03, 12.45]** points, with gains in all eight ancestors. After the reset, reward feedback beat sham by **2.12 points** and frozen weights by **1.55 points** on the same donor states. [Registered protocol](e03-block-protocol.md)

## Matched block-start effects

The primary effects pool the two winner origins and two donor rules within each ancestor. The changing-panel endpoint is optimal-arm choice fraction. The stable-panel endpoint is expected reward.

| Panel and context | Contrast | Mean in percentage points | 95% interval |
|---|---|---:|---:|
| Changing, switch | Retained reward minus reset reward | −10.40 | [−12.45, −8.03] |
| Changing, switch | Reward minus sham, retained | +4.16 | [+2.40, +6.06] |
| Changing, switch | Reward minus sham, reset | +2.12 | [+0.77, +4.06] |
| Changing, switch | Carry and feedback interaction | +2.03 | [+1.06, +3.04] |
| Changing, switch | Reward minus frozen, reset | +1.55 | [+0.37, +3.08] |
| Changing, repeat | Retained reward minus reset reward | −1.22 | [−2.86, +0.09] |
| Stable, repeat | Retained reward minus reset reward | +2.68 | [+1.56, +4.02] |

The reward carry effect was **−7.46 points** in the first six choices after a switch and **−9.61 points** in the last six. In fixed contexts, retaining the same plastic state raised expected reward by 2.68 points. The reset intervention restores weights and eligibility together and preserves the donor's recurrent activations and prior observation.

## Reconciling the lifetime gap

A descriptive decomposition pools all blocks from the recorded probes. Let `B(d,f)` denote the score for donor history `d` and current-block feedback `f`, with `R` for reward and `S` for sham. The diagonal gap `B(R,R) − B(S,S)` equals the sum of the history contrast `[B(R,R) − B(S,R) + B(R,S) − B(S,S)] / 2` and the current-feedback contrast `[B(R,R) − B(R,S) + B(S,R) − B(S,S)] / 2`. The retained diagonal reproduces the earlier crossover effect. [Saved-winner crossover](e03-cross-closeout.md)

| Panel | Initial plastic state | Diagonal gap | Earlier donor history | Current-block feedback |
|---|---|---:|---:|---:|
| Changing | Retained | −4.74 | −7.86 | +3.13 |
| Changing | Reset | +1.93 | −0.17 | +2.10 |
| Stable | Retained | +11.18 | +9.91 | +1.27 |
| Stable | Reset | +2.55 | +0.80 | +1.76 |

Values are percentage points. In the changing panel, the retained-history interval was **[−9.80, −5.53]** and the reset-history interval was **[−0.42, +0.12]**. Removing plastic carry at the block boundary nearly eliminated the negative history contrast. These estimates condition on the original donor histories and use single-block interventions.

## Execution and verification

All **64 archived donor trajectories** matched and all **196,608 block assessments** completed. The four-worker output matched serial replay byte-for-byte. The independent audit reconstructed the context schedule, matched the donor counts, checked the work ledger, and verified 159 input file digests. Release and ASan/UBSan suites passed.

The diagnostic used source revision `2511a14eba286262bbc00c8c2cca9655547954c7`. The workspace stores the cells, paired report, descriptive decomposition and verification receipts under `runs/e03-blocks-001/`.

| Artifact | SHA-256 |
|---|---|
| Registered protocol | `865833a524a52e8951ed874ff96555d9baff9f42426f31ddc37b211a150dfd41` |
| Diagnostic executable | `9c421d25de470015278e8f62ae70690e4166007be31f7473c290ef15744a8a4c` |
| Cell CSV | `392f0467e59f39f02c42d3a9a15767c38d7043f530148e3601160760dcedebf8` |
| Paired report | `d4c289b590b732fcdf1755a0bcbbdb211e761bdbd79f48572ffb724db84f6da0` |

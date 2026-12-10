# E03 saved-winner crossover closeout

The assessment rule was the larger estimated contributor to the reward arm's changing-context shortfall against the sham. The original gap was **−7.40 percentage points**. The matched assessment-rule component was **−4.74 points**, and the selected-genome component was **−2.67 points**. The rule component was negative in every ancestor. [Registered crossover protocol](e03-cross-protocol.md)

## Changing contexts

The intervals are descriptive paired bootstrap intervals across the eight ancestors. The two components sum to the original gap before rounding.

| Reward minus sham | Mean effect in percentage points | 95% interval |
|---|---:|---:|
| Original gap | −7.40 | [−12.14, −3.46] |
| Selected genome | −2.67 | [−6.91, +0.98] |
| Assessment rule | −4.74 | [−6.15, −3.31] |
| Interaction | +8.74 | [+5.73, +11.88] |

The assessment rule mattered more on sham-trained winners. Switching from sham to reward modulation reduced optimal choices by **9.11 points** on that background and **0.37 points** on reward-trained winners. This accounts for the positive interaction.

| Winner origin | Frozen assessment | Reward assessment | Sham assessment |
|---|---:|---:|---:|
| Reward | 73.52% | 71.66% | 72.03% |
| Sham | 83.13% | 69.95% | 79.06% |

## Fixed contexts

The assessment-rule effect reversed sign on the fixed-context panel. Each comparison holds the individual winners fixed and averages over the two indicated origins. Changing-context effects measure optimal choices. Fixed-context effects measure expected reward.

| Reward rule minus reference rule | Changing effect in points | Fixed effect in points |
|---|---:|---:|
| Sham on reward and sham winners | −4.74 [−6.15, −3.31] | +11.18 [+8.87, +13.97] |
| Frozen on reward and static winners | −9.61 [−12.15, −7.18] | +6.84 [+5.89, +7.76] |

Enabling reward updates on the reward-trained winners raised fixed-context expected reward from **63.32% to 75.53%**. The corresponding ancestral elites averaged **80.00%** on that panel. The deployment-time benefit in the fixed context coexists with the fixed-context loss relative to ancestry. These comparisons condition on the saved winners and reuse the E03 development panels. [Scored pilot closeout](e03-pilot-closeout.md)

## Execution and verification

All **256 assessments** completed, including all **88 archive controls**. The run charged 3,145,728 environment choices, 125,829,120 synapse operations, 94,371,840 plastic updates, and 1,572,864 sign draws. The independent analysis checked every cell, its archive match where applicable, and its work counts. The serial replay matched the four-worker output byte-for-byte. All 153 source archive files retained their original digests. Release and ASan/UBSan suites passed.

The crossover used source revision `d88fb63f6398051751cf330dfe6284322a24f875` with the registered E03 archive as input. The workspace stores the cell CSV, analysis, registration receipt and validation receipts under `runs/e03-cross-001/`.

| Artifact | SHA-256 |
|---|---|
| Crossover protocol | `a3b6a18885b73712fa654ce4c0055cd7d38d4359c986c5cc8b76a21bbd2cdbeb` |
| Diagnostic executable | `410d2eabb1d19882d4c063042458d383a9ca33d9cf47c0ab28e38ce07efe68ae` |
| Cell CSV | `746162d258623a9233c6fc404b16a950421374d0144eb32f1c9c8304e80664ee` |
| Analysis report | `8138bb792b98df5b478a3de2b52821b8033cbe574e743ecbcca9bfa09275fbab` |

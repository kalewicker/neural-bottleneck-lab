# E03 transferred gate routing protocol

The transferred reward-trained weight improved changing lifetime accuracy by 4.79 percentage points over the zero gate, while early switch accuracy dropped from 49.77% to 29.37%. Test whether temporarily omitting this one connection when new feedback disagrees with stored evidence improves early recovery and preserves the full-lifetime gain. [Learned gate transfer closeout](e03-gate-transfer-closeout.md)

## Donors and targets

Reuse the 16 archived winners from the eight ancestors 54001–54008, one each from the reward-modulated and sham selection branches. Pin the scored manifest SHA-256 `75c783b267f7dabd6b24efb3005f2dce29f07542621e63968e616fa4bb9c0feb` and the evidence readout cells SHA-256 `025e66ad2185256c3efd7987b3575bd6454c55a3a0b059230a8098e72bf272b4`. Require the prior gate transfer's verified receipt and matching cells and report digests `658eb352b3956319d51a4a096c2c419caa3dcbf456dc5bdac9ae514c0204a2fa` and `8fc1bbed145af311372251012e2e86cde4597fe6b5d9426676a22c07d701a62e`, respectively.

For each winner and lifetime, replay the reward-trained readout on the archived stable panel 22529. Require exact agreement with the archived donor row. Copy only the terminal binary32 output gate into the matching target. Start targets at the usual fresh lifetime state. The same donor supplies both target panels.

Use 64 lifetimes per winner per condition on each of two unused panel keys. Each has eight blocks of 24 choices. Key 24576 draws the better arm independently in every block. Key 24577 keeps the better arm opposite the donor's for the entire lifetime. Conditions share potential rewards by panel, ancestor, lifetime, choice and arm. Each policy receives feedback for its own realized choice.

| Condition | Target policy |
|---|---|
| `zero_frozen` | Added evidence unit with a frozen zero gate |
| `always` | Frozen donor gate contributes at every step |
| `conflict` | Frozen donor gate is omitted if the latest observed feedback vote and the stored evidence have opposite signs |
| `yoked` | Frozen donor gate follows a circularly shifted copy of the matched conflict mask |
| `oracle` | Frozen donor gate is omitted for choices 1–6 of every block whose better arm changed |
| `continuous` | Original 40-edge parent continues reward-modulated learning |

Let `e[t]` be the evidence activation used by the gate at decision `t`. The ordinary feedback channels give the latest vote `v[t−1]`. Left reward or right failure gives +1, left failure or right reward gives −1, and the initial observation gives 0. The conflict policy omits the edge precisely when `e[t] * v[t−1] < 0`. Its stored evidence follows the ordinary binary32 recurrence `e[t+1] = f32(0.9f * e[t] + 0.1f * v[t−1])` with a double-precision sum. The vote already present at decision `t` reaches the motor through this gate one decision later. The evidence unit and inherited recurrence continue updating while the connection is muted. All edited targets keep every weight frozen.

The conflict policy uses the normal observation and activation. The yoke uses the completed conflict tape from the same winner, panel and lifetime. It fixes index 0 and rotates indices 1–191 right by a uniform offset in 1–190. The offset uses the existing rejection-sampled SplitMix stream seeded with the ancestor, panel and lifetime and domain constant `0x8f37a420d1cb695e`. This preserves the mute count and circular spacing while shifting timing. The oracle uses the hidden mapping and can mute on the first choice of a new block. Its scope is the specified six-choice intervention.

## Analysis and stopping rule

The primary contrast is conflict minus always-on in optimal-choice fraction over the first six choices at actual switches. Count every such window and exclude repeats of the previous mapping. The changing full-lifetime endpoint is optimal-choice fraction. The reversed stable endpoint is expected reward, `0.2 + 0.6 * optimal-choice fraction`. Pool both origins and all eligible observations within each ancestor, then weight ancestors equally. Report descriptive 95% percentile intervals using 10,000 paired ancestor resamples from seed `0x4530332d50414952`. Report absolute performance for all six policies and the paired contrasts in the auditor. For each scheduled mask, also report total changing mutes, early switch windows with a mute, and stable mutes per thousand choices.

The conflict policy must pass all five checks to advance to replication.

1. Its first-six gain over always-on is at least five percentage points.
2. The interval for that gain has a positive lower bound.
3. Its first-six gain over the matched yoke has a positive lower bound.
4. Its changing full-lifetime gain over the zero frozen gate is at least five points.
5. Its reversed stable expected reward is within three points below always-on.

Run the fixed matrix once and record every outcome. Use a single serial replay for verification. Preserve the run and its receipt if an execution or audit fails.

## Work and verification

| Quantity | Donor replay | Targets | Total |
|---|---:|---:|---:|
| Lifetimes | 1,024 | 12,288 | 13,312 |
| Choices | 196,608 | 2,359,296 | 2,555,904 |
| Synapse operations before omission | 9,043,968 | 106,168,320 | 115,212,288 |
| Neuron operations | 2,162,688 | 25,559,040 | 27,721,728 |
| Plastic updates | 196,608 | 15,728,640 | 15,925,248 |
| Sign draws | 196,608 | 393,216 | 589,824 |
| Conflict checks | 0 | 393,216 | 393,216 |
| Yoke schedule draws | 0 | 2,048 | 2,048 |

Each mute omits one synapse operation. Charge donor replays and new targets separately. Pin input archives, protocol, audit code and worker binary before execution. Verify unchanged inputs and byte-identical four-worker and serial cells. Independently reconstruct potential rewards, donor gate bits, target initialization, gate updates, masks, switch windows and logical work. Require matching first two motor fingerprints across edited targets and matching feedback through the choice preceding each first mute. Scheduled targets with an empty mask must reproduce the always-on trajectory exactly.

```sh
mkdir runs/e03-gate-routing-001
build/release/nbl e03-gate-routing --run runs/e03-pilot-001 --readout-cells runs/e03-evidence-readout-001/cells.csv --workers 4 > runs/e03-gate-routing-001/cells.csv
build/release/nbl e03-gate-routing --run runs/e03-pilot-001 --readout-cells runs/e03-evidence-readout-001/cells.csv --workers 1 > runs/e03-gate-routing-001/serial.csv
cmp runs/e03-gate-routing-001/cells.csv runs/e03-gate-routing-001/serial.csv
python3 -B scripts/analyze-e03-gate-routing.py runs/e03-pilot-001/registration/manifest.toml runs/e03-evidence-readout-001/cells.csv runs/e03-gate-routing-001/cells.csv > runs/e03-gate-routing-001/report.md
```

# E03 recurrence attenuation protocol

Moving existing resets to the true switch time recovered 3.26 points of changing-context accuracy. Removing unmatched resets restored 2.13 points of stable expected reward. This assay tests a controller that discounts recurrent state on weak evidence and waits for a confirmed reversal before resetting plastic state. [Reset timing closeout](e03-reset-timing-closeout.md)

## Fixed policies and controls

Use the 16 archived winners from ancestors 54001 through 54008. Pin the scored manifest SHA-256 `75c783b267f7dabd6b24efb3005f2dce29f07542621e63968e616fa4bb9c0feb` and the crossover cells SHA-256 `746162d258623a9233c6fc404b16a950421374d0144eb32f1c9c8304e80664ee`. Require all 32 archived continuous-reward controls to match before starting the new matrix.

Use public panel keys 22528 for changing and 22529 for stable contexts. Each winner receives 64 lifetimes of eight 24-choice blocks per panel. Changing mappings are independent draws by block. The stable arm is left for even ancestor seeds and right for odd seeds. Policies share potential rewards by lifetime, step and arm. Each policy receives the reward for the arm it actually chooses.

| CSV condition | Policy |
|---|---|
| `continuous` | Reward-modulated learning throughout |
| `confirmed_joint` | Joint reset on a confirmed reversal |
| `early_joint` | Joint reset on the first return to neutral evidence |
| `soft_confirmed` | Attenuation with confirmed joint resets, the candidate |
| `soft_early` | Attenuation with early joint resets |
| `yoked` | Joint resets and attenuation on the candidate's rotated schedule |
| `oracle` | Joint reset immediately before the first choice of every actual switch |
| `frozen` | Inherited weights with ordinary recurrence and observations |

All four observable arms use the same evidence accumulator. A rewarded left action or unrewarded right action adds one. The other outcomes subtract one. Evidence saturates at ±3. Reaching either threshold first establishes the accepted arm. A confirmed reversal occurs when evidence reaches the opposite threshold. The early trigger fires on the first return to zero after reaching either threshold and rearms at the next threshold.

Before each choice after the initial lock, the attenuation rule multiplies the current computed-unit activations by the absolute evidence divided by three. A single opposing vote from saturation therefore reduces the gain to two thirds on the next choice. Continued uncertainty can reduce it to one third or zero. The gain returns to one at either threshold. The original action and reward observation remains available. The ordinary neural and eligibility updates use the scaled state. The controller's evidence and plastic weights persist through attenuation, and future neural activations build from the resulting state.

A joint reset restores inherited weights, clears eligibility, restores the baseline, and zeroes the activations. When a reset applies, skip scaling for that decision. The first decision and all decisions before the initial lock have unit gain. The detector receives the chosen arm and actual reward after the decision and its learning update. It receives no block clock or hidden mapping. The oracle uses the mapping to schedule its interventions.

The yoked condition rotates the candidate's joint resets and per-choice gains together across positions 1 through 191. It preserves the count and cyclic spacing of resets and the distribution and ordering of gains, up to the rotation. Use the same nonzero, independently keyed offset rule as the prior protocols. Only the two attenuation policies and the yoked control emit a gain tape. It records the numerator of the gain, from 0 through 3. A 3 marks a choice with no scaling operation, including joint-reset choices. [Rotation rule](e03-reset-protocol.md)

## Workload and endpoints

| Quantity | Registered workload |
|---|---:|
| Archive controls | 32 |
| Fresh lifetimes | 16,384 |
| Environment choices including controls | 3,538,944 |
| Synapse operations | 141,557,760 |
| Neuron operations | 35,389,440 |
| Plastic updates | 125,829,120 |
| Sign draws | 3,145,728 |
| Detector observations | 1,572,864 |
| Yoked schedule draws | 2,048 |
| Joint resets | At most 324,608 |
| Plastic edge restores and trace clears | At most 12,984,320 |
| Activation zero writes at joint resets | At most 4,869,120 |
| Additional attenuation multiplications and writes, each | At most 11,735,040 |

Every observable schedule and the yoke has at most 31 joint resets per lifetime. The oracle has up to seven in changing lifetimes and none in stable lifetimes. Scaling charges one multiplication and one write per computed unit per scaled choice. The workload limit allows up to 191 scaled choices in each of the three attenuation conditions.

Pool both winners within each ancestor and weight ancestors equally. The changing endpoint is full-lifetime optimal-choice fraction. The stable endpoint is expected reward, which is 0.2 plus 0.6 times optimal-choice fraction. Report descriptive 95% intervals from 10,000 paired whole-ancestor resamples from seed `0x4530332d50414952`.

The fixed candidate must meet all five criteria to qualify for a separate replication.

1. The changing interval for candidate minus the confirmed joint control has a positive lower bound.
2. The changing interval for candidate minus the yoked control has a positive lower bound.
3. The changing candidate gains at least five percentage points over continuous learning.
4. The changing candidate gains at least five percentage points over frozen weights.
5. The stable candidate loses at most three points of expected reward against continuous learning.

Report the attenuation effect under each reset rule and their interaction. Also compare the candidate with the previous early joint policy. Report first and last six switched choices, switch coverage by resets and by either response in the first six, and the rate of stable resets and attenuation. The secondary policies and oracle provide diagnostics for this registered candidate.

## Verification

Require byte-identical serial replay. The independent audit reconstructs the potential rewards, observed trigger histories, gain tapes, rotations, work, and prefixes before interventions apply. Check the input digests before and after the run. Preserve incomplete or failed evidence with its receipt.

```sh
mkdir runs/e03-attenuation-001
build/release/nbl e03-attenuation --run runs/e03-pilot-001 --cross-cells runs/e03-cross-001/cells.csv --workers 4 > runs/e03-attenuation-001/cells.csv
build/release/nbl e03-attenuation --run runs/e03-pilot-001 --cross-cells runs/e03-cross-001/cells.csv --workers 1 > runs/e03-attenuation-001/serial.csv
cmp runs/e03-attenuation-001/cells.csv runs/e03-attenuation-001/serial.csv
python3 -B scripts/analyze-e03-resets.py --attenuation runs/e03-pilot-001/registration/manifest.toml runs/e03-cross-001/cells.csv runs/e03-attenuation-001/cells.csv > runs/e03-attenuation-001/report.md
```

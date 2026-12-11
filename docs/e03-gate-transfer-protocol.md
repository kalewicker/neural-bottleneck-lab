# E03 learned gate transfer protocol

The reward-trained readout gained 2.63 points over sham from a zero start. The same feature at a fixed positive gain improved full-lifetime accuracy by 5.72 points over the frozen parent. This assay tests whether a gate acquired in one lifetime is useful in a fresh lifetime, and whether continuing to update it helps. [Local evidence readout closeout](e03-evidence-readout-closeout.md)

## Donors and recipients

Use the same 16 archived winners from ancestors 54001 through 54008. Pin the scored manifest SHA-256 `75c783b267f7dabd6b24efb3005f2dce29f07542621e63968e616fa4bb9c0feb` and the evidence readout cells SHA-256 `025e66ad2185256c3efd7987b3575bd6454c55a3a0b059230a8098e72bf272b4`.

For each winner and numeric lifetime, replay the reward and sham conditions of the archived stable readout panel 22529. Require each donor's choices, reward tape, motor fingerprints, work, and gate trajectory to match its archived record exactly. Each donor starts the added gate at zero and has the same 192-choice adaptation budget. Match each to the target with the same winner and numeric lifetime. Each donor supplies one binary32 scalar, the terminal weight of the added output edge. The original weights, evidence unit, and motor topology are the same as the source edit. Target activations, eligibility traces, observation and reward baseline start from their ordinary lifetime initial values.

Evaluate 64 target lifetimes per winner on new public panels 23552 and 23553. Each lifetime has eight blocks of 24 choices. The changing panel draws its mappings independently by block. The stable target always uses the opposite better arm from the donor. Both directions are balanced across ancestors. Target evidence starts at zero, and the better arm stays hidden. Every condition receives only the ordinary observations and feedback. Paired target conditions share potential rewards for each choice and arm, and each gets the reward for the arm it actually chose.

| CSV condition | Starting gate and target update |
|---|---|
| `zero_frozen` | Zero gate, frozen throughout |
| `zero_learning` | Zero gate, actual reward updates the gate |
| `reward_frozen` | Reward-trained donor gate, frozen throughout. This is the registered candidate. |
| `reward_learning` | Reward-trained donor gate, actual reward continues updating the gate |
| `sham_frozen` | Sham-trained donor gate, frozen throughout |
| `fixed` | Authored +2 gate, frozen throughout |
| `continuous` | Original parent with the prior continuous reward learning rule |

All edited variants freeze the inherited synapses. The two target learners use the readout assay's signed reward rule. The continuous reference uses the earlier 40-edge inherited network and its reward-modulated eligibility rule. Record donor rows once per winner and lifetime, including the reward and sham controls. Both recipient panels reuse the same matching donor bits.

## Work and readouts

| Quantity | Donor replays | Target lifetimes | Total |
|---|---:|---:|---:|
| Lifetimes | 2,048 | 14,336 | 16,384 |
| Choices | 393,216 | 2,752,512 | 3,145,728 |
| Synapse operations | 18,087,936 | 124,256,256 | 142,344,192 |
| Neuron operations | 4,325,376 | 29,884,416 | 34,209,792 |
| Plastic updates | 393,216 | 16,515,072 | 16,908,288 |
| Sign draws | 393,216 | 1,179,648 | 1,572,864 |

The source adaptation is the already recorded readout workload. This assay charges its exact native replays as donor verification and charges all new target choices separately. Candidate gains pertain to a fixed learned scalar transferred between related bandit contexts on the same saved genome.

The primary contrast is frozen reward transfer minus frozen sham transfer in changing full-lifetime optimal choices. Also compare with the zero-gate frozen baseline, learning from zero, the +2 fixed gain, and continuous reward learning. Compare further learning from the reward donor against freezing it and against learning from zero. Include the first six choices after real switches and initial and terminal gates. The stable endpoint is expected reward, equal to 0.2 plus 0.6 times optimal-choice fraction. Pool both origins within each ancestor and weight the eight ancestors equally. Use the same 10,000 paired ancestor resamples from seed `0x4530332d50414952` for descriptive 95% intervals.

The frozen reward transfer must meet all four criteria to qualify for separate replication.

1. Changing gain over frozen sham transfer is at least five percentage points.
2. The changing interval for that difference has a positive lower bound.
3. Changing gain over zero frozen is at least five points.
4. Reversed stable expected reward is within three points below continuous learning.

## Verification

Require every donor trajectory to match its archived row before publishing any target rows. All edited target conditions must match the first two motor decisions. The zero-start and reward-transfer pairs must also match their first three decisions before an updated gate could influence an action. The audit reconstructs rewards, sign streams, terminal donor bits, exact target initialization, binary32 gate updates, and the logical work. Require byte-identical serial replay and unchanged input digests. Preserve an incomplete or failed run with its receipt.

```sh
mkdir runs/e03-gate-transfer-001
build/release/nbl e03-gate-transfer --run runs/e03-pilot-001 --readout-cells runs/e03-evidence-readout-001/cells.csv --workers 4 > runs/e03-gate-transfer-001/cells.csv
build/release/nbl e03-gate-transfer --run runs/e03-pilot-001 --readout-cells runs/e03-evidence-readout-001/cells.csv --workers 1 > runs/e03-gate-transfer-001/serial.csv
cmp runs/e03-gate-transfer-001/cells.csv runs/e03-gate-transfer-001/serial.csv
python3 -B scripts/analyze-e03-gate-transfer.py runs/e03-pilot-001/registration/manifest.toml runs/e03-evidence-readout-001/cells.csv runs/e03-gate-transfer-001/cells.csv > runs/e03-gate-transfer-001/report.md
```

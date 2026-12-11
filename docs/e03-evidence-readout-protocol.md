# E03 local evidence readout protocol

The clock-free observer used action and reward history to reach 90.30% optimal choices. Its readout also gained 9.96 points on the early-joint neural controller's actual histories. This assay tests whether an added connection can learn to use an authored recurrent evidence feature while preserving the archived parent at insertion. [Observable evidence benchmark](e03-observers-closeout.md)

## Edit and local learning

Copy each archived genome with its inherited units, weights, and motor indices. Freeze the inherited synapses. Add one linear unit with zero bias and unit leak. It receives the four previous-action and reward channels with weights −0.1, +0.1, +0.1, and −0.1 in channel order, plus a 0.9 self-connection. The new unit therefore implements a leaky vote for the better arm. A vote for left comes from a rewarded left choice or a missed right choice.

Add one connection from the unit to the original left motor. The connection starts at zero for the frozen, reward, and sham conditions. When learning is enabled, only this connection is plastic. Use the N03 fixture's local rule with learning rate 0.05, the presynaptic activation as eligibility, no trace or weight decay, and signed-choice reward modulation. The reward baseline is fixed at 0.5. A local update multiplies the evidence used by the motor by the current signed vote and `0.05 × tanh(0.5)`. Clamp the resulting weight to [−4, 4] as in the core runtime. The evidence encoder and signed credit rule are authored. The gate weight is learned within each lifetime. [N03 identity-edit fixture](../src/n03.cpp)

Synchronous updates impose a one-tick connection delay. At decision `t`, the motor uses the previous activation of the added unit. The new activation incorporates feedback from choice `t−1`. Feedback from the current choice updates the gate using the evidence that was available to that choice. Both learned variants can affect the fourth decision at the earliest. The fixed-gain variant can first affect the third. The policies receive normal observations and no hidden mapping, switch signal, or block clock.

| CSV condition | Added connection |
|---|---|
| `frozen` | Zero throughout, exact preservation control |
| `reward` | Starts at zero and updates from signed actual reward |
| `sham` | Starts at zero and applies the same rule with the learning modulator's sign randomized |
| `fixed` | Inherited gain of +2 throughout, capacity reference at a declared fixed strength |

The reward and sham conditions draw the same fair independent sign bits at every choice from the established E03 sign stream. Only sham uses the bits to invert the plastic update. The environment, score, and evidence unit always use each condition's actual actions and rewards. Reset activations, traces, and the gate to their respective initial states at the start of each lifetime.

## Fixed cohort and work

Use both reward-trained and sham-trained winners from ancestors 54001 through 54008. Pin the scored manifest SHA-256 `75c783b267f7dabd6b24efb3005f2dce29f07542621e63968e616fa4bb9c0feb`, the attenuation cells SHA-256 `3adf914642e939ad369e40bd0b06330527e9081b11344a7fc89775b04a132190`, and the observer cells SHA-256 `e87e0e9e32247dc3ef9f778a58cbdb849fad31e6422d2c9dc1ec29c0686a8c5e`. Reuse the 64 eight-block lifetimes for each winner and panel from the attenuation run, with 24 choices per block and keys 22528 and 22529. Preserve paired potential rewards by seed, panel, lifetime, choice and arm.

Each new network has 11 computed units and 46 edges. Require every frozen edit's optimal-choice count, rewards, motor trajectory fingerprint, and full action/reward tape to match its archived frozen parent. Check exact two-choice motor and action prefixes across all conditions and three-choice prefixes for the zero-initialized conditions. Report the previously saved early-joint and continuous neural policies and the clock-free benchmark on the same panels.

| Quantity | Fixed count |
|---|---:|
| Edited lifetimes | 8,192 |
| Frozen parent controls included | 2,048 |
| Environment choices | 1,572,864 |
| Synapse operations | 72,351,744 |
| Neuron operations | 17,301,504 |
| Local gate updates | 786,432 |
| Sign draws | 786,432 |

## Endpoints and development screen

The primary contrast is the reward-trained gate minus the sham gate on full-lifetime changing optimal choices. Report the gain over the frozen edit, the effect of the fixed gate, the comparison of reward versus fixed, and the remaining gaps to early-joint reset and the clock-free observer. Report first-six switch performance and the distribution of terminal gate weights. Pool both winner origins within each ancestor, and weight the eight ancestors equally. Stable expected reward equals 0.2 plus 0.6 times optimal-choice fraction. Use 10,000 paired whole-ancestor bootstrap resamples with seed `0x4530332d50414952` for descriptive 95% intervals.

Require all four criteria for this authored edit to qualify for a separate replication.

1. Changing performance gains at least five points over sham.
2. The changing reward-minus-sham 95% interval has a positive lower bound.
3. Changing performance gains at least five points over the frozen edit.
4. Stable performance loses at most three points of expected reward against continuous reward learning.

## Verification

Require exact serial replay and unchanged source digests. The independent audit reconstructs the reward streams and choice tallies. From the actual feedback tape it reconstructs the evidence activation, matched sign draws, and binary32 gate state after every decision, and checks the recorded gate trajectory fingerprint. Verify frozen parent identity and matching prefixes before publishing the readouts. Preserve incomplete or failed evidence with its receipt.

```sh
mkdir runs/e03-evidence-readout-001
build/release/nbl e03-evidence-readout --run runs/e03-pilot-001 --attenuation-cells runs/e03-attenuation-001/cells.csv --workers 4 > runs/e03-evidence-readout-001/cells.csv
build/release/nbl e03-evidence-readout --run runs/e03-pilot-001 --attenuation-cells runs/e03-attenuation-001/cells.csv --workers 1 > runs/e03-evidence-readout-001/serial.csv
cmp runs/e03-evidence-readout-001/cells.csv runs/e03-evidence-readout-001/serial.csv
python3 -B scripts/analyze-e03-evidence-readout.py runs/e03-pilot-001/registration/manifest.toml runs/e03-attenuation-001/cells.csv runs/e03-observers-001/cells.csv runs/e03-evidence-readout-001/cells.csv > runs/e03-evidence-readout-001/report.md
```

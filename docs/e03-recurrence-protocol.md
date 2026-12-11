# E03 whole-lifetime recurrence reset protocol

Clearing recurrence after an immediate plastic reset helped the first six choices in switched blocks and hurt when the context repeated. This experiment tests whether a reset triggered by action and reward evidence can recover that benefit over full lifetimes. [Switch-state closeout](e03-switch-state-closeout.md)

## Fixed workload

Use the 16 reward-trained and sham-trained winners from E03 ancestors 54001 through 54008. Pin the scored manifest SHA-256 `75c783b267f7dabd6b24efb3005f2dce29f07542621e63968e616fa4bb9c0feb` and the crossover CSV SHA-256 `746162d258623a9233c6fc404b16a950421374d0144eb32f1c9c8304e80664ee`. Require all 32 archived continuous-reward controls to match before assessing the new policies.

Use fresh public panel keys 21504 for changing contexts and 21505 for fixed contexts. Evaluate 64 lifetimes of eight 24-choice blocks per winner and panel. Changing mappings are independent draws per block. The fixed better arm is left for even seeds and right for odd seeds. The outcomes for each arm are shared across policies at each step, and every policy receives the reward for its own action.

| CSV condition | Policy |
|---|---|
| `continuous` | Continuous reward-modulated updates |
| `observable` | Previous detector, with plastic resets on confirmed reversals |
| `early_plastic` | Reset plastic state on the first return to neutral evidence |
| `early_recurrence` | Same observable trigger, with both plastic state and recurrent activations cleared |
| `yoked` | Same joint reset as the candidate, applied on its rotated schedule |
| `oracle` | Same joint reset immediately before the first choice after an actual switch |
| `frozen` | Use inherited weights throughout, with recurrent activations and ordinary observations |

A plastic reset restores the inherited weights, clears eligibility, and resets the baseline to 0.5. A joint reset also sets the activation array to zero with the existing activation setter. The next action receives the ordinary observation of the previous action and reward. The controller keeps its detector state and receives no block clock or hidden mapping. The oracle uses the hidden mapping to schedule its interventions.

The evidence accumulator starts at zero and saturates at ±3. A rewarded left action or unrewarded right action adds one. The other outcomes subtract one. A hit at either threshold arms the early trigger. The first subsequent hit at zero schedules a reset and disarms the trigger until either threshold is reached again. An excursion that ends at the same threshold can therefore produce an early reset without a confirmed reversal. Both trigger rules act before the next choice, after updating on the triggering reward. An observation on the final choice can schedule no applied reset.

The two early policies act on their own histories and share their initial trigger time. The yoked policy follows the combined policy's realized reset times rotated by a uniform nonzero offset across the 191 eligible positions. It preserves each lifetime's reset count and cyclic spacing. The offset uses the same independently keyed stream as the earlier reset diagnosis, with the new panel keys. [Rotation rule](e03-reset-protocol.md)

| Quantity | Registered workload |
|---|---:|
| Archive controls | 32 |
| Fresh lifetimes | 14,336 |
| Environment choices, including archive controls | 3,145,728 |
| Synapse operations | 125,829,120 |
| Neuron operations | 31,457,280 |
| Plastic updates | 110,100,480 |
| Sign draws | 2,752,512 |
| Detector observations | 1,179,648 |
| Yoked schedule draws | 2,048 |
| Plastic resets | At most 261,120 |
| Edge restorations and trace clears | At most 10,444,800 |
| Activation zero writes | At most 2,012,160 |

Count at most 31 observable resets per lifetime under either trigger. After the first early trigger the next requires at least three observations to reach a threshold and three more to return to zero. The yoked policy applies the same number of resets as its source. A changing oracle lifetime has up to seven joint resets. A stable oracle lifetime has zero. Count all 15 activation array slots written per joint reset, including the five input slots that the next observation overwrites.

## Endpoints and development screen

The candidate is the early joint reset. Its primary comparison is with the early plastic-only policy on the changing panel. This measures the total effect of adding recurrence clearing to the same trigger rule. The rotated joint resets separately test the contribution of timing with the same realized reset count.

Pool the two origins within each ancestor and weight the eight ancestors equally. Use full-lifetime optimal-choice fraction for changing contexts and expected reward equal to 0.2 plus 0.6 times the optimal-choice fraction for stable contexts. Report descriptive 95% intervals from 10,000 paired whole-ancestor bootstrap resamples, with seed `0x4530332d50414952`.

Require all five criteria to advance this fixed policy to a separate replication.

1. The changing candidate-minus-early-plastic 95% interval has a positive lower bound.
2. The changing candidate-minus-yoked interval has a positive lower bound.
3. The candidate gains at least five percentage points over continuous learning on the changing panel.
4. The candidate gains at least five percentage points over frozen weights on the changing panel.
5. The candidate's stable expected reward remains within three percentage points below continuous learning.

Also report each early policy against the confirmed plastic detector, the yoked effect against continuous learning, and the oracle against continuous and frozen. Report the first and last six choices of switched blocks, switches with resets before any of the first six or first twelve choices, the count of resets within those first twelve choices, and resets per 1,000 stable choices. These are development comparisons of authored policies on fixed saved winners.

## Reproduction

Run once, preserve the action and reward tapes, and require an exact serial replay and independent audit. Check source digests before and after. Preserve a failed or incomplete registration and its diagnostics.

```sh
mkdir runs/e03-recurrence-001
build/release/nbl e03-recurrence --run runs/e03-pilot-001 --cross-cells runs/e03-cross-001/cells.csv --workers 4 > runs/e03-recurrence-001/cells.csv
build/release/nbl e03-recurrence --run runs/e03-pilot-001 --cross-cells runs/e03-cross-001/cells.csv --workers 1 > runs/e03-recurrence-001/serial.csv
cmp runs/e03-recurrence-001/cells.csv runs/e03-recurrence-001/serial.csv
python3 -B scripts/analyze-e03-resets.py --recurrence runs/e03-pilot-001/registration/manifest.toml runs/e03-cross-001/cells.csv runs/e03-recurrence-001/cells.csv > runs/e03-recurrence-001/report.md
```

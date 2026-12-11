# E03 observable evidence benchmark

The attenuation policy responded in nearly every early switch window and left accuracy in that window close to the confirmed-reset control. This benchmark tests what direct action selection can achieve from the same action and reward observations. [Attenuation closeout](e03-attenuation-closeout.md)

## Evidence policies

For a chosen arm, a reward votes for that arm and a missed reward votes for the opposite arm. A vote identifies the better arm with probability 0.8 under either action. The vote likelihood is therefore independent of which arm the controller chooses, conditional on the hidden mapping. Choosing the arm with higher posterior probability maximizes the immediate expected reward and preserves the information available for subsequent updates under the assumed model.

| Policy | Decision state and prediction |
|---|---|
| Clipped count | Add one for a left vote and subtract one for a right vote. Clip the sum to ±3 and choose its favored arm. |
| Stationary | Maintain exact posterior odds assuming one fixed mapping for the lifetime. |
| Clock-free Bayesian | Assume a mapping flip probability of 1/48 between decisions. Apply that transition to the posterior for the next choice. |
| Block-clock Bayesian | Assume a fresh fair mapping at every 24-choice boundary. Reset the prior to one half there and use the stationary update within each block. |

All policies start with equal evidence for both arms and choose left on exact ties. If `L` and `R` are the unnormalized belief weights, multiply the voted arm's weight by four after feedback. The clock-free transition then maps the two weights to `(47L + R, L + 47R)`, ignoring a shared factor of 1/48. The hazard is fixed from a one-half flip probability per 24-choice block. The clock-free, clipped-count, and stationary policies use only past actions and rewards. The block-clock policy also counts choices and uses the known block length. Its boundary prior provides no indication of whether the mapping actually changed. Every policy uses the same rule on both panels.

## Fixed workload

Use the saved attenuation panels for ancestors 54001 through 54008. The scored pilot manifest SHA-256 is `75c783b267f7dabd6b24efb3005f2dce29f07542621e63968e616fa4bb9c0feb`. The attenuation cells SHA-256 is `3adf914642e939ad369e40bd0b06330527e9081b11344a7fc89775b04a132190`. The panel keys are 22528 for changing and 22529 for stable. Each seed and panel has 64 lifetimes of eight 24-choice blocks. For each lifetime, regenerate both potential rewards per decision from the same keys as the neural run. Each observer's own chosen action determines which reward enters its history.

The authored policies share the task draws across both winner origins, so evaluate each observer once per ancestor, panel, and lifetime. Compare them with continuous learning, frozen weights, early joint reset, and oracle-reset neural trajectories. Pool the two winner origins for each neural reference within ancestor. Evaluate the clock-free Bayesian action before each decision on both early-joint source tapes. Update that readout with the actual logged action and reward. Its score measures one-choice predictions on those histories. The on-policy observer supplies the full-lifetime comparison under its own actions.

| Quantity | Fixed count |
|---|---:|
| Seed, panel and lifetime combinations | 1,024 |
| Authored policy lifetimes | 4,096 |
| Authored policy choices | 786,432 |
| Archived neural lifetimes examined | 8,192 |
| Archived choices checked | 1,572,864 |
| One-choice predictions scored on early-joint histories | 393,216 |

## Readouts and exact reference

The primary contrast is clock-free Bayesian minus early joint reset on changing full-lifetime optimal choices. Report its contrast with frozen weights, clipped count, and the block-clock policy. Report optimal choices on the first switched choice and the first six switched choices. Measure the advantage of the Bayesian readout over the logged actions on the same early-joint histories, both over the lifetime and over the first six choices after switches. Use expected reward equal to 0.2 plus 0.6 times optimal choices for stable contexts. Compare stable clock-free reward with continuous learning and the stationary policy. Keep the earlier five-point gain over frozen and three-point stable loss allowance as reference values for this authored benchmark.

Weight the eight ancestors equally after pooling each ancestor's lifetimes. Report descriptive 95% intervals from 10,000 paired whole-ancestor resamples with seed `0x4530332d50414952`. Switch-window membership is defined by the evaluator from the realized mapping. The first-choice readout isolates the decision before any reward from the new context.

For a controller that knows the possible block boundaries, the changing model has a uniform prior at each boundary. After `n` observations in a block, the correct-vote count follows a binomial distribution with parameters `n` and 0.8. The exact expected optimal-choice rate is the probability of a correct-vote majority plus one half of the tie probability, averaging the fair prior. Compute the first-six and full-block averages of that rate. The full-block average is the Bayes optimum for the specified changing model with known boundaries and hidden mapping. Its first-six average refers to the block-clock policy under the model. The stationary model uses the same calculation without clearing evidence over 192 choices. These exact expectations average reward draws and mapping directions. The paired results measure the fixed archived sample.

## Verification

The simulator uses integer belief weights. The audit reconstructs the hazard posterior as a normalized rational probability and checks each action before applying its logged feedback. It reconstructs the other action rules and both potential rewards at each choice, verifies all selected rewards and counts, and scores the verified tapes. Require a byte-identical repeat of the benchmark and unchanged input digests. Preserve incomplete or failed outcomes and their receipts.

```sh
mkdir runs/e03-observers-001
python3 -B scripts/run-e03-observers.py runs/e03-pilot-001/registration/manifest.toml > runs/e03-observers-001/cells.csv
python3 -B scripts/run-e03-observers.py runs/e03-pilot-001/registration/manifest.toml > runs/e03-observers-001/replay.csv
cmp runs/e03-observers-001/cells.csv runs/e03-observers-001/replay.csv
python3 -B scripts/analyze-e03-observers.py runs/e03-pilot-001/registration/manifest.toml runs/e03-attenuation-001/cells.csv runs/e03-observers-001/cells.csv > runs/e03-observers-001/report.md
```

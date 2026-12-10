# E03 whole-lifetime reset protocol

Block-start resets improved the archived winners after context switches, while retained plastic state helped in fixed contexts. This assessment tests whether a detector driven by actions and rewards can improve performance when its resets also affect subsequent blocks. [Block-start closeout](e03-block-closeout.md)

## Fixed schedule

Use the reward-trained and sham-trained winners from the eight scored E03 ancestors, seeds 54001 through 54008. The archived manifest SHA-256 is `75c783b267f7dabd6b24efb3005f2dce29f07542621e63968e616fa4bb9c0feb`. The saved crossover CSV SHA-256 is `746162d258623a9233c6fc404b16a950421374d0144eb32f1c9c8304e80664ee`. Reevaluate both winner origins under continuous reward feedback on the old changing and stable panels (keys 19456 and 19457). Require all 32 controls to reproduce the crossover's counts, windows, trajectory fingerprints, sign fingerprints and changed-weight counts before running the new conditions.

Each winner receives 64 lifetimes of eight 24-choice blocks on each of two fresh public panels. Changing contexts use key 20480 and an independent mapping draw per block. Stable contexts use key 20481 and the better arm stays left for even seeds and right for odd seeds. All five conditions share the potential rewards at each lifetime, step and arm. Each policy receives the reward for the arm it actually selects. The trained genomes are fixed throughout.

| Condition | Plasticity policy |
|---|---|
| Continuous | Reward-modulated updates throughout |
| Observable | Same updates with resets triggered by the chosen arm and received reward |
| Yoked | Same updates with a rotated schedule from the paired observable lifetime |
| Oracle | Same updates with resets immediately before the first choice after a true switch |
| Frozen | Inherited weights throughout, with recurrence and reward observations active |

Every plastic reset restores inherited weights, zeroes eligibility, and returns the baseline to 0.5. Recurrent activations, the previous action and reward observation, and the environment persist across the reset.

The observable detector starts with zero evidence and no accepted arm. A rewarded left choice or unrewarded right choice adds one unit of evidence for left. The other two outcomes subtract one unit. Evidence saturates at ±3. The first threshold reached initializes the accepted arm. Reaching the opposite threshold changes the accepted arm and schedules a reset before the next decision, after the triggering decision's feedback update. The detector retains its evidence across resets. It receives only the action and reward, including the final decision, whose trigger has no subsequent decision to reset.

The yoked control rotates observable reset times around the 191 eligible reset positions, preserving their count and cyclic spacing. Reset positions record the number of decisions completed when the reset is applied. The offset is uniform on 1 through 190 and comes from a SplitMix64 stream seeded by folding the panel key and lifetime into `mix(seed XOR 0x8f37a420d1cb695e)`. Folding a coordinate uses `mix(key + coordinate + 0x9e3779b97f4a7c15)` with 64-bit wrapping. The two winner origins share the offset within a case, panel and lifetime. The yoked controller follows that already computed schedule throughout its own lifetime. Only the oracle can trigger a reset using the hidden mapping. Its result measures the effect of immediate switch resets for these genomes.

| Quantity | Registered workload |
|---|---:|
| Archive controls | 32 |
| Fresh lifetimes | 10,240 |
| Environment choices, including archive controls | 2,359,296 |
| Synapse operations | 94,371,840 |
| Neuron operations | 23,592,960 |
| Plastic updates | 78,643,200 |
| Sign draws | 1,966,080 |
| Detector observations | 393,216 |
| Yoked schedule draws | 2,048 |
| Plastic resets | At most 134,144 |
| Edge restorations and trace clears | At most 5,365,760 |

The observable detector can trigger at most 31 applied resets per lifetime because it needs at least three observations to first lock and six more for each reversal. The yoked condition matches its reset count. The oracle can reset up to seven times in a changing lifetime and zero times in a stable lifetime. Signs are consumed in all reward-modulated conditions for continuity with the archived reward rule.

## Endpoints and development screen

Pool the two winners within each ancestor and estimate contrasts across eight ancestors with equal weight. The changing endpoint is the full-lifetime optimal-choice fraction. Stable expected reward is 0.2 plus 0.6 times the optimal-choice fraction. Draw 10,000 paired whole-ancestor bootstrap resamples from seed `0x4530332d50414952` and report descriptive 95% percentile intervals.

The primary contrast is observable minus yoked on the changing panel. The timing screen requires its interval's lower bound to exceed zero. For practical improvement, require point estimates of at least five percentage points against both continuous learning and frozen weights on the changing panel. The stable expected reward estimate against continuous learning must remain at or above minus three percentage points. All four criteria must pass for this detector to qualify for a separate replication. These are development criteria for this fixed cohort of saved winners.

Report yoked and oracle effects against continuous learning. Report first and last six switch choices, the number of resets in the first 12 choices after a switch, the number of switches that received a reset in that window, and stable resets per 1,000 choices. A reset immediately before the first switched choice falls inside the timing window. Record an action/reward tape for every fresh lifetime using 0 for an unrewarded left choice, 1 for a rewarded left choice, 2 for an unrewarded right choice, and 3 for a rewarded right choice.

## Reproduction

Run the fixed matrix once, then require byte-identical serial replay and a passing independent audit. Check the input digests before and after replay. Preserve a failed or incomplete matrix with its diagnostics and stop at this registration.

```sh
mkdir runs/e03-resets-001
build/release/nbl e03-resets --run runs/e03-pilot-001 --cross-cells runs/e03-cross-001/cells.csv --workers 4 > runs/e03-resets-001/cells.csv
build/release/nbl e03-resets --run runs/e03-pilot-001 --cross-cells runs/e03-cross-001/cells.csv --workers 1 > runs/e03-resets-001/serial.csv
cmp runs/e03-resets-001/cells.csv runs/e03-resets-001/serial.csv
python3 -B scripts/analyze-e03-resets.py runs/e03-pilot-001/registration/manifest.toml runs/e03-cross-001/cells.csv runs/e03-resets-001/cells.csv > runs/e03-resets-001/report.md
```

The Python 3.11 audit reconstructs the mapping and reward streams, verifies all detector schedules from the action/reward tapes, checks the rotations and oracle interventions, and recomputes the readouts and logical work.

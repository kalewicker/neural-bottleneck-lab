# E03 block-start plasticity protocol

The saved-winner crossover found a negative reward-versus-sham assessment effect in changing contexts and a positive effect in fixed contexts. This diagnosis tests whether reward modulation still trails sham when both start a block with inherited weights and cleared eligibility traces. [Crossover closeout](e03-cross-closeout.md)

## Fixed schedule

Use the scored E03 archive and the crossover CSV with SHA-256 `746162d258623a9233c6fc404b16a950421374d0144eb32f1c9c8304e80664ee`. The sources are the reward-trained and sham-trained winners from all eight ancestors. Each winner supplies a reward donor and a sham donor on both of the existing 64-lifetime assessment panels.

Clone the donor's network, environment and sign stream at the start of every one of its eight 24-choice blocks. Cross retained or reset plastic state with frozen, reward-modulated or sham feedback for the full block. Reset restores inherited plastic weights, clears eligibility, and restores the reward baseline to 0.5. It preserves recurrent activations, prior-action and reward observations, and the environment clock. Reward and sham start from the same potential reward draws and sign stream and each rollout receives feedback from its own actions. The donor continuation supplies the retained condition under its own rule and advances the source lifetime.

The evaluator labels the initial block and each subsequent repeat or switch of the better arm. The intervention is scheduled at every block boundary. The better arm serves only to score and stratify the assessment.

| Quantity | Fixed count |
|---|---:|
| Donor trajectories | 64 |
| Donor block starts | 32,768 |
| Block assessments | 196,608 |
| Environment choices | 4,718,592 |
| Synapse operations | 188,743,680 |
| Plastic updates | 125,829,120 |
| Sign draws | 3,145,728 |
| Plastic edges restored and traces cleared | 3,932,160 |

The donor choice counts, rewards, block windows, trajectories and sign fingerprints must match the prior crossover. First decisions must match across feedback rules on each unchanged starting state. Retained and reset probes must also agree on every initial block. The report retains every scheduled stratum, including zero switched blocks on the stable panel.

## Contrasts

The primary stratum is switched blocks on the changing panel. Within each ancestor, pool choices from the four winner-origin and donor-rule combinations for each intervention. The endpoint is the optimal-choice fraction. The corresponding fixed-context repeat endpoint is expected reward, computed as `0.8 − 0.6 × inferior-arm fraction`.

| Contrast | Meaning of a positive effect |
|---|---|
| Retained reward minus reset reward | The carried plastic state raises performance under reward feedback |
| Retained reward minus retained sham | Reward feedback raises performance with the same carried state |
| Reset reward minus reset sham | Reward feedback raises performance after resetting the plastic state |
| Retained reward-minus-sham gap minus reset gap | Carrying plastic state increases the reward-versus-sham contrast |
| Reset reward minus reset frozen | Updating with true rewards improves performance over frozen weights after the reset |

Report the same contrasts for repeat blocks in both panels. Report the first and last six switch choices as descriptive windows. The bootstrap uses 10,000 whole-ancestor resamples from seed `0x4530332d50414952` with descriptive 95% intervals. Report the number of ancestors present in each stratum. These effects condition on archived winner genomes and donor block states. Weights and eligibility are restored together in the reset intervention.

## Reproduction

```sh
mkdir runs/e03-blocks-001
build/release/nbl e03-blocks --run runs/e03-pilot-001 --cross-cells runs/e03-cross-001/cells.csv --workers 4 > runs/e03-blocks-001/cells.csv
python3 -B scripts/analyze-e03-blocks.py runs/e03-pilot-001/registration/manifest.toml runs/e03-cross-001/cells.csv runs/e03-blocks-001/cells.csv > runs/e03-blocks-001/report.md
```

Use Python 3.11 or later for the independent schedule, count and contrast audit.

# E03 early switch-state protocol

The observable reset policy improved full-lifetime performance over continuous learning, yet it trailed frozen weights by 15.06 percentage points in the first six choices after a switch. This diagnosis distinguishes the effect of resetting plastic state immediately from the effects of state and observations that survive that reset. [Whole-lifetime closeout](e03-reset-closeout.md)

## Fixed workload

Use the 16 reward-trained and sham-trained winners from E03 ancestors 54001 through 54008 and both panels from the whole-lifetime reset diagnosis. The scored E03 manifest SHA-256 is `75c783b267f7dabd6b24efb3005f2dce29f07542621e63968e616fa4bb9c0feb`. The reset archive’s `cells.csv` SHA-256 is `67faf8f0345e0cd28d48c3b258b567d0a0365cb6ff7125e0f6755bc7625aaed9`. Each winner supplies 64 lifetimes of eight 24-choice blocks on each panel. Replay the observable policy and require all donor tallies, action/reward tapes, reset positions, work, sign fingerprints and motor trajectory fingerprints to match the archived values before writing trial outcomes.

At the start of each block, apply any reset the observable policy has already scheduled. Clone the network, bandit, sign stream and detector at that boundary. Cross three interventions independently in the resulting eight probes.

| Intervention | Boundary operation |
|---|---|
| Immediate plastic reset | Restore inherited weights, clear eligibility and restore the 0.5 baseline |
| Clear recurrence | Zero the activation array before the first decision, including the input slots that the decision immediately overwrites |
| Neutral observation | Replace the first input with the ordinary lifetime-start constant input, with its previous-action and reward channels zeroed |

Each probe makes six choices, receives feedback for its own actions, and continues the same reward-modulated updates and observable detector as the donor. A new detector trigger applies before the next probe choice if one remains. Preserve the environment clock and reward draws. Only the original donor advances to the next boundary. The evaluator applies the extra boundary interventions at every block start and labels the context using the mapping. The detector continues to receive just the chosen arm and reward.

| Quantity | Count |
|---|---:|
| Replayed observable lifetimes | 2,048 |
| Donor choices | 393,216 |
| Block starts | 16,384 |
| Six-choice probes | 131,072 |
| Probe choices | 786,432 |
| Total synapse operations and plastic updates, each | 47,185,920 |
| Total neuron operations | 11,796,480 |
| Total sign draws and detector observations, each | 1,179,648 |
| Assigned boundary plastic resets | 65,536 |
| Assigned activation zero writes | 983,040 |
| Assigned neutral observations | 65,536 |

Count the actual natural resets in the donor and in the six-choice continuations. A reset already applied by the donor at the boundary is shared by all eight probes. A commanded extra plastic reset at that boundary is charged as its own operation, and must leave the matched trajectory identical to the probe without it.

## Readouts

The primary endpoint is optimal-choice fraction in the first six choices of switched blocks on the changing panel. Compare immediate plastic reset with the unaltered continuation. Then compare adding both recurrence clearing and the neutral observation with plastic reset alone. Report the same contrasts for the first choice, which precedes new reward feedback. Include the individual recurrence and observation effects after plastic reset, their interaction, and the two repeat contexts as controls. Report all eight matched conditions and the archived frozen reference on switched blocks. The frozen policy contributes its own archived history.

Pool both origins within ancestor and weight ancestors equally. Use 10,000 paired whole-ancestor bootstrap resamples from seed `0x4530332d50414952` with descriptive 95% intervals. Retain all block starts, including initial blocks where every intervention must be inert. These comparisons apply to six-choice continuations from saved observable histories.

The unaltered probe must reproduce the donor’s feedback tape for its window. The independent audit reconstructs contexts, potential rewards, sign draws, detector histories and every subsequent reset from the archived and probe tapes. The diagnostic requires byte-identical serial replay and unchanged input digests. Preserve an incomplete or failed registration with its diagnostics.

## Reproduction

```sh
mkdir runs/e03-switch-state-001
build/release/nbl e03-switch-state --run runs/e03-pilot-001 --reset-cells runs/e03-resets-001/cells.csv --workers 4 > runs/e03-switch-state-001/cells.csv
build/release/nbl e03-switch-state --run runs/e03-pilot-001 --reset-cells runs/e03-resets-001/cells.csv --workers 1 > runs/e03-switch-state-001/serial.csv
cmp runs/e03-switch-state-001/cells.csv runs/e03-switch-state-001/serial.csv
python3 -B scripts/analyze-e03-switch-state.py runs/e03-pilot-001/registration/manifest.toml runs/e03-resets-001/cells.csv runs/e03-switch-state-001/cells.csv > runs/e03-switch-state-001/report.md
```

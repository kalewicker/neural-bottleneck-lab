# E03-T02 fixed-generation development pilot

The registered cohort contains eight fresh ancestors and 32 treatment assignments. The primary endpoint is the gain in optimal-arm choice fraction for reward-modulated learning over the matched sham. This public development pilot informs a later independent confirmation. [Manifest](../configs/pilot/E03-t02.toml)

## Cohort and interventions

- Seeds 54001 through 54008 are fixed in numeric order. Seed parity balances which arm is better in the fixed context. The E00, E02, and readiness panels used separate seeds. The eight hidden units are an engineering choice from E02 and the checkpoint readiness run. [E02 closeout](e02-calibration.md)
- Each population has 64 genomes. Baseline evolution lasts 20 fixed-context generations. Training uses four lifetimes per genotype, with eight blocks of 24 choices. The final training winner must exceed 0.75 expected reward on a distinct 64-lifetime fixed-context gate panel. Every assigned seed and arm keeps its row if the ancestor misses the gate.
- Each established population forks at generation 20 into static, Hebbian, reward-modulated and sham arms. A frozen migration probe checks the full population before each arm evolves for 100 generations on changing contexts. All arms share the task draws and generation horizon. Hebbian, reward and sham share the same eligibility rule and rate. Reward and sham share draw and update counts. The sham randomly flips the sign of the learning signal around the fixed 0.5 baseline with a fair independent draw. The observation stream and score both use true rewards.
- Final winners are selected by the last training panel. Each winner is then assessed with intact learning and with learning frozen from lifetime start on 64 shared changing-context lifetimes. The intact winner and the ancestral elite are also assessed on a distinct shared panel of 64 fixed-context lifetimes. That panel is separate from the establishment gate. The first and last six choices per block supply descriptive early and late readouts.

## Endpoints and missing outcomes

Each independent ancestor supplies one row of paired effects. Positive values indicate improvement. Over the fixed changing-context horizon, normalized acquisition is the fraction of choices of the better arm, equivalent to one minus normalized expected regret. The primary contrast subtracts the sham's intact acquisition from the reward arm's intact acquisition. The development margin is 0.05, equivalent to 0.03 expected regret per choice. The secondary reward-minus-static contrast uses the same scale and margin. The reward arm's intact-minus-frozen difference measures the effect of enabled plastic updates on the same genotype. Its development margin is also 0.05.

The stable-context guardrail is expected reward for the intact reward arm minus expected reward for its ancestral elite, with a margin of −0.03. Expected reward is 0.8 minus 0.6 times the fraction of choices of the inferior arm. The stable comparison is paired independently of the establishment rule.

The primary and secondary point estimates use complete four-arm cases. All eight assigned seeds and 32 branch rows remain visible, with explicit status for non-establishment, failure, budget exclusion or a wall limit. Non-establishment is part of coverage and outside the established-ancestor estimand. For an established case with missing outcomes, the analysis reports extreme bounds on the mean over established ancestors using [−1, 1] for the acquisition differences and [−0.6, 0.6] for the expected-reward difference. No numeric outcomes are assigned to those missing rows.

The analysis reports every paired effect, the mean, the median, and the 2.5th and 97.5th percentiles of 10,000 bootstrap means. Resampling draws whole complete ancestors with replacement in manifest order, using seed `0x4530332d50414952`. Intervals are omitted with fewer than two complete pairs. These are descriptive pilot intervals. A synaptic-mechanism claim also requires a selective intervention beyond the freeze comparison.

## Work reservation and stop conditions

The runner reserves complete cases in manifest order. Work includes all candidate lifetimes, the gate, frozen migration probes, both changing-context assessments, and the stable-context assessments. Each network has ten computed neurons and 40 synapses. Reserved work from a non-established ancestor remains assigned to that case.

| Counter | Per assigned ancestor | Full cap |
|---|---:|---:|
| Environment choices | 20,865,024 | 166,920,192 |
| Synapse operations | 834,600,960 | 6,676,807,680 |
| Plastic updates | 592,773,120 | 4,742,184,960 |

The evaluation wall limit is 900 seconds from the start of case evaluation. It is checked at generation, migration, and assessment boundaries. The batch publishes its completed and terminal rows after a cooperative wall stop. Any unobserved endpoints stay missing. There is no outcome-dependent seed replacement, extension, or retry within this registration.

## Reproduction and artifacts

Run the non-executing reservation check first. The launch command uses a fresh destination and persists the manifest, build fingerprint, and case schedule before evaluating the cohort. Record the source revision and manifest digest with the launch.

```sh
build/release/nbl e03-plan --manifest configs/pilot/E03-t02.toml
git rev-parse HEAD
shasum -a 256 configs/pilot/E03-t02.toml
build/release/nbl e03 --manifest configs/pilot/E03-t02.toml --out runs/e03-pilot-001 --workers 4
```

`results/cases.csv` and `results/branches.csv` retain the registered denominator and measured work. `results/assessment_windows.csv` contains the stable and block-window readouts. `results/paired_effects.csv` and `results/paired_analysis.md` contain the preregistered contrasts. Generation traces and checkpoints live under the corresponding case and treatment directories.

## Prelaunch validation

The registered manifest SHA-256 is `75c783b267f7dabd6b24efb3005f2dce29f07542621e63968e616fa4bb9c0feb`. The plan check reserved all eight cases at the exact work caps. A separate short engineering run used the pilot geometry, two distinct seeds, and two generations per phase. It completed both ancestors and all eight branches with 1,425,408 choices. Serial replay matched the emitted artifacts. An independent calculation from the CSV counts reproduced all four contrasts for each engineering seed. [Engineering manifest](../configs/fixtures/E03-pilot-smoke.toml)

The Release and ASan/UBSan suites passed. They include a synthetic wall stop, checks for undefined and bounded missing effects, and assessment coverage. The pilot cohort is ready for its first scored run.

# Neural Bottleneck Laboratory

The Neural Bottleneck Laboratory is a headless C++20 implementation of the T02 bandit, an N02 mechanism assay with authored recurrent and synaptic controls, and an N03 fixture for paired identity edits and zero-gated residual insertion. E02 calibrates bounded evolutionary search. E03 exercises generation-boundary checkpoints and matched treatment forks on the T02 runtime.

## Reproduce the fixtures

Use CMake 3.24 or later, Make, and Clang or GCC on macOS or Linux. From this directory, run the following commands with a fresh destination under `runs/`.

```sh
cmake --preset release
cmake --build --preset release --parallel
ctest --preset release
build/release/nbl campaign --manifest configs/fixtures/E00.toml --out runs/e00-replay --workers 4
build/release/nbl verify --run runs/e00-replay --workers 2
build/release/nbl report --run runs/e00-replay > runs/e00-replay/report.md
build/release/nbl report --run runs/e00-replay --format csv > runs/e00-replay/metrics.csv
build/release/nbl assay --suite n03
```

The `sanitize` configure, build, and test presets enable AddressSanitizer and UndefinedBehaviorSanitizer. Manifests use flat TOML with unsigned integers and single-line arrays of integers.

## E02 evolutionary search calibration

```sh
build/release/nbl calibrate --manifest configs/calibration/E02.toml --out runs/e02-development --workers 4
```

The public manifest fixes four seeds, three hidden sizes and two population sizes. Across ten generations including the initial population, every genotype sees two shared lifetimes of four blocks with twelve choices. Selection uses observed rewards. Elites are reevaluated on each fresh generation panel. The top five percent rounded up survive, and size-three tournaments produce children with one Gaussian weight or bias edit each. The sampled sparse topology stays fixed within a lineage. Neural weight updates are disabled for this calibration.

An offline assessor evaluates the first and final training winners on the same eight fresh lifetimes, using keys outside the training panels. It reports expected regret alongside observed reward. Matching training seeds share environment draws across size settings. Population sizes and network sizes spend different amounts of work by design. The comparisons quantify search and cost on this development task.

The runner pins the manifest, build fingerprint and 24-case schedule in `registration/` before evaluation. It reserves a prefix of whole cases under both caps, including assessment. The default caps are 571,392 environment steps and 70,090,752 synapse operations. The `results/` directory publishes case outcomes, generation traces, and a report together. Failed or budget-excluded cases keep their registered rows. Timing lives in a separate file so logical results can be compared byte-for-byte across worker counts. E02 publishes a complete calibration batch, and the lifetime-level resume commands below apply to E00.

The release run, worker benchmarks, and replay checks are recorded in the [E02 closeout](docs/e02-calibration.md).

## E03 population checkpoint and fork readiness

```sh
build/release/nbl e03 --manifest configs/fixtures/E03-readiness.toml --out runs/e03-readiness --workers 4
build/release/nbl verify-e03 --run runs/e03-readiness --workers 1
```

The readiness manifest fixes four seeds. Each 16-genome ancestor evolves for eight generations in a fixed hidden context and is assessed on a separate fixed-context panel. The top elite must exceed 0.75 expected reward. Cases below the gate retain all four branch rows without a branch outcome. The runner reserves the full paired case, including baseline, migration probe, continuation and assessment, before choosing any treatment outcome.

The population checkpoint stores ordered genomes as exact float bits, lineage links, the next generation and ID, and logical training work. The ready population contains inherited weights. Lifetime weights, activations and eligibility reset for each rollout. Each branch pins the ancestral checkpoint CRC and fork generation. The static, Hebbian, reward-modulated and sham branches all take the same frozen migration probe before the first treatment update. Their migration trajectory fingerprints must match.

The plastic branches share a pre/post eligibility rule and the same rate, decay and bounds. Hebbian modulation is constant. The reward and sham branches use the same fixed 0.5 reward baseline. Their modulator has equal magnitude for either reward. An independent, fair sign draw randomizes the sham learning signal while the true reward still reaches the observation and score. The reward and sham branches consume the same sign stream. Both assessment modes use a paired panel and the same selected genotype, with plasticity intact or disabled from lifetime start.

The runner reloads the ancestor, every fork, and the midpoint of each branch. Verification regenerates and byte-checks the checkpoints, generation traces and reports while advancing in memory. The public readiness panel exercises those contracts on six continuation generations per arm. Population-scale treatment estimates require the separate E03 pilot. [Readiness closeout](docs/e03-readiness.md)

### E03 development pilot

```sh
build/release/nbl e03-plan --manifest configs/pilot/E03-t02.toml
```

The plan command validates the full pilot reservation without evaluating a policy. The manifest fixes eight fresh ancestors, 64 genomes per population, 100 continuation generations per treatment and 64 lifetimes per assessment panel. The runner records early and late changing-context outcomes, a separate stable-context assessment, and ancestor-level paired estimates. [Pilot protocol](docs/e03-pilot.md)

The scored pilot completed all 32 branches. Reward modulation reduced optimal-arm choices by 7.40 percentage points against the matched sham across the eight ancestors. [Scored pilot closeout](docs/e03-pilot-closeout.md)

The saved-winner crossover attributes a larger share of that estimated gap to the assessment rule than to the selected genomes. The same reward updates improved expected reward in fixed contexts. [Crossover diagnosis](docs/e03-cross-closeout.md)

Matched block-start probes identify accumulated plastic state as the main source of the lifetime penalty. Restoring inherited weights and clearing eligibility improved optimal choices by 10.40 percentage points after switches. [Block-start diagnosis](docs/e03-block-closeout.md)

Whole-lifetime resets triggered by actions and rewards improved changing-context choices by 6.80 points over continuous reward learning and trailed frozen weights by 0.67 points. The registered development screen stopped the detector at this stage. [Whole-lifetime reset diagnosis](docs/e03-reset-closeout.md)

Matched six-choice probes show that an immediate plastic reset helps after a switch. After that reset, clearing recurrent activations adds 19.44 points in switched contexts and costs 10.96 points when a changing-panel context repeats. [Early switch-state diagnosis](docs/e03-switch-state-closeout.md)

An action-and-reward trigger for clearing recurrence improved full-lifetime optimal choices by 0.76 points over early plastic reset alone. The joint policy gained 2.38 points over frozen weights, below the five-point replication requirement. [Whole-lifetime recurrence reset diagnosis](docs/e03-recurrence-closeout.md)

Advancing the same resets to the true switch times recovered 3.26 points of changing-context accuracy. Removing unmatched resets restored 2.13 points of stable expected reward. [Reset timing diagnosis](docs/e03-reset-timing-closeout.md)

Graded recurrence attenuation reached nearly every early switch window. Its changing-context estimate was 0.55 points below confirmed joint reset alone and 1.42 points below frozen weights. [Recurrence attenuation diagnosis](docs/e03-attenuation-closeout.md)

A clock-free Bayesian observer reached 90.30% optimal choices, 10.12 points above the early-joint neural controller. The block-clock reference reached 79.79% in the first six switched choices, compared with 38.83% for the clock-free observer. [Observable evidence benchmark](docs/e03-observers-closeout.md)

An added connection learned to read an authored recurrent evidence unit and improved changing accuracy by 2.63 points over sham. The learned edit fell short of its development margins. The same feature at a fixed gain added 5.72 points over the frozen parent. [Local evidence readout](docs/e03-evidence-readout-closeout.md)

Transferring the learned weight into fresh lifetimes gained 5.86 points over sham transfer and 4.79 points over a frozen zero gate. The latter was just below the registered five-point margin. [Learned gate transfer](docs/e03-gate-transfer-closeout.md)

Muting the transferred weight on feedback conflict gained 15.29 points over always-on and 10.16 points over the shifted mute schedule in the first six choices after a switch. Its full-lifetime gain over the zero gate was 2.85 points, below the five-point margin. [Transferred gate routing](docs/e03-gate-routing-closeout.md)

Partitioning those saved mute schedules at known switches recovered 3.53 points over the full lifetime when outside-window mutes were removed. The retained early mutes gained 14.50 points over always-on in the first six choices after a switch. [Gate mask localization](docs/e03-gate-localization-closeout.md)

## T02 task and readouts

The public manifest schedules 64 paired lifetimes of eight blocks of 24 choices. Each hidden mapping is an independent pseudorandom draw. Reward probabilities are 0.8 and 0.2. A potential reward is determined by seed, panel, lifetime, block, choice, and arm. A policy's path through earlier choices therefore cannot change the reward it receives after reconverging with another policy. All neural policies receive a constant channel and a one-hot encoding of the previous action and reward. Feedback arrives after the action, and block boundaries preserve state and carry no observation cue.

The regret endpoint charges 0.6 per inferior-arm choice. The reported work ledger includes five changing-context policy runs per lifetime and four fixed-mapping donor runs. The windowed count reference and both learning controls use only action and reward history. The synaptic control has an authored signed-choice modulation rule. Its learned weight and the fixed recurrent control's motor activation implement comparable leaky accumulation in different state variables.

Each transplant trains the same genome on opposite fixed mappings and reads one choice on a neutral observation with learning frozen. The probes use intact state, reset state, weights alone, activations alone, and restoration of both. Restoration is evaluated before feedback and tests exact motor output bits. Eligibility and reward baseline have no role in that readout. The fixed panel gate is documented in the generated report, and the CSV lists each pair's readouts and trajectory fingerprints. The panel supplies engineering evidence about known mechanisms. Population search, sealed confirmation, and transfer have separate experimental milestones.

## Checkpoints and budget

The unit of work reservation is a whole paired lifetime including donor training. When the environment budget cannot fund another pair, the run preserves its registered denominator and reports `budget_exhausted`. Synapse, neuron, plasticity, tabular, and probe work are recorded as separate counters.

```sh
build/release/nbl campaign --manifest configs/fixtures/E00.toml --out runs/e00-partial --stop-after 8
build/release/nbl fork --ancestor runs/e00-partial --out runs/e00-fork
build/release/nbl resume --run runs/e00-partial --workers 4
build/release/nbl resume --run runs/e00-fork --workers 2
```

A checkpoint contains the canonical manifest values, ordered completed outcomes, work, build fingerprint, and a CRC-32 trailer. Forks record the source checkpoint's payload CRC and can resume independently. The format pins a reference source and build configuration. Exact replay is checked with the same executable, and cross-platform numerical agreement is unverified.

The runner follows EBL's publication pattern with a separate NBL format. It takes an exclusive writer lock, closes a staging file, and uses a single rename to publish the outcomes and work together. Resume reads the last committed checkpoint. An abandoned staging file can survive interruption, and the runner reevaluates that unfinished batch. Checkpoints are at batch boundaries between lifetimes. The process-termination test exits after staging and before publication, including at the budget boundary. Power-loss durability is outside this fixture.

## N03 edit controls

The authored parent has an old task and a second task with either an available or absent input feature. Outcomes are measured on fixed examples after eight adaptation examples per valid child and per identity clone. The identity proposal reproduces the parent's own gain when the feature is available. The residual adds a linear hidden unit with a zero outgoing gate, preserves the initial motor outputs, and learns a nonzero gate from feedback. With the parent feature absent, the residual provides a learning signal and enables a retained gain. Invalid target proposals contribute zero child gains in the registered denominator. The assay reports absolute J₁ and the paired difference versus identity for each case.

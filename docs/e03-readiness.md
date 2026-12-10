# E03 population checkpoint and treatment readiness

The public readiness panel established **4 of 4 ancestors** and completed **16 of 16 branches**. It spent exactly **222,720 environment steps**, **8,908,800 synapse operations**, and **4,608,000 plastic updates**. The manifest fixed the seeds, generation horizons, establishment threshold and budgets before the run. [Manifest](../configs/fixtures/E03-readiness.toml)

## Checkpoint and control results

- Each ancestral snapshot represents the population ready for generation 8, after reproduction from generation 7. Each fork inherited the same genome bits, lineage and cursor. It records the ancestor's CRC and fork generation. Midpoint and final checkpoints were at generations 11 and 14.
- The frozen migration probe produced identical population trajectories in all four forks per ancestor. The reward-modulated and sham arms also matched on assessment sign-stream fingerprints, sign draws, plastic-update counts, and forward work. The sham still received the true reward in its observation and score.
- All 52 checkpoints passed CRC and ancestry checks. The four-worker checkpointed run and the serial run matched byte-for-byte. A read-only serial replay reproduced the checkpointed continuation while advancing in memory through the same generation boundaries.
- Release and ASan/UBSan suites passed on arm64 macOS. The tests cover a damaged checkpoint, a non-established ancestor, and a plastic-update cap that excludes all four assigned branches before any case starts. A fresh E02 replay reproduced its previous case outcomes and generation traces.

## Assessment

This four-seed panel exercises treatment installation and paired evaluation. Mean expected regret uses the common assessment panel and 0.6 regret per inferior-arm choice.

| Treatment | Intact mean regret | Frozen mean regret |
|---|---:|---:|
| Static | 0.23438 | 0.23438 |
| Hebbian | 0.23438 | 0.23438 |
| Reward-modulated | 0.23125 | 0.23438 |
| Sham | 0.23477 | 0.23438 |

All twelve plastic branches changed lifetime weights. Intact and frozen assessment regret differed in three branch pairs. These observations describe the registered readiness settings. The population-scale E03 pilot has its own cohort, horizon and analysis.

## Provenance

Use the [README reproduction commands](../README.md#e03-population-checkpoint-and-fork-readiness) to regenerate the checkpoint tree and reports.

| Artifact | Identifier |
|---|---|
| Reference build | `fed9df0b119fbc6bf09cc5244695663c8f1b90676ed3c01fa4202aea192cd506` |
| Manifest SHA-256 | `266ea9c73a14d593c18cea0777328391ed966c69f1f9ad8da45c4462165e167d` |
| Case CSV SHA-256 | `348f6ac19faab67cbe8e28f1d86e321ae6cd1cd18fb0e8959a4b44cb1899746c` |
| Branch CSV SHA-256 | `5fe028cbfbb6368f5905660ad15c4fa66bb86823514539f30f2b2673f26ed747` |

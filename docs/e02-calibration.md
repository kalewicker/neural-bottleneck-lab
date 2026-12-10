# E02 T02 search calibration

The registered public panel completed all 24 cases and 240 generations. It used **571,392 environment steps** and **70,090,752 synapse operations**, including the offline assessment. There were zero failed or budget-excluded cases. [Manifest](../configs/calibration/E02.toml)

## Assessment

The first and final training winners were assessed on the same eight fresh lifetimes per case. Fifteen cases improved, one tied, and eight worsened. The average decrease in expected regret was 0.0222 per choice across the registered cases. The size settings share the same four seeds, so these counts describe the calibration matrix. The larger populations received more candidate evaluations.

| Hidden units | Population | Seeds | Initial regret | Final regret | Improved |
|---:|---:|---:|---:|---:|---:|
| 8 | 16 | 4 | 0.2363 | 0.1992 | 3 |
| 8 | 32 | 4 | 0.1762 | 0.1199 | 4 |
| 16 | 16 | 4 | 0.2277 | 0.2289 | 2 |
| 16 | 32 | 4 | 0.2148 | 0.1902 | 3 |
| 32 | 16 | 4 | 0.2277 | 0.2094 | 2 |
| 32 | 32 | 4 | 0.1793 | 0.1812 | 1 |

## Runtime

AppleClang 17 Release build on arm64 macOS. Each row summarizes three sequential replays of the full matrix. Wall time covers case evaluation, and peak resident memory covers the whole child process. The short workload measures startup and parallel throughput for this panel.

| Workers | Median wall time (ms) | Median peak RSS (MiB) |
|---:|---:|---:|
| 1 | 351.7 | 4.67 |
| 2 | 190.7 | 4.17 |
| 4 | 108.8 | 5.17 |
| 6 | 82.3 | 6.23 |
| 8 | 73.9 | 6.75 |

All 15 replays matched the registered plan, case outcomes, generation traces and report byte-for-byte. Release and ASan/UBSan tests passed. The suite also checks that changing the assessment length leaves training traces identical and that each work cap excludes the first case it cannot fund. A fresh E00 replay reproduced the earlier fixture CSV.

## Provenance

The following digests identify the recorded inputs and logical outputs. Use the reproduction command in the [README](../README.md#e02-evolutionary-search-calibration).

| Artifact | Identifier |
|---|---|
| Reference build | `6b4e96ade62f32a07ee04db2cad471030b2b68c4ab6b1d3564d4b65172c80616` |
| Manifest SHA-256 | `8c740442e6a8e5334b17b563cddd1d794d53715a247f4e50f7b27e9d0aa4d66e` |
| Plan CSV SHA-256 | `d430b1948b8394720764c90e1c7ade73202d6e73d5ac3ac857812a8c19093329` |
| Case CSV SHA-256 | `1ebe47535dd4a1b9414c94748892b81a72a1c7af04d6fd19ba9dc90f3249fa4d` |
| Generation CSV SHA-256 | `c62e064e4cf8bfd9d0a2d5dd1c75bba1b7e250c3ae26c295a1767967a1a8797b` |

E02 establishes calibration coverage and deterministic search on the development panel. The E03 pilot will need a population checkpoint and paired forks for the static, Hebbian, reward-modulated, and sham branches.

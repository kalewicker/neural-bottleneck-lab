# E03 gate mask localization closeout

Removing the conflict mutes outside the first six choices after a switch recovered **3.53 percentage points** of full-lifetime accuracy (95% interval +1.45 to +5.81). Keeping just the early mutes still gained **14.50 points** in the first six choices over always-on (+9.71 to +19.59). Both registered diagnostic checks passed. [Registered protocol](e03-gate-localization-protocol.md)

## Matched results

Each group replayed the same archived winner, donor gate, and potential rewards under four masks. The two partitions divide the saved conflict mask by actual switch times. Each partition receives feedback from its own actions and follows its assigned schedule throughout the lifetime. Both winner origins are pooled within each ancestor, and the eight ancestors have equal weight.

| Schedule | First-six mutes | Outside mutes | Lifetime optimal choices | First six | Outside |
|---|---:|---:|---:|---:|---:|
| Always-on gate | 0 | 0 | 83.03% | 29.62% | 89.48% |
| All archived conflict mutes | 14,132 | 40,935 | 81.22% | 44.91% | 85.57% |
| First-six mutes only | 14,132 | 0 | 84.75% | 44.12% | 89.64% |
| Outside mutes only | 0 | 40,935 | 79.44% | 30.11% | 85.38% |
| Archived frozen zero gate | 0 | 0 | 78.37% | 50.21% | 81.78% |

| Paired effect in percentage points | Lifetime | First six | Outside |
|---|---:|---:|---:|
| Remove outside mutes with early mutes applied | +3.53 [+1.45, +5.81] | −0.78 [−2.38, +0.51] | +4.07 [+1.65, +6.77] |
| Add early mutes with outside mutes absent | +1.72 [+1.08, +2.33] | +14.50 [+9.71, +19.59] | +0.15 [−0.04, +0.40] |
| Add early mutes with outside mutes applied | +1.78 [+1.11, +2.45] | +14.79 [+9.90, +20.03] | +0.19 [−0.08, +0.58] |
| Add outside mutes with early mutes absent | −3.59 [−5.77, −1.59] | +0.49 [−0.59, +1.87] | −4.10 [−6.65, −1.77] |
| Interaction of early and outside mutes | +0.06 [−0.10, +0.24] | +0.29 [−0.04, +0.60] | +0.03 [−0.15, +0.23] |
| Early-only schedule minus archived zero gate | +6.38 [+4.06, +8.65] | −6.09 [−11.95, −1.00] | +7.86 [+4.82, +10.83] |

Outside mutes reduced full-lifetime accuracy whether early mutes were present or absent. The estimated interaction was small relative to either effect, and its interval included zero. The early-only schedule gained 6.38 points over the zero gate across the lifetime while trailing it by 6.09 points just after a switch.

These effects concern a schedule recovered from the prior trajectories and partitioned with hidden switch times. The earlier conflict rule used feedback alone, including on the reversed stable panel where it muted 20.10% of choices. The present comparison isolates the cost of the outside mutes while holding the recorded early mask fixed. [Gate routing closeout](e03-gate-routing-closeout.md)

## Verification

The protocol and auditor were committed at `53c6e0d` before execution. All 2,048 archived trajectory replays matched and all 2,048 partitioned lifetimes completed. Four-worker and serial cells matched byte-for-byte. The audit reconstructed the applied masks, checked the copied gate bits, verified each choice's reward draw, and reconciled all 786,432 choices and 110,134 mutes. All 240 archived input digests were unchanged. The previous gate routing and transfer cells still reproduced exactly. The release and ASan/UBSan suites passed five tests each.

The local `runs/e03-gate-localization-001/` directory contains the tapes and receipts. The cells SHA-256 is `742bda2d224cf1ac29833110dc2f27c27a44efb7636fce3cf5a4c5f0fa0dc109`. The generated report SHA-256 is `bc5f7ff173dd5c63b7760179fed0bb21aea82579b52d50579af04dc0df83035d`.

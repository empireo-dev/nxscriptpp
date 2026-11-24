# Rendering-fix verification rerun — 2026-11-24

Same saved 1,000-file manifest as `../verification-1000-2026-11-24`; all input SHA-256 values were checked before execution. Six concurrent isolated processes, 120-second per-file timeout. Current CMake objects, current native verifier, numeric pycdc patch and exact uncompyle6 string/docstring rendering. No experimental large-literal reduction, verifier changes or fallback-on-tool-error policy changes. Scripts are compiled and inspected, never executed.

## Verified outputs by highest required tier

| Backend | Tier 1 | Tier 2 | Tier 3 | Total |
| --- | ---: | ---: | ---: | ---: |
| pycdc | 521 | 1 | 0 | 522 |
| fallback | 284 | 0 | 15 | 299 |

These are the highest tiers required by successful whole-file comparisons, including nested code. This run uses the actual verifier without entry-counter instrumentation; it does not measure how many rejected comparisons enter each tier.

## Final outcomes

| Outcome | Original batch | Current |
| --- | ---: | ---: |
| accepted | 766 | 821 |
| verification_rejected | 84 | 29 |
| tool_error | 116 | 116 |
| crash | 33 | 33 |
| timeout | 1 | 1 |

## Per-file transitions

- accepted -> accepted: 766
- tool_error -> tool_error: 116
- verification_rejected -> accepted: 55
- crash -> crash: 33
- verification_rejected -> verification_rejected: 29
- timeout -> timeout: 1

The remaining timeout is a9ea37b3.enc (`comm/data/item_ip_finalized.pyc`), the same large metadata input as before. Its large-literal workaround is still a separate planned change. Tool errors and native crashes remain upstream issues; current policy terminates those files before trying the fallback.

Detailed route status, reasons and stderr are in results.jsonl; source hashes and aggregate counts are in summary.json. The archived run.py builds the diagnostic probe against current production objects and reads the original saved manifest. Build the project before rerunning it.

# 1,000-script verification audit — 2026-11-24

## Sampling and execution

- Population: **47,438** `.enc` entries in `HPMA_PROJECT/unpacked/script/_unnamed`.
- Fixed seed: `20261124`; sort by encrypted size/name, split into ten equal-population size deciles, randomly choose 100 from each, then shuffle.
- Sample: 1,000 unique files; 2,679,701 encrypted bytes; size range 73–96,556 bytes.
- Actual Worker decryption → opcode deobfuscation → pycdc → compile/native verification → uncompyle6 fallback/verification when appropriate. Compiler/decompiler errors reject immediately, matching current policy.
- One isolated process per script, six concurrent processes, 120-second per-file timeout. Isolation contains native crashes. This measures acceptance/tier usage, not persistent-worker throughput.
- Native verifier instrumentation increments counters on real tier entry, including nested code pairs. No production source was changed. The diagnostic copy is compiled with `-O2`; other linked objects come from the current CMake build.
- Tier in a result is the highest tier used by its comparison (including nested functions), **not** proof that the graph matcher ran: unsupported graph flow returns an inconclusive tier-3 result before graph matching. Actual graph entry is counted separately below.

## Successful results by highest required tier

| Route | Tier 1: exact | Tier 2: local normalization | Tier 3: control flow | Total verified |
| --- | ---: | ---: | ---: | ---: |
| pycdc | 103 | 1 | 0 | 104 |
| fallback | 651 | 0 | 11 | 662 |

**754/766 verified outputs (98.43%) passed tier 1.** This is conditional on a successful verification; errors and unresolved comparisons are counted separately.

## Actual tier entry (number of files)

| Route | At least one code-pair comparison | Entered tier 2 | Actually entered tier 3 | Hit an unsupported graph case |
| --- | ---: | ---: | ---: | ---: |
| pycdc | 851 | 748 | 426 | 342 |
| fallback | 746 | 95 | 95 | 5 |

A file can enter several tiers, so these columns overlap. Code-object-pair counters, which can exceed file counts, are in summary.json and results.csv.

## All completed verification outcomes

| Route | Same | Different | Inconclusive |
| --- | ---: | ---: | ---: |
| pycdc | 104 | 320 | 427 |
| fallback | 662 | 75 | 9 |

Files that fail compilation never reach the native verifier. Do not include those errors in its failure rate.

## Final outcomes across all 1,000 files

| Outcome | Count |
| --- | ---: |
| accepted | 766 |
| tool_error | 116 |
| verification_rejected | 84 |
| crash | 33 |
| timeout | 1 |

### Error groups

- `pycdc_compile_verify`: 77
- `pycdc`: 39

### Recovered script categories

- `scene`: 276
- `comm`: 267
- `ui`: 162
- `combat_logic`: 102
- `module`: 47
- `combat_view`: 36
- `lib`: 31
- `rtt_preset`: 25
- `comm_client`: 25
- `entities`: 8
- `SunshineSDK`: 4
- `montage`: 4
- `tool`: 2
- `patch`: 2
- `mbengine`: 2
- `debug`: 1
- `rtt_editor`: 1
- `[root]`: 1
- `client_tool`: 1
- `warner_eula`: 1
- `area`: 1
- `manager`: 1

Categories are recovered top-level source folders, not inferred semantic classifications. All input files have `.enc` extension. This is size-stratified sampling, not guaranteed quota sampling by source category.

## Reading the result

Tier 1 must be assessed separately for pycdc candidates and for fallback candidates. A high tier-1 share among accepted outputs can coexist with frequent pycdc fallthrough. Tier 2/3 successes measure extra acceptances supplied by the staged verifier; attempted tiers include unsuccessful work too.

Do not weaken comparisons to mask native crashes, syntax errors, or unsupported exception/generator flow. These have different causes and need separate investigation.

## Artifacts

- `manifest.json`: selected inputs, encrypted sizes, strata, and SHA-256 hashes.
- `results.csv`: one row per input with route, tier, counters, outcome, and errors.
- `results.jsonl`: raw per-file records and diagnostic output.
- `summary.json`: aggregate counters.
- `probe.cpp`, `verify-instrumented.cpp`, `run.py`, `summarize.py`, `report.py`: exact diagnostic sources used. Runner/probe paths reflect the original `/tmp/nx1000` execution location; they are not added to the application build.

747 files selected fallback; 746 completed fallback verification and one timed out during fallback decompilation. The 77 pycdc source compilation errors were rejected before fallback, following the current policy. All 1,000 inputs decrypted successfully.

The additional tiers rescued 12 files in this sample (one via tier 2, eleven via tier 3), increasing verified outputs from 754 to 766. Among the 851 pycdc candidates that reached verification, 747 (87.78%) fell through to fallback. Tier 1 is the default among accepted outputs; pycdc's candidates frequently fail verification.

Reproduction on the current Linux build: `python3 build_probe.py`, then `python3 run.py` (fixed original seed/input location; logs under `/tmp/nx1000`). Source hashes are in source_hashes.json.

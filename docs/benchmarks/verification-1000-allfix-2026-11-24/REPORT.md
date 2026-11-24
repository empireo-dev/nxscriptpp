# 1,000-script audit after recovery, verifier and native compaction fixes — 2026-11-24

## Method

Same original saved manifest: all 1,000 encrypted input SHA-256 hashes checked. Current Worker decrypts and deobfuscates every input into an isolated temporary input directory. Actual Master dispatches those restored .pyc files to six persistent worker processes, using the real IPC stage reporting, replacement and forced-uncompyle6 retry logic. This does not use the unimplemented unpack command.

Only diagnostic copies of python_tools.cpp and worker_main.cpp add stderr event/result logging; all verification and candidate selection use the current production algorithms. No production source was edited for measurement. The PythonTools adapter copies use -O2; production objects retain their existing CMake flags. No game scripts are executed. Every published output passed native verification.

An external audit watchdog retains the 120-second processing-attempt limit. Production still has no processing deadline. Native crash attempts and successful recovery are counted separately; a recovered attempt is not a final failed file. This run uses persistent workers, unlike the earlier one-process-per-file audits, so elapsed times are not a controlled throughput comparison.

## Verified outputs by highest required tier

| Route | Tier 1 | Tier 2 | Tier 3 | Verified |
| --- | ---: | ---: | ---: | ---: |
| pycdc | 521 | 4 | 0 | 525 |
| fallback | 366 | 29 | 33 | 428 |

Accepted **953/1000 (95.3%)**. Tier 1 handled **887/953 (93.07%)** accepted outputs. These are highest required tiers for accepted whole-file comparisons, not counts of tier entry.

## Comparison

| Final outcome | Original | Rendering fixes | All current fixes |
| --- | ---: | ---: | ---: |
| accepted | 766 | 821 | 953 |
| verification_rejected | 84 | 29 | 47 |
| tool_error | 116 | 116 | 0 |
| process_failure | 33 | 33 | 0 |
| timeout attempts | 1 | 1 | 0 |

Jobs retried with forced uncompyle6 after interrupted pycdc: **33**; accepted after that retry: **19**.
Same-process fallback after pycdc tool/compile errors: **116**. Fallback after a completed negative/inconclusive pycdc verification: **326**.
Decompilation dispatch elapsed: **107.67 seconds**, excluding preparation/build.

## Per-file transitions

original:
- failed -> accepted: 187
- accepted -> accepted: 766
- failed -> verification_rejected: 47

rendering:
- failed -> accepted: 132
- accepted -> accepted: 821
- failed -> verification_rejected: 47

## Remaining failures

See results.jsonl for each final failure message and all attempted verification results. stdout.txt records final master results and retry flags; stderr.txt preserves diagnostic events, warnings and native assertion messages. prepared.tsv maps hashed archive names to embedded script paths. Source hashes and the saved diagnostic sources identify the measured implementation.

Remaining comparisons: 46 inconclusive, one different. Reasons: 40 unsupported
implicit block/exception/generator flows, six unmatched instruction structures,
one constant-type difference. These reasons do not establish that every output
is wrong; inconclusive outputs remain conservatively rejected.

Of the prior 116 tool-error files, 98 now verify and 18 reach verification but
remain rejected. Of the prior 33 crash files, 19 now verify and 14 reach
verification but remain rejected. The prior timeout now verifies. Of the prior
29 verification rejections, 14 now verify and 15 remain rejected. All 821 prior
successes remain accepted, accounting for all 1,000 files.

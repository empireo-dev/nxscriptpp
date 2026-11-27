# Pycdcplus follow-up toward 300 failures

The starting set was the 700 direct pycdc failures from the preceding
8,387-file audit. The repair trials used already restored Python 2.7 bytecode
and compiled every candidate through the ordinary verifier.

| Fork commit | Repair |
| --- | --- |
| `956612f` | Recover constant-true while loops by identifying their actual final backedge, including loops nested in conditional suites. |
| `d59a476` | Recover compound tests when the first or last rejection jumps directly to the current iterator. |
| `cf363e8` | Close outstanding conditional suites at the iterator exhaustion or while cleanup boundary. |
| `b9a5e09` | Close an inner alternate before an enclosing branch separator that jumps to the loop head. |
| `4cc1a88` | Bound a nested loop-tail alternate by the end of its enclosing suite. |
| `6c9ab2b` | Close a backward guard before its enclosing suite's separator and keep the following explicit continue. |
| `8e49eba` | Recognize chained comparison cleanup while scanning a compound condition. |
| `5245588` | Offer a source layout that preserves the original Python 2.7 peephole setting when the line table has a 255-byte delta. |
| `7a5a060` | Unwind nested guards whose forward join is threaded past the current alternate to the same loop head. |
| `7d0032c` | Preserve a bare handler that follows a typed handler with a terminal return or raise. |
| `e806ba1` | Close empty alternates that jump directly to the enclosing branch join. |
| `4226f84` | Keep the success-only else suite when the handler rejoins the surrounding loop. |
| `4163ffa` | Offer a spelling with direct branches for negated compound tests. |
| `b265e7d` | Match successful tests that jump through or past the same empty true suite. |
| `b9dbc2f` | Offer optimizer-preserving source for unfolded integer expressions whose line metadata lacks the long delta. |
| `5e1e32a` | Keep explicit continue statements in conditional else and for-else suites. |
| `cde6739` | Check the separator opcode before inspecting its fixed-width operand. |

The verifier normalizes contiguous logical negations before a consuming
branch and the corresponding branch inversion for membership tests. An
interior jump entry prevents the rewrite. The worker tries the usual layout
first and considers alternatives only after pycdc identifies the relevant
pattern. The verifier still recompiles and checks every candidate.

An intermediate production audit recovered 327 of the previous 700 misses.
All 7,687 previously accepted inputs in that 8,387-file set continued to pass.
The final focused probe recovered 430 of the 700 misses. Most of the gains
came from reconstructing threaded loop and forward branch separators,
preserving optimizer mode, and keeping explicit continues. All 12 Linux
CTest suites passed. The standalone fork test runner retained the same 23
pre-existing fixture failures as the previous revision.

## Full corpus results

The audit checked the original input hashes and reused the verified restored
bytecode for all 47,438 scripts. It ran the full decompilation pipeline.

| Outcome | Previous full run | Current full run | Change |
| --- | ---: | ---: | ---: |
| Verified directly by pycdc | 46,703 | 47,169 | +466 |
| Failed pycdc | 735 | 269 | -466 |
| Verified through uncompyle6 | 472 | 137 | -335 |
| Total verified | 47,175 | 47,306 | +131 |
| Unresolved | 263 | 132 | -131 |

The direct verification rate was 99.43%. Pycdc recovered 431 of the
700 files from the preceding failure set. 131 previously unresolved
scripts now verify through the full pipeline. Every previous pycdc pass
stayed on the direct route, and every previously verified script still verifies.

The five-worker run took 9.4 minutes after preparation and peaked at
966 MiB of monitored group RSS. The stage watchdog recorded four timeouts,
all in uncompyle6 on files that were also unresolved in the previous run.

The [machine-readable comparison](comparison.json) records per-file changes
and aggregate statistics from both runs.

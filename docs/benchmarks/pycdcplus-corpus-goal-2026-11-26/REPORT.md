# Pycdcplus corpus survey, 2026-11-26

The failure-focused work began at pycdcplus revision `0161d6b` with 3,238 files
still failing the direct route. The regression set has 5,120 files, consisting
of 3,500 frozen successes and 1,620 recoveries from previous rounds. Both sets
use embedded CPython 2.7.3 and the native verifier with its existing rules.

| Fork commit | Repair |
| --- | --- |
| `a12e3e9` | Identify a conditional value at the start of an else suite by the stack effect of its first arm, including arithmetic and subscripts. |
| `74b2768` | Keep loop-tail alternatives within the iteration when the first arm jumps directly to FOR_ITER. Check the final backedge and POP_BLOCK. |
| `25baf6d` | Keep nested tests with a shared false target separate when their bytecode contains a closing transfer for each suite. Use original line boundaries to distinguish many of these from a Boolean expression. |
| `7b1d626` | Recover a disjunction whose true branch enters the body and whose false branch is threaded directly to the iterator head. |
| `aafd17e` | Preserve statement suites at an if/else join. Conditional-expression recovery needs two stack values and both branches must be expression-only in Python 2.7. |
| `ef54e69` | Preserve an explicit final None return after a preceding return. CPython omits an implicit return after a return in the same basic block. |
| `94fae02` | Model the real DUP_TOP stack effect for augmented attribute and slice stores. Extra simulated operands could corrupt subsequent branch reconstruction. |
| `0c4eecc` | Close an inner guard that targets the final backedge before handling the alternate of its enclosing for-loop guard. |
| `e5d3ad4` | Keep explicit continues at their source line and preserve nested if statements that finish before the surrounding else suite. |

The first targeted rerun with the first five fixes recovered 1,071 direct
successes and exposed 21 regressions. Subsequent fixes were checked against
the same input identities. The full survey starts from the original encrypted
inputs and records decrypt/deobfuscate preparation separately from pycdc and
uncompyle6 verification.

## Full-corpus results

Checked all 47,438 encrypted input identities against the previous full audit.
Pycdcplus moved from `74d4632` in that audit to
`e5d3ad4`. The verifier and uncompyle6 were unchanged.

| Outcome | Previous full | Current full | Change |
| --- | ---: | ---: | ---: |
| Verified directly by pycdc | 42,580 | 45,667 | +3,087 |
| Failed pycdc | 4,858 | 1,771 | -3,087 |
| Verified through uncompyle6 | 3,810 | 1,127 | -2,683 |
| Total verified | 46,390 | 46,794 | +404 |
| Unresolved | 1,048 | 644 | -404 |

Pycdc now verifies 96.27% of the corpus directly. Of the 3,238 files still
failing pycdc at the start of this round, 1,516 now verify through it. The fixed
5,120-file regression set retained 5,100 direct successes. Across the full
corpus, 27 previous direct successes now need uncompyle6, and two are
unresolved (`ae316149.enc` and `c63e63f8.enc`). The paired
[statistics](comparison.json) record every demotion and the route totals.

All 12 Linux CTest suites passed using the bundled archive, including 242
native pycdc round trips. The full audit recorded no pycdc process crashes.
The 2,000-file target was reached and the patching round ended there.

The audit used 5 workers, a 384 MiB address-space limit per
process, a 45-second stage watchdog and recycling after 32 jobs. Monitored
group RSS peaked at 862.7 MiB. Decompiler processing took 25.7
minutes. Resource-bound outcomes remain visible in the paired statistics.

Current outputs and failure manifests are under `build/audits/goal-2000/full`.
The prior run metadata, per-file results and manifests are archived under
`build/audits/goal-2000/previous-full-stats`.

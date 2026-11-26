# Pycdcplus target batch — 2026-11-26

Starting revision `37f4da6d8d18fb97c7d5baf2748c6052bc861822`.
Patched revision `0161d6b486124f9f13d573295776da1f9ffe11f2`.

The preceding survey regenerated 3,384 of 3,422 remaining pycdc failures and
identified twelve repairs. Issue 3 (forward jumps) and issue 7 (conditional
re-raises) shared the same handler boundary correction. Their reproductions
therefore share one commit. Each row has compile-and-verify fixtures.

The first corpus rerun exposed a worker abort for `e8ba796d` at
`END_FINALLY`. Commit `0161d6b` checks the exception stack snapshot before
restoring it. Missing parser state becomes a recoverable decompiler error.

| Survey target | Commit | Correction |
| ---: | --- | --- |
| 1 | `6ce473b` | Restore Python 2.7 global declarations in every statement scope. Track explicit global loads in name-based scopes and emit declarations after the docstring and future imports. |
| 5 | `085b946` | Keep the final None value in a conditional lambda. The final return is the false-arm value of a regular lambda. Generator lambdas still omit their implicit return. |
| 6 | `504802a` | Identify call results in conditional dictionary values. Verify the true arm leaves one operand after its call before using the value join to distinguish a dictionary value from elif. |
| 10 | `1fc8b48` | Follow chained comparisons through a conditional value join. Match the two transfers beyond comparison cleanup to the same outer alternate join. Keep the middle operand shared. |
| 9 | `c51c37b` | Recover mixed Boolean tests by matching their success and failure edges. Factor a bounded sequence of value-producing tests only when the two terminal destinations and every intermediate test edge are represented. Each predicate stays in evaluation order. |
| 12 | `9ce2a3b` | Use the iterator head as the failure exit of a mixed filter. Match intermediate successes within the filter while requiring every terminal rejection to reach the current iterator head. |
| 11 | `e3d2873` | Preserve an enclosing guard around a shared-exit assertion. Hold the enclosing conditional apart when the positive assertion tests skip a common AssertionError path and the closing jump belongs to the guard. |
| 2 | `f8a65e0` | Keep enclosing loops alive through threaded conditional closing jumps. Treat a threaded jump to a lexical guard join as a close of that guard. Keep the enclosing loop active until its POP_BLOCK. |
| 3, 7 | `3b22602` | Preserve handler boundaries when a forward jump closes a nested test. A forward jump closing an inner if cannot reset the enclosing handler end or pop the function body. This also keeps the statements after a conditional re-raise in the handler. |
| 8 | `2eb9ecb` | Keep a finally protection frame across consecutive inner handlers. When the inner exception flow joins before the protected body ends, retain the enclosing finally scope and attach the completed inner try within it. |
| 4 | `2183ff8` | Keep threaded decision-tree alternates under their enclosing guards. Match the alternate entry and shared jump destination to its enclosing suite before closing inner tests or consuming a jump after a return. |

The regression pool includes the 3,500 fixed known-good inputs and 1,436
recoveries from earlier batches. The audit runs the pycdc backend through
nxscriptpp with embedded CPython 2.7.3 and the existing native verifier.


## Targeted results

| Outcome | Files |
| --- | ---: |
| Previous pycdc failures rerun | 3,422 |
| Newly verified by pycdc | 184 (5.38%) |
| Of those, previously verified through uncompyle6 | 161 |
| Of those, previously unresolved | 23 |
| Still rejected by pycdc | 3,238 |
| Known-good inputs still verified by pycdc | 4,936 of 4,936 |

The failure pool recorded 29 compilation errors, six tool errors, seven
memory limits, and zero process crashes. Its previous run had 72 compilation
errors and 40 tool errors. The first patched run exposed the abort described
above. In a separate pipeline test, `e8ba796d` used uncompyle6 and verified
with the worker still running.

All twelve Linux CTest suites passed. The pycdc regression suite verifies
229 round trips, including the 30 new cases. The audit was targeted to the
previous failure pool and the regression set. See the
[paired statistics](comparison.json) for the counts.

Of the 893 previously unresolved files in this round, 870 still fail pycdc.
Their manifest is `build/audits/target-batch/remaining-prior-unresolved.json`.

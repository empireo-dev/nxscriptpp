# Pycdcplus source review

This round started from the interpreter and AST code in `74a276b`. Small
programs compiled with Python 2.7.3 reproduced the failure paths before
patching. Each repair has a separate fork commit and a permanent round-trip
fixture in `tests/pycdc_test.cpp`.

| Fork commit | Repair |
| --- | --- |
| `736141e` | Send all four legacy slice store opcodes through chained assignment handling. Preserve the target order and evaluate the right-hand side once. |
| `620d21b` | Group comparisons and other tests in `exec`'s statement expression so membership operators cannot be interpreted as namespace separators. |
| `609ca0a` | Recognize comparison cleanup only when `ROT_TWO` is followed by `POP_TOP`. Redirected print uses `ROT_TWO` followed by `PRINT_ITEM_TO`, so a logical expression can legitimately join there. |
| `9fd884b` | Keep a yield expression on the stack when its resumed value and the short-circuit result share a discard instruction. |
| `719f913` | Continue predicate lookahead when an apparent failure edge can instead be the shared success destination after a final test. |
| `3d5b384` | Preserve a conditional value between `SETUP_LOOP` and the iterator setup or while predicate that consumes it. |
| `825b810` | Use the iterator exhaustion edge to distinguish an inline list comprehension from the enclosing statement loop. |
| `507c0e5` | Reconstruct the right-hand conditional expression when CPython inlines a return within a value-producing short circuit. |
| `eec9262` | Track the stack effects of containers, slices and expanded calls in branch lookahead. |
| `5e06a71` | Keep a logical test of a ternary's false value in that arm when the compiler threads its branch to the ternary test's own destination. |

The fixtures cover both parser decisions and operand evaluation order, with
the recompiled output checked by the existing verifier. The source review
also exercised a generated matrix of 550 fixtures across Boolean expressions,
ternaries, loop headers and exception scopes. The number rejected by the native
verifier went from 71 to 10, with every previous pass retained. All 12 Linux
CTest suites passed. The
fork's upstream token fixture runner produced identical before and after
logs, including its 23 existing failures. The remaining synthetic failures include
nested ternaries that share return or loop exits, and conditional expressions
in assert tests.

## Corpus check

The targeted audit uses the decrypted bytecode from the last full unpack.
It includes every input pycdc previously failed and 7,652 previous pycdc
successes, including the fixed regression sample where the full baseline
had accepted it. The unmatched files already had a pipeline result in the
baseline, so the new run uses the pycdc route and its verifier.

| Input group | Scripts | Verified directly in this round |
| --- | ---: | ---: |
| Previously missed by pycdc | 735 | 35 |
| Previously accepted by pycdc | 7,652 | 7,652 |

Of the 35 recoveries, 31 previously needed uncompyle6 and four had been
unresolved. Within the previous failure set, 700 still failed pycdc. Two
of those hit the 45-second stage limit and seven hit the per-process memory
limit. The run used two workers and peaked at 518 MiB of monitored group
RSS. It took 152 seconds after preparation.

These results are from a targeted run against the previous full audit.
The [machine-readable comparison](comparison.json) retains file-level
recoveries and the audit counts.

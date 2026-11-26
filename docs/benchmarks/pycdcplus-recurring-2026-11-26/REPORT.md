# Recurring pycdcplus failures — 2026-11-26

Starting revision `849c8fa189881d62d310c9d971164f9822e648f3`.
Patched revision `37f4da6d8d18fb97c7d5baf2748c6052bc861822`.

The survey grouped all 4,288 remaining pycdc failures by audit outcome and
verification reason. It regenerated 867 candidate outputs, up from 653 in the
previous round. The selection includes the tool, compilation and resource
failures plus samples across verifier outcomes, file sizes, and previous
fallback results. The syntax and bytecode grouping used a 256 KiB cap per
candidate. 852 sampled outputs fit that cap, and 377 yielded
function-level bytecode comparisons.

Branch boundaries were the most recurrent signal. A forward absolute jump
differed from a relative forward jump in 104 sampled files with compilable
candidates. Other examples lost an alternate after a nested return, discarded
an exception handler, or printed a leading condition in a loop else as an
`elif`. These comparison signatures can share a cause. Each patch below
passed reduced compile-and-verify cases.

| # | Commit | Fix | Failure pattern |
| ---: | --- | --- | --- |
| 1 | `5cbb2b9` | Reconstruct optimized simultaneous assignments from rotations | ROT_TWO and ROT_THREE/ROT_TWO followed by parallel stores keep all right-hand values evaluated before changing any target. |
| 2 | `3ca42e2` | Keep outer alternate edges following an inner return | An unconditional jump after an inner return can delimit the enclosing if/else. Keep it when its fallthrough is exactly the outer alternate entry. |
| 3 | `451fed5` | Open a guarded try handler after its threaded absolute exit | A normal exit can be a forward absolute jump to an enclosing conditional join. Its fallthrough offset still starts the exception handlers. |
| 4 | `b3497c4` | Keep nested conditional expressions inside the false arm | An alternate that inherits a completed true-arm value is part of an expression. Do not collapse its first nested test into a statement elif. |
| 5 | `7a7bf4f` | Keep a leading if inside a loop or exception else suite | Only else blocks belonging to a completed if or elif may be turned into elif. Loop and exception alternates have separate regions. |
| 6 | `be848e1` | Use separate entry and join offsets for try else | Use the normal try exit to locate the else entry and the final handler jump to locate the else join, including an empty handler. |
| 7 | `58a189c` | Keep the try-else join after a conditional handler return | The jump after a return inside an exception clause can be the enclosing handler join. Preserve it for try/else reconstruction. |
| 8 | `1944b61` | Keep short-circuit call arguments in the else suite | Confirm the branch ends in a value-producing jump when the test has a callable or earlier argument below it. |
| 9 | `56677c3` | Accumulate conjunctions on the right side of a comprehension disjunction | An early true edge can skip multiple successive false-to-loop tests. Retain those tests as one conjunction until the common success offset. |
| 10 | `af001f2` | Keep short-circuit result expressions out of comprehension filters | A conditional edge followed by JUMP_IF_TRUE_OR_POP or JUMP_IF_FALSE_OR_POP can compute the element value. Recognize its value join before handling iterator filters. |
| 11 | `77f9418` | Recover mixed short-circuit filter branches with a shared success edge | Retain forward false edges that skip one conjunction to the next alternative, and keep later true edges under the conjunction that guards them. |
| 12 | `37f4da6` | Close a shared conditional join over a redundant forward jump | A redundant zero-distance jump can be mistaken for an alternate. At a while join, preserve distinct nested closing jumps when the bytecode proves both are present. |

## Verification

The twelve Linux CTest suites passed, including 199 pycdc round trips with
35 new cases. The first draft rejected 49 previously accepted inputs in the
expanded regression set. Narrowing the rules for argument expressions and
shared conditional joins restored all 4,070 direct passes. The set includes
the fixed 3,500 good files and all 570 recoveries from the preceding batch.

| Targeted rerun outcome | Files |
| --- | ---: |
| Previously failed pycdc | 4,288 |
| Now directly verified | 703 (16.39%) |
| Of those, previously verified through uncompyle6 | 625 |
| Of those, previously unresolved | 78 |
| Still rejected by pycdc | 3,585 |

The run had eight resource-limited cases and zero pycdc process crashes.
The previous run recorded one pycdc crash. These results update the targeted
failure pool. The [paired statistics](comparison.json) contain the
per-backend outcomes and regression counts. The 927 previously unresolved
files that still fail pycdc are listed in
`build/audits/recurring/prior-unresolved-still-rejected.json`.

## Verifier follow-up

A trial compared identical pycdc candidate source under both verifiers for
2,845 remaining structural rejections. Matching acyclic jump chains while
retaining instruction order, explicit targets and fallthrough accepted 163
additional files. The integrated audit on the same 4,288 inputs confirmed
the exact same 163 file identities and kept all 703 decompiler recoveries.
Of the additional files, 129 had previously needed uncompyle6 and 34 had
been unresolved.

The combined targeted rerun gained 866 direct passes (20.20% of the previous
failure pool). The fixed regression set retained 4,070 of 4,070 direct passes.
All twelve Linux CTest suites passed, including negative tests for changed
block targets and changed generator resumption. See the
[paired verifier statistics](comparison-verifier.json).

Of the original 1,005 previously unresolved inputs in this round, 893 still
fail pycdc. Their manifest is
`build/audits/recurring/prior-unresolved-after-verifier.json`.

## Open patterns

- The decision-tree files still contain multiple short terminal branches
  threaded through the same forward jump. Some require control-flow
  reconstruction across several nested alternates.
- Mixed filters with multiple independent success targets remain outside the
  comprehension patterns covered in this series.
- The former crash input `c5aaa309` reaches verification with the shared-join
  repair. It still has an implicit loop, exception or generator flow mismatch.

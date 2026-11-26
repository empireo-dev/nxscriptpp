# Twelve pycdcplus failure-pattern repairs — 2026-11-26

Starting revision `74d4632e9503f2a925a3391a5fc7194d973a8150`.
Patched revision `849c8fa189881d62d310c9d971164f9822e648f3`.

The preceding full corpus audit had 4,858 pycdc failures. The investigation
grouped them by audit outcome and final verifier reason, examined verified
fallback source for recurring structures, and regenerated 653 pycdc candidates
for a sample across the groups and file sizes. A source pattern was a lead.
A fix required a reduced case that failed compile-and-verify before the change
and passed afterward.

The same broad verifier messages covered multiple decompiler bugs. For example,
an exception handler could acquire a spurious continue when its bytecode
jumped straight to the loop header. A short-circuit expression could change
which condition ran because pycdc assembled its operands at the wrong join.

| # | Commit | Repair | Original failure |
| ---: | --- | --- | --- |
| 1 | `3d9b5ff` | Finish short-circuit values within their conditional expression arms | Frames inside the true or false arm resolve before the surrounding ternary. Frames from outside the branch resolve after it. |
| 2 | `756c38e` | Keep conditional blocks open until the jump following raise | Closing the branch at RAISE moved its following jump to the enclosing frame. Let the normal Python 2.7 edge close conditional branches. |
| 3 | `9eb888f` | Restore tuple parameters from Python 2.7 function prologues | Map the hidden positional slot to the parameter target tree and omit its compiler-emitted argument unpack from the body. |
| 4 | `306c85c` | Close completed ternary values before the following branch tests them | A completed value-producing else frame must join before a subsequent conditional opcode uses the result. |
| 5 | `fcde87b` | Keep negation applied to the full Boolean condition | Branch polarity negates the whole test. Printing not before an ungrouped Boolean expression negated only its first operand. |
| 6 | `09e532c` | Distinguish implicit package bindings from dotted import aliases | IMPORT_NAME without LOAD_ATTR stores the top-level package. Explicit imports of the dotted module have LOAD_ATTR steps and can bind the same name. |
| 7 | `a3e2fac` | Treat loop backedges that follow try cleanup as normal exits | Python 2.7 threads the normal and handled paths directly to the loop header. They still close the try/except before the next iteration. |
| 8 | `8bd4b76` | Retain sibling and bare handlers on a shared loop backedge | Keep the exception container open until every handler reaching the loop header has been attached. |
| 9 | `5887b63` | Recover terminal conditional expressions with short-circuit true arms | The compiler ends the true arm with a return while its short-circuit edge reaches the final return. Keep both arms in the value instead of publishing the right operand as an early return. |
| 10 | `f135043` | Close nested loop guards at their shared false branch target | Treat forward jumps to the guard join as exits without an else arm. After a nested loop closes, a backward false edge is not a lexical end for its enclosing guard. |
| 11 | `2123277` | Keep gates whose false edge reaches a compound assertion failure | Keep an empty outer condition with a verified edge to the assertion body as part of the assertion predicate. |
| 12 | `849c8fa` | Finish the inner ternary before the outer true arm jumps | Python 2.7 threads the inner true edge directly to the outer join. Keep the two inner operands together when the inner false arm reaches the outer jump. |

## Verification

All twelve Linux CTest suites passed, including 164 pycdc round trips with
33 new reduced cases. The fixed 3,500-file set retained all 3,500 direct passes.

Pycdc verified 570 of its 4,858 previous failures (11.73%) on the targeted
rerun. Of those, 527 previously required uncompyle6 and 43 had been unresolved.
The four former direct passes that moved to fallback in the previous series all
verify directly again. One process crash remained in the failure-pool rerun,
and eight cases hit its per-process memory limit.

The most recent measured full-corpus rate remains 89.76% at the starting
revision. The paired recovery counts for this revision are in
[comparison.json](comparison.json). The 1,005 files from the previous
unresolved set that still failed pycdc are listed in
`build/audits/patterns/prior-unresolved-still-rejected.json`.

## Deferred

- Some try/except/else shapes with explicit continue still fail. The fixes cover
  direct loop backedges after a try and its handlers.
- An assertion nested inside a separate outer if can share the same success
  edge and still needs the two source regions reconstructed separately.
- Some generator-comprehension filter graphs still need control-flow analysis.
- Several modules still fail verification after the reduced reconstruction
  error has been repaired. Recheck their first differing function when
  investigating the remaining failure set.

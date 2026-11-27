# pycdcplus follow-up for the 16 remaining fallback cases

The [preceding audit](../pycdcplus-fallback-comparison-2026-11-27/REPORT.md)
left 45 direct pycdc failures. Of those, 16 had verified with uncompyle6
and 29 had failed both decompilers.

## Repairs

| Fork commit | Change |
| --- | --- |
| `e613189` | Keep large maps inline when the original code scope had an address gap. That reproduces the child's optimizer mode without affecting its enclosing scopes through blank lines. |
| `eb4d65a` | Wrap long nested tuples when the original code scope had no address gap, preventing the rendered tuple from changing the compiler's optimization behavior. |
| `76b0f79` | Avoid duplicate blank lines before declarations. In `AutoRunScene`, the extra lines pushed a module-level line-table delta past the optimizer's limit. |
| `6df8e6a` | Finish an inner try/else when it shares the outer handler's exit. |
| `c9a5f71` | Match jumps from an inner guard and its containing exception handler by following the forward targets to their common destination. |
| `d0426f6` | Place a shared `continue` after both arms when a preceding arm jumps straight to it. |
| `67e78b4` | Keep a nested alternate whose exit shares the enclosing guard's join. |
| `d3efad3` | Close a nested try/else before the separator belonging to the enclosing alternate. |
| `401eab7` | Preserve the else suite reached only after a successful try when the handler and conditional branches use different aliases of a loop backedge. |
| `4dd8b24` | Keep the guard separator after a returning try/else, including when a zero-distance jump sits between the inner and outer joins. |
| `1a5bac0` | Read a ternary operand inside a compound Boolean test without treating the ternary's internal test as a separate statement condition. |

Four of the fallback cases depended on Python 2.7's peephole optimizer.
The compiler skips its peephole pass when a source-line or bytecode-address
delta in its line table reaches 255. Splitting a large dictionary had erased
an original address gap in two scripts. Rendering a tuple on one line had
introduced an extra address gap in another, and blank lines in a large class
had introduced a line gap in the enclosing module. In each case, adjusting
only the generated layout made the complete module verify.

## Focused worker audit

| Outcome in the preceding pipeline run | Files | Now verified by pycdc | Still rejected by pycdc |
| --- | ---: | ---: | ---: |
| Verified by uncompyle6 | 16 | 13 | 3 |
| Rejected by both decompilers | 29 | 4 | 25 |
| Total | 45 | 17 | 28 |

The worker audit tested pycdc on the cached inputs. The fallback
classifications come from the preceding pipeline audit. All 12 project
tests and all 7,862 previously passing scripts in the regression sample
passed. [Worker audit summary](summary.json)

## Remaining fallback cases

| Script | Observed in the latest default pycdc output |
| --- | --- |
| `ui/fight_club/FightClubRankTemplate.pyc` | `init_pnl_title` sends several branches past the shared title update. Replacing the rank-selection and button-visibility block with the verified form made the full module verify. |
| `lib/pyqrcode/png.pyc` | The last `tostring` definition is unconditional in the candidate. Moving it under the outer try/else exposed another mismatch in `tostring`. `Reader.asRGBA` also has a conditional join discrepancy. |
| `lib/sre_parse.pyc` | At least three scopes still differ. In `_parse_sub`, moving the code after the original loop exit out of the loop made that function verify. The other parser scopes still have threaded-exit differences. |

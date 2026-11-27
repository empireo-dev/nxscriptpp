# Definite verification rejections

The [previous audit](../pycdcplus-last-fallback-2026-11-27/REPORT.md)
left 23 unresolved modules. Nine had a definite verifier mismatch in at least
one candidate from either backend. This pass traced the nine mismatches to
specific code objects, reconstructed the affected source, and verified the
complete modules through the pycdc path.

| Script | Cause and repair |
| --- | --- |
| `patch/patch_utils.pyc`, `comm/helpers.pyc` | Recompiling literal shifts such as `1 << 20` replaced the original shift with a constant. The alternate renderer keeps those operations in the recompiled code. |
| `module/card_introduce/Card_1169.pyc`, `module/card_introduce/Card_2001.pyc` | Recompiling a literal format string with an integer operand folded the `%` operation. The alternate renderer preserves the formatting operation. |
| `module/house_cup/HouseCupUtil.pyc` | A literal power folded into a constant during recompilation. The same renderer preserves the power operation. |
| `combat_logic/unit/special/Unit_11444.pyc` | Recompiling a parallel assignment of integer literals produced a folded tuple and an unpack. Holding one element across a local branch join restored the original stack rotation. |
| `ui/comm_panel/MainInterfacePanel.pyc` | After a return, pycdc moved the rest of the inner suite out of its guard and made the outer cleanup arm unconditional. The parser now keeps the dead inner suite under its guard when both closing jumps lead to the outer join. |
| `ui/social/PartyHallPanel.pyc` | The predicate's failure target and the enclosing arm's separator both returned to the same loop head. Pycdc split the predicate and discarded the wildcard check. The parser now follows those loop-tail jumps before grouping the predicate. |
| `module/UiUtil.pyc` | Uncompyle6's source recompiled with extra loop jumps and an extra constant in `_init_locallize`. Pycdc had separate problems in this module. It emitted lone surrogate code units directly as source bytes in two regular expressions, and its alternate renderer distributed an explicit negation in `switch_lag_panel`. Pycdc now escapes the surrogates and can simplify the paired negations while retaining the explicit one. |

## Fork commits

| Commit | Change |
| --- | --- |
| `af6c4d8` | Offer a local layout that preserves literal operations and stack rotations. |
| `900ab82` | Keep a dead inner suite until its enclosing guard separator. |
| `2f6642b` | Follow loop-tail aliases in nested compound tests. |
| `38d73c9` | Escape lone Unicode surrogates in generated source. |
| `f144bb4` | Preserve explicit negations beside collapsed name tests. |

For the six literal cases, the alternate wraps one integer operand as
`(value if 1 else value)`. Python 2.7 removes the constant test but retains
enough control flow to keep the original operation or rotation. The ordinary
rendering remains the first candidate. Every candidate compiles and goes
through the existing verifier before it can be accepted.

## Validation

The worker pipeline reran all 23 outstanding scripts. Pycdc verified all
nine targeted scripts and one previously inconclusive module, `lib/zipfile.pyc`.
That module needed the literal layout for `ZipExtFile.MAX_N = 1 << 30`.
Two of the ten recovered modules verified at tier 2 and eight at tier 3.

Among the 13 scripts still unresolved, 12 remained inconclusive with both
backends. One was inconclusive with pycdc and hit an uncompyle6 parse error.
The verifier reported zero definite mismatches on the remaining scripts.
All 7,884 previously passing scripts in the regression sample and all 12
project tests passed. [Worker audit summary](summary.json)

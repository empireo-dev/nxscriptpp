# Inconclusive verification cases

The [preceding audit](../pycdcplus-definite-2026-11-27/REPORT.md) left 13
unresolved scripts. Both backends produced inconclusive verifier results
for 12. The remaining script, `module/ugc/UgcManager.pyc`, hit an
uncompyle6 parse error after pycdc returned an inconclusive candidate.

## Pycdcplus repairs

| Fork commit | Change and affected scripts |
| --- | --- |
| `b510a39` | Read enough terms to reconstruct the validation predicate in `encodings.py` and `encodings/__init__.py`, with a bounded factoring search. Recognize when one term reaches the `continue` body directly in `BattleEngineRushForest.pyc`. |
| `da2ddf7` | Follow exhausted inner loops through a shared jump to the enclosing loop head. Use the exit separator to keep subsequent `elif` arms inside the same branch chain in `SceneWeatherComponent.pyc`. |
| `479da80` | Retain `try/else` when an empty loop alternate aliases the handler exit in `os.py`. Close an inner conditional or alternate before processing the enclosing `else` or `elif` in `httplib.py` and `ntpath.py`. |
| `f75493c` | Retain the unreachable statements after the handler return in `ShareManager.pyc`, up to the jump that ends the handler. |
| `f1f8d2a` | Simplify outer negations on boolean results while retaining the negation that consumes a value in `DragonEggBattlePanel2.pyc`. The original value can be tested twice on a short-circuit path. |
| `65217b9` | Wrap long default parameter lists and tuple displays in generated Python 2.7 source. This avoids introducing a 255-byte line-table offset that disables the compiler's peephole pass in `openpyxl/pivot/table.pyc` and `SidePopTeamInvitePanel.pyc`. |

## Verifier changes

- Normalize consecutive `BUILD_TUPLE 2` and `UNPACK_SEQUENCE 2` to
  `ROT_TWO` when no jump enters the unpack. This matches the live parallel
  assignment in `TestSceneSfx.pyc`. The existing graph comparison handles
  that function's unreachable tail.
- Fold a taken short-circuit edge across a consuming branch when `UNARY_NOT`
  proves that the retained value is a builtin boolean. Preserve the path
  that can test a Python object again. The regression tests cover both
  cases and check that swapping the assignment destinations still fails.

## Validation

The worker pipeline reran all 13 outstanding scripts. Pycdc verified all
12 targeted scripts. Three matched at tier 1, seven at tier 2 and two at
tier 3. `UgcManager.pyc` remained inconclusive with pycdc and hit the same
uncompyle6 parse error. [Worker audit summary](summary.json)

The generated `can_invite` and `real_reward_panel` functions also matched
the original truth-test counts and decisions when tested with an object
whose truth value changes between calls. All 7,894 previously passing
scripts in the regression sample and all 12 project tests passed.

The [final input repair](../ugc-manager-recovery-2026-11-27/REPORT.md)
covers `UgcManager.pyc` and the replay of all 13 outstanding scripts.

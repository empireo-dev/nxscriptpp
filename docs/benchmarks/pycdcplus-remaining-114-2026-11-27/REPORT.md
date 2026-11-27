# pycdcplus follow-up for the 114 misses

This round started with the 114 pycdc misses from the
[47,438-script audit](../pycdcplus-goal-zero-2026-11-27/REPORT.md).
Each candidate was compiled by Python 2.7.3
and checked against the original bytecode.

## Repairs

| Fork commit | Control-flow reconstruction |
| --- | --- |
| `8789e03` | Preserve a conditional alternate after a nested try/else when the handler exits through an unconditional jump. This fixes `lib/pydoc.pyc`. |
| `192f755` | Close an inner loop guard before the separator of its enclosing branch, including when that separator jumps over a nonempty alternate. |
| `777e137` | Follow the disjunction at the start of an else suite to its actual false target before deciding whether to collapse the suite into an elif. |
| `4c86ef8` | Preserve the jump after a terminal return when that jump bounds the live alternate. Together with the loop guard repair, this fixes `patch/ResourcePatcher.pyc`. |
| `ead9499` | Preserve the surrounding else when its first nested guard raises and the false path continues inside the else. |
| `4e0825f` | Keep an inner guard and its enclosing branch separate when both transfers go back to the same loop through different jump targets. |
| `73d6f5f` | Close a guard before its exception handler's threaded exit, so a jump around the try's else does not produce an extra handler. |

## Validation

| Outcome among the 114 scripts | Previous audit | Focused rerun |
| --- | ---: | ---: |
| Verified with pycdc | 0 | 31 |
| Verified with uncompyle6 | 59 | 44 |
| Unresolved | 55 | 39 |

Sixteen of the recovered scripts previously failed both decompilers. The
83 remaining pycdc misses produced verification rejections. The worker
audit recorded zero crashes, timeouts, or preparation failures.
[Audit summary](summary.json)

All 12 project tests passed. The regression sample retained all 7,793
previous pycdc passes, including files that had depended on an alternate
candidate layout. The full-corpus audit remains the baseline for this
focused rerun.

## Remaining investigation

The two `fix_camera_in_model` variants still misplace statements after a
branch whose false edge is threaded to the loop backedge. The random module
has distinct unconditional-loop issues. In `normalvariate`, an inner guard
with `break` keeps the final expression inside the loop. Correcting that
scope in isolation exposes separate loop reconstruction problems in
`gammavariate` and `vonmisesvariate`.

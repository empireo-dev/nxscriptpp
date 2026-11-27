# The last three uncompyle6 fallback cases

The [preceding audit](../pycdcplus-sixteen-fallback-2026-11-27/REPORT.md)
left 28 pycdc misses. The latest pipeline results for those files showed
three verified uncompyle6 outputs. This batch targeted those three scripts.

| Script | What pycdc got wrong | Verified reconstruction |
| --- | --- | --- |
| `ui/fight_club/FightClubRankTemplate.pyc` | A compound predicate targeted an alias of the enclosing branch exit. Pycdc treated it as an unrelated target and placed the shared title update under the wrong conditional. | Follow the target through the forward jump to the enclosing join before deciding how to group the predicate. |
| `lib/pyqrcode/png.pyc` | An outer exception handler skipped completion of the inner try/else and leaked one `tostring` definition outside its else. In `Reader.asRGBA`, a leading assertion became an elif and left the last conversion function outside its alternate. | Close the inner try/else before interpreting the outer handler exit, and keep the assertion and conversion function inside the else suite. |
| `lib/sre_parse.pyc` | A final alternate left constant-true loops open. Some exits were threaded through an outer loop, and a shared `continue` stayed inside one arm. | Recognize the actual backedge and enclosing separator and place the shared continue after both arms. The module then verifies using the existing layout that preserves Python 2.7's original peephole-optimizer behavior. |

## Repairs

| Fork commit | Change |
| --- | --- |
| `99509ed` | Attach a completed inner try/else before the outer handler exit. |
| `6d35a63` | Recognize aliases of the outer exit in compound tests. |
| `fd3ac23` | Close a constant-true loop after its final alternate. |
| `e704ac3` | Keep a leading assertion inside its enclosing else suite. |
| `a0f5623` | End a constant loop before a separator threaded to an outer loop. |
| `62c9aca` | Keep an explicit continue before a shared elif separator. |
| `09058d8` | Lift a shared continue when the true arm already jumps to the loop head. |


## Validation

The bundled worker reran all 28 previous misses through the pipeline.
Pycdc verified the three target scripts and two other previously unresolved
scripts, `CellEditorPanel.pyc` and `lib/dns/zone.pyc`. All five passed at
verification tier 2. The remaining 23 failed both backends in this run.
Uncompyle6 produced source rejected by the verifier for 22 of those and
reported a parse error for one.

All 7,879 scripts in the regression sample and all 12 project tests passed.
[Worker audit summary](summary.json)

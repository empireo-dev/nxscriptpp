# pycdcplus fixes from the uncompyle6 comparison

This batch followed the [audit of 114 pycdc misses](../pycdcplus-remaining-114-2026-11-27/REPORT.md).
That run left 83 direct pycdc failures. Uncompyle6 passed 44 of them and both
decompilers failed the other 39.

## Repairs

| Fork commit | Change |
| --- | --- |
| `b749f4a` | Recognize computed subscript targets when recovering simultaneous assignments from stack rotations. |
| `33ee12a` | Render a discarded constant `None` when the bytecode explicitly loads and pops it. |
| `e2d077c` | Retain a protected `continue` at the end of a try suite. |
| `0582acf` | Combine the value tests that share a join before attaching their short-circuit guard. |
| `11b08b6` | Use the original private function name when the compiler can reproduce its mangled binding in the enclosing class. |
| `84ba5a2` | Retain a dead `break` inside the returning guard that owns it. |
| `b6f424c` | Finish a guard before the final backedge of a constant-true loop. |
| `f33f591` | Recognize conditional exits that share the backedge of a constant-true loop. |
| `d364083` | Finish nested suites in an exception handler before interpreting the handler's jump around try/else. |
| `a8d5d94` | Resolve loop backedge aliases under enclosing statement guards. |
| `56216a4` | Retain an empty `elif` whose true path reaches the loop backedge and whose false path reaches the next alternate. |
| `21f500d` | Recover a compound Boolean test whose false exit reaches the separator of an enclosing branch. |
| `04d3a3e` | Close a try/else inside a guard when the else terminates with a return. |
| `86cfa4e` | Complete inner else suites before a shared `POP_BLOCK` opens an outer finally. |

## Focused results

| Previous outcome | Files tested | Now verified by pycdc | Still rejected by pycdc |
| --- | ---: | ---: | ---: |
| Verified by uncompyle6 | 44 | 28 | 16 |
| Rejected by both decompilers | 39 | 10 | 29 |
| Total | 83 | 38 | 45 |

The eight modules recovered by manually editing source during the comparison
all pass with pycdc's emitted source. The loop-boundary repairs also recover
all three affected functions in `random.pyc`. Both JSON-RPC manager variants
pass after the exception repairs, including the variant with an outer
`finally`.


All 7,824 previously passing scripts in the regression sample verified,
including all 31 recoveries from the preceding batch. The bundled build passed
all 12 project tests. The focused worker audit used pycdc and the verifier on
the cached inputs. The uncompyle6 classification in the table comes from the
preceding pipeline audit. [Worker audit summary](summary.json)

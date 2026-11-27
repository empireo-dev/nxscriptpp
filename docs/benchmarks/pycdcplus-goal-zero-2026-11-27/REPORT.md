# pycdcplus follow-up for the 269 failures

This pass started with the 269 direct pycdc misses in the
[previous 47,438-script audit](../pycdcplus-goal-300-2026-11-27/REPORT.md).

## Repairs

| Commit | Change |
| --- | --- |
| `d7e2aa8` | Keep unreachable source in a returning branch until its delimiter. |
| `2d01141` | Distribute nested negations in consuming Boolean tests. |
| `a97b66f` | Keep a typed handler mismatch edge into a bare clause. |
| `55ca6e1` | Close shared try joins at END_FINALLY without inventing another handler. |
| `a24aa17` | Unwind source-only suites before a protected block enters finally. |
| `54eb503` | Consume WITH_CLEANUP and its END_FINALLY as a single region. |
| `ba4ed37` | Retain typed exception boundaries and dead statements inside handlers. |
| `cbc7e6c` | Allow an embedding decompiler to choose a layout for one code scope. |
| `3cce1e9` | Track the handler mismatch edge separately from the normal try join. |
| `b72b4b9` | Recover explicit continues routed through a forward loop alias. |
| `4b89fa8` | Skip unreachable jump padding after a conditional continue. |
| `78d4548` | Recognize absolute jumps that skip a try-else suite. |
| `6a68f1d` | Close statement suites before POP_BLOCK leaves a protected try. |
| `b50cde3` | Keep subsequent handlers after the unreachable exit of a raise. |
| `c6fb57a` | Keep a source-line continue in its enclosing loop guard. |
| `0bc8cf0` | Check threaded suite destinations before recovering their ownership. |
| `fc0d600` | Retain closure cells left behind by optimized-away code. |
| `8df4c27` | Offer multiline call arguments to retain Python 2.7 optimizer behavior. |
| `5814e5e` | Keep unreachable statements inside a returning else suite. |
| `dee1cac` | Preserve unfolded float arithmetic and integer string formatting. |
| `0a30874` | Offer explicit continues for threaded conditional exits. |
| `4356601` | Pass the enclosing guard its separator after a completed try-else. |
| `9186116` | Keep guarded jump padding as a verified alternate layout. |
| `95406ed` | Recover loop continues and jump padding inside exception handlers. |


The native verifier recognizes Python 2.7's constant-list folding when the
list is consumed immediately by `in` or `not in`. Its other uses must
still build a list. An ordered parent with identical metadata can pass
using a normalized child comparison when the parent has no closure
captures to recheck. These two changes let the largest generated
activity tables pass without normalizing their entire bytecode streams.

The worker first tries whole-module layouts. If those fail, it can reuse
a different layout for the specific function where comparison failed.
Every candidate is recompiled and the complete module must pass the
same native verification.

## Original input anomaly

Both the original Python tool and nxscriptpp restore the same
instructions for `5ab35ef7.enc`. In `read_audio_base64`, the branch at
offset 18 reaches offset 39 with one stack value. The other path
evaluates a conversion and reaches offset 39 with two values. The
zero-distance jump at restored offset 36 is present in the encoded stream. A
faithful ordinary Python reconstruction of this join remains
unresolved.

## Optimizer interaction across scopes

In `8204117f.enc`, the original `format_size` retains integer shifts that
Python 2.7.3 normally folds. The source line gap that preserves those
instructions also disables peephole optimization in the enclosing module.
That changes the module's `None` loads from constants to name lookups and
the verifier rejects the candidate.

## Corpus results

| Outcome | Prior audit | First checkpoint | Final census |
| --- | ---: | ---: | ---: |
| Verified directly by pycdc | 47,169 | 47,282 | 47,324 |
| Pycdc misses | 269 | 156 | 114 |
| Verified through uncompyle6 | 137 | 77 | 59 |
| Unresolved by both | 132 | 79 | 55 |

Pycdc recovered 155 of the original 269 misses and retained every prior
direct pass. The full pipeline also retained every prior verified file
and verified 77 more.

The second full run used fork revision `9186116`. The final replay tested 231 scripts that needed an alternate or failed pycdc. The two late changes affect alternate candidates. The default render and first-candidate verification path stayed the same. The final census uses the affected replay results for those inputs.

The two full runs and the affected replay disabled both memory caps. The final Linux build passed all 12 CTest suites.

The [machine-readable comparison](comparison.json) records the counts, route changes and remaining input names.

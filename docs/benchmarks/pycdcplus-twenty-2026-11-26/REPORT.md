# Twenty pycdcplus repairs — 2026-11-26

The comparison starts from `3142d278cdeed4f94394076912cd3fa060b25090`.
nxscriptpp bundles `74d4632e9503f2a925a3391a5fc7194d973a8150`. The native
verifier and the uncompyle6 fallback are unchanged.

The first ten repairs came from failed modules and reduced cases from the
existing 47,438-file audit. The remaining ten came from inspecting pycdcplus's
bytecode dispatcher, source printer, and ownership code. uncompyle6's Python 2.7
parser distinguishes chained comparisons, loop-else suites, and compiler-emitted
assertion shapes. Those distinctions helped identify what information pycdcplus
needed to preserve.

| # | Commit | Repair | Original failure |
| ---: | --- | --- | --- |
| 1 | `f0a8608` | Bind caught exception values in Python 2.7 handler headers | The exception value became a body assignment from None. Examples include `a7e1a445` and `df210889`. |
| 2 | `b1f1737` | Preserve enclosing targets across nested unpack instructions | Starting a nested unpack replaced the enclosing target list. Examples include `f006300a` and `a0915c1a`. |
| 3 | `52d127a` | Render terminal branches in Python 2.7 lambdas as expressions | A conditional lambda printed statement branches where a single expression belongs. Example `c391e312`. |
| 4 | `f07b59c` | Distinguish ternary values from comprehension filters | A value conditional inside a comprehension was consumed as a filter. Reduced from `dc84ce87`. |
| 5 | `4090f5a` | Rebuild Python 2.7 chained comparisons with single evaluation of middle operands | Comparison-chain scaffolding fell through to generic branches and lost the saved middle operand. Example `f6cd1e74`. |
| 6 | `30afd73` | Emit bare return statements inside Python 2.7 generators | An early generator exit printed `return None`, which Python 2.7 rejects. Examples include `d9a45a51` and `f6cd1e74`. |
| 7 | `99f2bf9` | Keep conditional expression operands grouped when printing Python 2.7 | A ternary operand changed which part of the expression executed when its grouping was dropped. Examples include `2b0d0720` and `d29d94ca`. |
| 8 | `f7a2cad` | Preserve for-loop else suites after a tail conditional break | Closing a tail conditional broke out of loop reconstruction before the else suite could be attached. Example `b3b6a652`. |
| 9 | `11c7df0` | Keep while-loop else outside the repeating body | Normal exhaustion and the loop exit were conflated, dropping the else suite. Example `16b8bece`. |
| 10 | `b9edf3c` | Recover compiler-generated compound assert statements | The assertion error path printed a generic raise instead of the guarded assertion. Examples include `e055a193` and `f50db11c`. |
| 11 | `fdbd0d0` | Preserve association within equal-precedence operator groups | The expression printer compared different opcode enum values as if each operator had a different grammar precedence. |
| 12 | `4223d25` | Preserve unary and integer receivers of attribute access | Attribute rendering used binary precedence rules that were inappropriate for postfix primaries. |
| 13 | `b534e99` | Distinguish None print operands from absent print operands | The old ASTPrint constructor interpreted a null value or stream as missing even when the opcode supplied a literal None. |
| 14 | `51e2677` | Limit synthetic class metadata cleanup to class prologues | Cleanup stripped any leading matching store, including user-defined module variables and Python 2 class attributes. |
| 15 | `e269567` | Keep side effects of stores through temporary dictionaries | STORE_SUBSCR on an ASTMap mutated the temporary literal and failed to emit the actual statement. Python 2.7 uses STORE_MAP for dictionary construction. |
| 16 | `b7fab29` | Keep the locals operand of exec with an explicit None globals scope | The exec printer dropped both scopes whenever the global operand was represented by null. |
| 17 | `380ebd6` | Model generator send values as yield expressions | The opcode dispatcher always emitted a statement, leaving the sent value missing from the operand stack unless POP_TOP immediately discarded it. |
| 18 | `51cdc56` | Bind legacy slice stores inside unpacked assignment targets | All STORE_SLICE variants popped the current unpack tuple as if it were the RHS of an independent assignment. |
| 19 | `f1cc869` | Print variadic parameters on Python 2.7 lambda expressions | The expression lambda printer stopped after fixed parameters while named assignments had separate varargs and kwargs handling. |
| 20 | `74d4632` | Release the overwritten PycRef on move assignment | A counted-object probe covers replacement, alias moves, self-move, nested ownership and clearing the final reference. |

The new integration cases verify 47 reduced sources by compiling and comparing
them against the original bytecode. The move-assignment probe also covers
overwriting, aliases, self-move, a source reference owned by the destination,
and moving from an empty reference. It fails on the original implementation.
All twelve CTest suites pass on Linux.

The while-else case in `16b8bece` moved beyond the loop reconstruction mismatch
but still failed verification elsewhere in the module. Whole-file gains are
measured separately below.

## Full-corpus results

One full rerun reused the previous run's manifest and compared all 47,438
file identities against the saved baseline. Both used three workers, a 384 MiB
per-process address-space limit, a 670 MiB group RSS watchdog, a 45-second stage
watchdog and worker recycling after 32 jobs. The rerun had zero preparation
failures and zero systemd out-of-memory kills.

| Outcome | Previous | Current | Change |
| --- | ---: | ---: | ---: |
| Verified directly by pycdc | 36,644 (77.25%) | 42,580 (89.76%) | +5,936 |
| Verified by uncompyle6 | 9,579 | 3,810 | −5,769 |
| Total verified | 46,223 (97.44%) | 46,390 (97.79%) | +167 |
| Unresolved | 1,215 | 1,048 | −167 |

Pycdc now verifies 5,773 files previously handled by fallback and 167 files
previously unresolved. Four former direct passes required fallback. All
previously accepted files still verify. The fixed 3,500-file regression set
retained every direct pass.

Of the 1,048 unresolved inputs, 1,011 are ordinary dual-backend failures and
37 are incomplete due to resource limits. Pycdc crashed on three inputs,
down from 15, and hit the per-process memory limit on four, unchanged.
Uncompyle6 logged 15 timeouts and 22 per-process memory limits in each run.
The audit's monitored group RSS peaked at 637 MiB with no group RSS watchdog
kills. Worker processing took about 66 minutes, excluding preparation and
collection.

The new full results and failure manifests are in `build/audits/twenty/full`.
The previous raw run was removed after the paired [statistics](comparison.json)
were saved.

## Deferred

- Tuple-destructuring parameters in Python 2.7 functions and lambdas still print
  a compiler-generated local name in the signature.
- Boolean expressions interleaved with conditional expressions need their
  branch roles checked before rendering. Three files moved from pycdc to
  fallback on this shape (`ffcd3c9b`, `5ebeab17`, and `dc024aa4`).
- The fourth direct-pass demotion, `09762bb0`, misplaced a nested conditional
  inside a loop. Explicit continue edges through exception regions, nested
  compound asserts, and some nested terminal branches also remain open.

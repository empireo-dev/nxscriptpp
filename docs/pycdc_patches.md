# pycdc patch log

The [inconclusive-case follow-up](benchmarks/pycdcplus-inconclusive-2026-11-27/REPORT.md)
records the remaining layout, exception, loop and verifier fixes.

The [definite-rejection follow-up](benchmarks/pycdcplus-definite-2026-11-27/REPORT.md)
records the literal, Unicode and control-flow fixes for nine rejected scripts.

The [last three fallback cases](benchmarks/pycdcplus-last-fallback-2026-11-27/REPORT.md)
records the final fixes for scripts previously accepted through uncompyle6.

The [16-case fallback follow-up](benchmarks/pycdcplus-sixteen-fallback-2026-11-27/REPORT.md)
covers the next source-layout and control-flow fixes.

The [fallback comparison follow-up](benchmarks/pycdcplus-fallback-comparison-2026-11-27/REPORT.md)
records the repairs from comparing pycdc with verified uncompyle6 output.

The [114-failure follow-up](benchmarks/pycdcplus-remaining-114-2026-11-27/REPORT.md)
records the next branch and exception-flow repairs.

The [269-failure follow-up](benchmarks/pycdcplus-goal-zero-2026-11-27/REPORT.md)
records the exception, loop, closure and renderer fixes from this pass.

The [300-failure follow-up](benchmarks/pycdcplus-goal-300-2026-11-27/REPORT.md)
tracks the latest loop, branch and optimizer repairs. The
[source review](benchmarks/pycdcplus-source-review-2026-11-27/REPORT.md)
records ten earlier repairs found by inspecting opcode and control-flow handling.
The [500-failure follow-up](benchmarks/pycdcplus-goal-500-2026-11-27/REPORT.md)
contains the latest full-corpus result. The
[target-batch report](benchmarks/pycdcplus-target-batch-2026-11-26/REPORT.md)
records earlier targeted repairs and recovery counts. The
[recurring-failure report](benchmarks/pycdcplus-recurring-2026-11-26/REPORT.md)
covers the previous pycdcplus batch and verifier follow-up. The
[preceding failure-pattern report](benchmarks/pycdcplus-failure-patterns-2026-11-26/REPORT.md)
covers the earlier targeted batch. The
[twenty-patch report](benchmarks/pycdcplus-twenty-2026-11-26/REPORT.md)
records the most recent paired full-corpus audit. The
[preceding twelve-patch report](benchmarks/pycdcplus-twelve-2026-11-26/REPORT.md)
covers the previous series. See the [project checkpoint](project_status.md)
for earlier work.

This ledger records our installed pycdc changes so the same failure patterns can
be checked when improving uncompyle6. It is a checklist of symptoms, not a claim
that both backends have the same bugs. Add a row whenever another repair lands.

The repairs live in the [pycdcplus fork](https://github.com/empireo-dev/pycdcplus).
The original CMake patches were migrated as 15 separate commits. CMake builds
the fork's own static-library target from the pinned revision.
See the [migration details](pycdcplus_migration.md) and
[the pinned source revision](../third_party/pycdc/SOURCE.json).
Python 2.7-specific algorithm changes remain version-guarded.
Every candidate still has to compile and pass the native verifier.

| Repair | Symptom and cause | Installed change | What to check in uncompyle6 |
| --- | --- | --- | --- |
| In-memory embedding | Upstream expects files and executable entry points. | Add `PycModule::loadFromData`; build loader/AST as a resident static library. | Already embedded through the Python adapter; no equivalent C++ patch needed. |
| Recoverable reads and per-script state | A truncated input terminates the process; AST/printer globals can survive an exceptional exit. | Throw on invalid/truncated reads; reset decompiler globals before/after each adapter call, including failures. | Keep per-script parser/code-object state isolated and test another script after an exception. Native crashes still require master recovery. |
| Numeric literals | Rendering loses precision, long suffixes, signed zeros, complex signs or precedence. | Exact integer/long formatting, round-trip double precision, typed/parenthesized numeric rendering, non-shadowable infinity expressions; reject unrepresentable NaN payloads. | Audit all constant types and expression precedence. Python's scalar `repr` generally preserves finite values; do not infer tuple/string fidelity from that. See [numeric details](numeric_rendering.md). |
| Closure construction | `LOAD_CLOSURE` was ignored while `BUILD_TUPLE` still consumed stack values; `MAKE_CLOSURE` confused captures with defaults. | Model cell loads; validate capture tuple against child free variables and consume it before defaults. Compare binding names by string contents. Unsupported shapes throw. | Check nested functions, defaults, sibling closures and capture identity. Different slot ordering is handled separately by verifier normalization; it is not itself a decompiler bug. |
| AST block underflow | Invalid reconstruction can call `top/pop` on an empty block stack and abort. | Checked block access throws so the normal fallback can run. | Ensure parser failures return exceptions rather than killing the worker. This guard does not repair a bad control-flow reconstruction. |
| Class decorators | `C = decorator(<NODE:12>)` is emitted instead of a decorated class declaration. | Recognize single-positional-argument decorator chains ending in a same-named class; emit decorators in source order. Preserve factory/dotted expressions. | Test stacked/factory/nested decorators and the resulting class body. Function decorators remain a separate target. |
| Instruction after conditional return | A returning branch discards the next real opcode, producing conditions such as `None == status` instead of using the actual variable. | Peek through a copied bytecode reader; consume only forward unconditional jump scaffolding. | Audit adjacent returning branches and loop conditions for dropped loads and misplaced regions. The specific reader bug is pycdc-specific. |
| Explicit relative imports | Import level is popped and discarded: `from .pkg import x` becomes absolute, and `from . import x` becomes invalid. | Keep level on each `ASTImport`, independently of the shared name table; print dots in both from-import renderers. Preserve ordinary/absolute imports and reject invalid level operands. | Compare level operands (`-1`, `0`, positive), empty module names, aliases, multiple names and star imports. Current corpus fallback already handles many of these; no uncompyle6 patch is implied. |
| Function-scope import bindings | `from .pkg import x as y` inside a function becomes `y = x` followed by a plain import. Module-scope binding aggregation existed, but local/global/cell stores lacked it. | Append `IMPORT_FROM` bindings to the retained import AST for `STORE_FAST`, `STORE_GLOBAL` and `STORE_DEREF`, matching the existing module-scope path. | Test local aliases, explicit globals and imported names captured by closures; preserve their storage classes. |

Two further Python 2.7 branch repairs live in the fork's `ASTree.cpp` and
`ASTNode.h` (formerly `branch_patches.cmake`):

- **Condition edges:** an empty conditional block is not sufficient evidence of
  an `and/or` expression. For pairs of pop-before-test conditions, combine only
  shared targets or an edge to the following body (including its immediate
  unconditional jump destination). Preserve jump polarity,
  including negated tests and mixed expressions such as `a and (b or c)`.
  Distinct nested branches stay nested instead of becoming an incorrect OR.
  For uncompyle6, audit the same branch roles before combining conditions;
  its separate exception-join repair does not address this pattern.
- **Terminal elif join:** collapsing an empty else into elif used to discard the
  common chain exit. Keep that join separately from the next false-branch target.
  When a terminal elif returns immediately before its alternate arm, construct
  the else up to the retained join. This keeps a fallback return from becoming
  unconditional and making shared cleanup unreachable. In uncompyle6, check
  conditional-chain joins and cleanup after returning arms independently of
  try/except scope.

Direct tests in `tests/branch_test.cpp` cover nested/looping branches, shared
cleanup, returning arms, and genuine positive/negated/mixed Boolean expressions.
The value-returning `and/or` and lost-break repairs below address separate paths.

Implementation lives in the fork's `ASTree.cpp`, `ASTNode.h`, `FastStack.h`,
`pyc_module.*`, `data.cpp`, `bytecode.cpp`, `pyc_numeric.cpp` and `numeric_render.h`.
The old CMake filenames below identify the original repairs historically; those
scripts are no longer present or needed. The fork's `PATCHES.md` maps each repair
to its migration commit.
Direct reconstruction fixtures live in `tests/string_test.cpp`; numeric stress
fixtures live in `tests/numeric_test.cpp`.

The earlier docstring/typed-string repairs belong to uncompyle6's runtime
adapter, not pycdc. Large literal compaction and verifier normalization are
separate shared mechanisms. Experiments that were not installed (including
function-decorator and extra verifier prototypes) are not listed as repairs.

The corresponding fallback repairs are tracked in [the uncompyle6 patch log](uncompyle6_patches.md).


## Python 2.7 expression values and loop exits (2026-11-25)

- `value_patches.cmake`: JUMP_IF_FALSE_OR_POP / JUMP_IF_TRUE_OR_POP preserve a
  selected operand, unlike statement-condition jumps. Track expression joins
  with their left value and stack depth instead of emitting empty if blocks.
  Lift tested prefixes for mixed forms such as `(a and b) or c`; retain operand
  identity, order and single evaluation. Unsupported cleanup/ternary shapes
  still go through verification/fallback. The initial 2,907-file failure pool
  gained 311 direct pycdc successes, including six previously rejected by both
  routes. Tests also cover literal None and other false-valued operands: pycdc
  represents None as a null AST reference, so operand presence must be checked
  through stack depth, not pointer truthiness. For uncompyle6, check operand
  preservation in call arguments, assignments, closures and Boolean chains;
  do not normalize value-producing jumps into statement tests.
- `loop_patches.cmake`: POP_BLOCK cleanup removed any final keyword, including
  an actual break. Preserve KW_BREAK for Python 2.7 while retaining existing
  pass/continue cleanup. Cover first-match lookup, for/else, nested loops and
  while loops. For uncompyle6, check whether loop exits and else suppression
  survive; a break is not redundant loop-back scaffolding.
  Rerunning the remaining 2,596 failures added eight direct successes; all 16
  already accepted regression inputs passed. These eight already passed fallback.

- `lambda_patches.cmake`: cleanup treated a lambda's sole `return None` as an
  implicit function return, deleted it and emitted `lambda: pass`. Keep that
  expression for Python 2.7 when the code is a lambda with a sole ordinary
  None return. Normal function cleanup and generator returns retain their
  existing paths. Cover direct/default lambdas, call arguments, default arguments
  and staticmethod callbacks. For uncompyle6, check empty callbacks preserve
  None as an expression; no corresponding failure was established in that tool.
  The final 2,588-file failure-only pass added two direct successes, both already
  accepted through fallback. It also included the new expression path's None
  correction. The corpus scan found 24 modules with pure None lambdas; fixing
  that expression alone does not resolve their other decompilation defects.

Forty direct pycdc/compile/native-verifier round trips cover these three changes,
including 31 Boolean/literal cases, four loop cases and five lambda cases. A
changed AND-to-OR result remains rejected. All nine CTest suites pass. Fresh
archive patching, repeat application and equality with built sources were checked;
the upstream archive is unchanged. The verifier was not relaxed.

The 10,000-file sample moves from 7,093 to 7,414 direct pycdc successes and from
9,723 to 9,729 accepted overall. See the [large-sample report](benchmarks/verification-10000-2026-11-24/REPORT.md)
for per-patch workloads, resource limits and retained failure-only manifests.


## Python 2.7 terminal exception handlers (pycdcplus)

Commit `f1fa9c6ce4c1bee8310ded2824789322c2ff2155` closes terminal return/raise
handler arms and preserves the following else/shared join. Opening an else
requires a new saved stack entry after the handler's entry has been consumed.
The upstream PR #578 served as a reference; its broad instruction-skipping loop
was not adopted. For uncompyle6, inspect handler exits, subsequent handler
selection and continuation independently of exception-join scope.

Seven focused native round trips and a compiled fork fixture pass. The 2,586-file
failure pool gained no new accepted modules; all 32 known-good anchors stayed
accepted and the three original crash inputs were unchanged. See the
[handler-exit report](benchmarks/pycdcplus-handler-exits-2026-11-25/REPORT.md).


## Python 2.7 generator expressions (pycdcplus)

Commit `7f84595890db7e19a759cc3ac8a5602bd886b2fb` reconstructs <genexpr>
creation calls as lazy comprehension expressions, replacing invalid lambda .0
output. It preserves eager outer-iterator evaluation, closures, tuple targets,
nested loops and supported filters. Unsupported body/filter shapes reject; the
native verifier remains unchanged. For uncompyle6, check hidden iterator binding,
laziness, filter polarity and closure capture rather than treating generators as
ordinary lambdas or lists.

Sixteen focused round trips and the fork fixture pass. The failure pool adds 12
pycdc acceptances, all formerly handled by fallback. All 3,500 good regression
inputs remain accepted, with the same three pre-existing crash cases in the
failure pool. The incremental totals are 7,426 pycdc and 2,303 fallback successes.
See the [generator report](benchmarks/pycdcplus-generators-2026-11-25/REPORT.md).
All future patches should run the fixed 3,500-file corpus alongside their failure
pool; targeted anchors alone are insufficient.

## Python 2.7 branch ownership and operand stack repair

The nine-commit corpus round repairs conditional values at the start of else
suites, statement joins, nested guard ownership, threaded loop exits, augmented
store stack depth and explicit final returns. The unchanged verifier accepts
45,667 of 47,438 files directly from pycdc. See the
[patch list and full comparison](benchmarks/pycdcplus-corpus-goal-2026-11-26/REPORT.md)
for the individual changes and remaining regressions.

The [regression follow-up](benchmarks/pycdcplus-regressions-2026-11-27/REPORT.md)
fixes loop cleanup ownership and adds one verified retry for ambiguous branch
layouts. It restores all 49 demoted direct passes using the same verifier.

The [500-file target round](benchmarks/pycdcplus-goal-500-2026-11-27/REPORT.md)
repairs constant-None returns and assignment chains, nested alternate suites,
mixed tests, loop exits and private declarations. The full unpack retained
all previous direct passes and reduced pycdc failures to 735.

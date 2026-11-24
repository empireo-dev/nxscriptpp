# pycdc patch log

This ledger records our installed pycdc changes so the same failure patterns can
be checked when improving uncompyle6. It is a checklist of symptoms, not a claim
that both backends have the same bugs. Add a row whenever another repair lands.

The bundled upstream archive is unchanged. CMake applies patches to extracted
build sources; Python 2.7-specific algorithm changes are version-guarded.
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

Two further Python 2.7 branch repairs are installed in
[branch_patches.cmake](../third_party/pycdc/branch_patches.cmake):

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
Value-returning `and/or` expressions and lost loop breaks remain separate targets.

Implementation: [embedding](../third_party/pycdc/patches.cmake),
[numerics](../third_party/pycdc/numeric_patches.cmake),
[closures and block guards](../third_party/pycdc/closure_patches.cmake),
[decorators](../third_party/pycdc/decorator_patches.cmake),
[returns](../third_party/pycdc/return_patches.cmake),
[imports](../third_party/pycdc/import_patches.cmake).
Direct reconstruction fixtures live in `tests/string_test.cpp`; numeric stress
fixtures live in `tests/numeric_test.cpp`.

The earlier docstring/typed-string repairs belong to uncompyle6's runtime
adapter, not pycdc. Large literal compaction and verifier normalization are
separate shared mechanisms. Experiments that were not installed (including
function-decorator and extra verifier prototypes) are not listed as repairs.

The corresponding fallback repairs are tracked in [the uncompyle6 patch log](uncompyle6_patches.md).

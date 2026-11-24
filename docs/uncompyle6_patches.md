# uncompyle6 patch log

The bundled uncompyle6 3.2.6 archive stays pristine. The embedded runtime installs
these targeted changes lazily in memory; compilation and pycdc do not import
uncompyle6. Native verification against the original code remains mandatory.

| Repair | Cause and change | Coverage / remaining scope |
| --- | --- | --- |
| Exact docstrings | Upstream pretty-printing changes tabs, CR/LF and indentation in the actual string. Print an escaped, explicitly typed literal instead. | Module, class, function, method and nested-function docstrings; bytes and Unicode. |
| Typed constant tuples | Upstream can lose byte-string types inside folded tuples under `unicode_literals`. Render nested tuple elements with explicit byte/Unicode prefixes. | Typed scalar/tuple literals; no arbitrary list/tuple equivalence. |
| Complete output stream | `deparse_code2str` omits a separately emitted module docstring. Read the complete `code_deparse` output stream. | A fresh code-object map is used for each call. |
| Shared exception continuation | The ambiguous Python 2.7 `tryelsestmt*` grammar accepts a continuation reached from BOTH the successful try and an exception handler as an `else` suite. Reject that candidate AST when the handler contains an unconditional jump to the successful try's exit target. Let the existing parser choose `try_except` followed by ordinary statements. | Covers forward/absolute/backward jump tokens and all three try/else reductions, including loop variants. Keeps original parser checks and genuine success-only else clauses. This is not a general repair of every exception-region mismatch. |

Example: after a failed four-value unpack and successful three-value fallback,
`use(value)` must still run. If the try exit and handler exit both target bytecode
address 76, address 76 is their shared continuation. It cannot start an else
suite, because `else` is entered only when the try suite completes successfully.
A genuine else instead has a separate handler exit that skips over it.

The repair operates on parser candidates and decoded jump operands, not source
indentation, variable names or file hashes. It never modifies input bytecode.
The handler traversal is iterative, stops on the first shared target, and stores
only traversal state. No game script is executed during decompilation or audits.

Implementation: [runtime rendering hooks](../third_party/python_modules/runtime.py)
and [Python 2.7 grammar guard](../third_party/python_modules/uncompyle6_patches.py).
Regression coverage: [exception tests](../tests/exception_test.cpp), including
real else clauses, bare/multiple/nested handlers, independent adjacent try blocks,
for/while loops, break/continue/return exits and finally. A deliberately misplaced
else must still fail native verification.

Large literal compaction is a separate native C++ adapter; verifier normalization
is also separate. See [pycdc repairs](pycdc_patches.md) for the other backend.

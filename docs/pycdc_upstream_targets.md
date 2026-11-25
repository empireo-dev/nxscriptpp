# Upstream pycdc targets — 2026-11-25

Research against our pinned, patched build and the final 10,000-input audit.
No upstream patch was installed during this investigation.

## First target: exception-handler exits

[PR #578](https://github.com/zrax/pycdc/pull/578), including its
[diff and Python 2.7 fixtures](https://github.com/zrax/pycdc/pull/578/files),
discusses terminal raise/return handling, loop boundaries and returns inside
exception handlers. The discussion warns that consuming instructions after a
terminal statement can discard real code; the proposed implementation itself
needs care and includes fixtures marked as still broken.

Cross-check against our build:

- The ordinary conditional-return lookahead overlaps with return_patches.cmake.
- Our branch join and removed-break repairs address related symptoms through
  different code paths. They do not establish correct exception-handler exits.
- Current RAISE_VARARGS and RETURN_VALUE reconstruction handles IF/ELSE blocks
  but does not include BLK_EXCEPT in those terminal-close paths.
- The PR also adds container/else handling in END_FINALLY. That change is absent
  from our current build. Our uncompyle6 exception-join patch is a separate backend.

A read-only scan of prepared bytecode found:

| Structural candidate | All sample files | Still fail pycdc | Still unresolved |
| --- | ---: | ---: | ---: |
| Contains RAISE_VARARGS | 231 | 211 | 59 |
| Return in an exception-handler region | 151 | 139 | 52 |

These sets overlap. The handler-region heuristic searches from SETUP_EXCEPT's
handler target to the first END_FINALLY in that code object, recursively through
nested code objects. Nested regions can complicate this boundary; this is a
triage heuristic, not a proven bug count. All return-in-handler candidates are
not necessarily affected, and a repaired function need not repair its whole module.

Recommended implementation target: preserve handler exits, following handler
selection and shared continuation, including returns in multiple except arms.
Use the upstream fixtures as leads; avoid copying its broad instruction-skipping
loop without establishing which instructions are unreachable. Validate through
our unchanged verifier, then rerun the filtered failure pool.

## Other leads and overlap

- [PR #415](https://github.com/zrax/pycdc/pull/415): empty AST block-stack pop
  protection. Our checked block top/pop repair already addresses this failure
  class. A guard alone does not reconstruct the missing control flow.
- [PR #618](https://github.com/zrax/pycdc/pull/618/files): an empty stack-history
  guard in POP_BLOCK's try path. This is a different stack from our guarded AST
  block stack. The diff also contains unrelated modern-Python changes. Inspect
  the narrow invariant separately; continuing with an unknown stack is not
  automatically a valid recovery. It is a crash-hardening lead, with no measured
  acceptance gain yet.
- [PR #532](https://github.com/zrax/pycdc/pull/532): large-file segmentation-fault
  repair linked to issue #239. Worth retaining as a crash lead, but the detailed
  diff was unavailable during this search. No root-cause match to our three
  crashing inputs has been established.

Most recent opcode-support reports concern Python 3.x and do not directly
address our Python 2.7.3 workload. Prioritize specific 2.7 control-flow fixtures
and actual differences against our extracted patched source.

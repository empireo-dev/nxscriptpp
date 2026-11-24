# First pycdc repairs: closure stack and AST block safety — 2026-11-24

## Change

Pinned pycdc ignored LOAD_CLOSURE while processing BUILD_TUPLE, and MAKE_CLOSURE read default arguments without consuming the closure tuple. The build-tree patch now pushes cell-name nodes for LOAD_CLOSURE, validates the resulting tuple against the child free-variable bindings, then consumes it before processing defaults. Python versions other than 2.7 keep upstream behavior. Unknown capture constructions throw and select the verified fallback.

The closure change repairs the value stack. A second fix checks AST block-stack top/pop operations and throws reconstruction errors instead of invoking undefined behavior. The existing worker catches these errors and selects uncompyle6 without restarting. The prior 33 native crash attempts are now zero; reconstruction itself can still fail safely. Neither the verifier nor uncompyle6 was changed. The upstream archive remains pristine. No file hashes or filename-specific repair rules are used.

## Validation

All six test suites passed, including new direct pycdc round trips for captured parameters, defaults, lambdas, sibling functions and multiple nesting levels. A malformed block fixture also verifies that the adapter throws and remains usable for subsequent files. Fresh-archive patching and idempotent reapplication were checked. The same saved 1,000 encrypted input hashes were rechecked and decrypted/deobfuscated again. Actual Master dispatch used six persistent workers and the same external 120-second per-attempt watchdog. Only diagnostic stderr logging was added in temporary adapter/process copies.

| Outcome | Before closure repair | After |
| --- | ---: | ---: |
| accepted | 953 | 954 |
| verification_rejected | 47 | 46 |
| tool_error | 0 | 0 |
| process_failure | 0 | 0 |

| Route | Tier 1 | Tier 2 | Tier 3 | Total |
| --- | ---: | ---: | ---: | ---: |
| pycdc | 523 | 4 | 0 | 527 |
| fallback | 365 | 29 | 33 | 427 |

Restarted jobs: 0; accepted after restart: 0. Timeout attempts: 0. Elapsed processing time: 106.63 seconds.

Per-file transitions:
- accepted -> accepted: 953
- verification_rejected -> verification_rejected: 46
- verification_rejected -> accepted: 1

## Other findings and next targets

The 40 unresolved files discussed before this patch did not all have two compilable decompiler candidates: pycdc had compiled/rejected output for 15, a tool/compile error for 14, and a native crash for 11. Every file also reached uncompyle6; its candidate remained unaccepted. That is explicit failure in nxscriptpp, even when a backend returned source without signaling an error.

A temporary experiment routing forward JUMP_ABSOLUTE through JUMP_FORWARD reconstruction recovered none of the remaining files, so it was discarded. A separate concrete defect is that pycdc discards IMPORT_NAME level operands; explicit relative imports can therefore become absolute imports. This is a next C++ repair target, along with decorators and erroneous branch/exception block reconstruction. Changes should be shared opcode/AST rules, with minimal fixtures and final native verification; corpus-specific paths/hashes must not bypass acceptance.

Raw events and full per-file outcomes are archived here. This measures the closure repair alone, without the proposed extra verifier rules.

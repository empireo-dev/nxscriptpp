# pycdc decorated classes and return-path repair — 2026-11-24

## Findings and changes

### Decorated class declarations

A class AST nested in a decorator call was printed as an expression placeholder, for example `C = decorator(<NODE:12>)`. The patch recognizes one-argument decorator-call chains ending in a newly constructed class with the same declaration/store name. It emits @decorator lines, in outer-to-inner source order, followed by the class declaration. Factory and dotted decorators remain expressions; class bodies and their base expressions are preserved. Other call shapes are left unchanged. The Python 2.7 guard avoids changing other-version paths.

This fixed syntax alone does not prove the class body is correct; the whole resulting module still must pass native verification. In the focused rejected-file sample, two former syntax errors progressed to verification and still failed due to other differences. Across the full corpus, 11 files moved from uncompyle6 acceptance to direct pycdc acceptance.

### Next instruction discarded after conditional return

In the RETURN_VALUE handler, after closing a returning if/else block, pycdc unconditionally called bc_next and discarded the next decoded instruction. In this corpus that instruction is often LOAD_FAST for the next condition. The resulting source contains tests such as `if None == bt_const.RUNNING` instead of testing the actual result variable. This appears in multiple behavior-tree functions and other ordinary functions.

For Python 2.7 the patch peeks using a copy of the reader. It consumes the lookahead only for forward unconditional branch scaffolding already handled that way by upstream, and preserves the next real instruction. Stream positions and input bytecode remain unchanged. This repairs decompilation; it does not weaken verification or rewrite results using script-specific hashes.

## Validation

All six test suites passed. New direct pycdc round trips cover stacked class decorators, decorator factories, dotted decorators, nested classes, sequential returning conditions and returning conditions in a loop. Fresh-archive application and idempotent reapplication were checked for both build-tree patches. The upstream archive is unchanged.

Both corpus runs use the same 1,000 encrypted input hashes, freshly decrypted/deobfuscated, six persistent workers, and the same actual master/worker recovery flow. The diagnostic runner records real native verification outcomes. No game scripts are executed. Neither uncompyle6 nor the verifier was changed.

| Metric | Before | Class decorators only | Plus return fix |
| --- | ---: | ---: | ---: |
| Direct pycdc acceptance | 527 | 538 | 589 |
| Fallback acceptance | 427 | 416 | 369 |
| Total acceptance | 954 | 954 | 958 |
| Verification rejection | 46 | 46 | 42 |
| Worker crashes/restarts | 0 | 0 | 0 |
| Timeout attempts | 0 | 0 | 0 |

Final tier usage:

| Route | Tier 1 | Tier 2 | Tier 3 | Total |
| --- | ---: | ---: | ---: | ---: |
| pycdc | 575 | 9 | 5 | 589 |
| fallback | 314 | 27 | 28 | 369 |

Per-file transitions against the previous 954-file result:
- accepted -> accepted: 954
- verification_rejected -> accepted: 4
- verification_rejected -> verification_rejected: 42

Final dispatch took 104.89 seconds; this is not a controlled throughput benchmark.

Several remaining files have multiple independent defects; fixing their first syntax/AST error exposes another comparison failure. Relative-import levels and remaining branch/exception-region reconstruction remain separate targets. The raw results distinguish complete-file acceptance from a source candidate merely becoming compilable.

Decorator language semantics: [Python class decorators, PEP 3129](https://peps.python.org/pep-3129/).

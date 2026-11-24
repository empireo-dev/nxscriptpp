# Remaining verification failures: investigation — 2026-11-24

## Result

Reproduced all 47 final rejections from the 1,000-script audit with the current native literal helper, ordinary uncompyle6 output, and compacted output wherever available. All 47 still fail the production verifier. Production source/acceptance rules were not modified.

A temporary verifier prototype accepts **7 additional whole modules**, all through tier 2. That suggests a potential **960/1,000**, not a measured new production acceptance rate. The 953 previous successes have not been rerun against this prototype. Forty remaining modules still fail. Some first mismatches were harmless, but fixing them exposed deeper wrong branches: examining only the first difference overstated recoverable coverage.

The prototype is research code in verify-experiment.cpp, not a ready production patch. It needs dedicated adversarial coverage, work-budget integration, diagnostic cleanup and a full regression/corpus rerun. Existing native verifier tests passed against it with positive-tier expectations relaxed to allow earlier acceptance; negative assertions were preserved. No game code was executed.

## Evidence collected

- Re-rendered ordinary source for all 47 files and compacted candidates for the five with supported large expressions. Compiled every successfully rendered candidate with embedded CPython 2.7.3.
- Saved instruction views AFTER existing closure/tuple normalization. Paired nested functions recursively, resolved table operands, and examined actual branch destinations rather than byte offsets alone.
- For pycdc: 14 of these files already had native crash attempts in the full audit. Rechecked the other 33: 18 backend/compile errors, 15 compiled outputs rejected by verification. No additional pycdc output was accepted by the exploratory rules. Syntax errors, wrong constants, missing decorators, closure-building differences and wrong branches cannot be fixed by overlooking jump differences.
- Temporary disassemblies and source candidates are under /tmp/nx-remaining. This report stores metadata/results and diagnostic scripts rather than copying whole game scripts into the repository.

## Concrete normalization extensions

### A. Conservative unreachable-instruction pruning — tier 2

Five complete files pass with dead-instruction pruning:

| File | Embedded path |
| --- | --- |
| 099e1425.enc | lib/urllib3/connectionpool.pyc |
| bc3d9ad5.enc | lib/uuid.pyc |
| ce0d91a5.enc | comm/storyline/nodes/action_nodes/CheckLakeTaskFinishNode.pyc |
| df9594bb.enc | lib/rpyc/utils/teleportation.pyc |
| 479d5bf7.enc | ui/shop/CommonGiftBuyPanelEx.pyc |

Observed differences include `LOAD_CONST None; RETURN_VALUE` after a guaranteed return, and dead jump/POP_BLOCK scaffolding. Example: _make_request has a jump immediately after RAISE_VARARGS; its target differs, but execution never reaches that jump. A dead jump following another unconditional jump in uuid has the same property.

Do not merely discard everything after a return or ignore all jump destinations. Find reachability conservatively, retaining entry, explicit control-flow edges, and ALL SETUP_LOOP/SETUP_EXCEPT/SETUP_FINALLY/SETUP_WITH/CONTINUE_LOOP destinations as protected roots. Keep generator fallthrough/resumption conservative. Erase only instructions proven unreachable under that overapproximation. Preserve reachable jump cycles and existing guards. This can remove dead scaffolding without pretending that a handler is unreachable just because normal execution skips it.

### B. Immediate constant-list membership — tier 2

Two additional complete files pass when this rule is combined with A:

| File | Embedded path |
| --- | --- |
| b3beb00c.enc | ui/summer_back/SummerBackUtils.pyc |
| f962b5f7.enc | comm/storyline/manager/NodeManager.pyc |

SummerBackUtils.on_battle_end originally constructs a list of 560101, 560103, 560105, 560107 for COMPARE_OP `in`. Recompiled source loads a tuple containing the same typed values. NodeManager.ImportNode has the equivalent change for four node-type strings. The b3beb00c constant-type failure is therefore a supported-context container transformation, not an arbitrary int/float or bytes/Unicode coercion.

Permit BUILD_LIST of supported constant expressions ONLY when immediately consumed by COMPARE_OP `in` or `not in`, with no alternate entry into the expression or comparison and no aliasing/intervening operations. Feed the resulting tuple through the existing typed comparator. Do not allow general list/tuple equivalence, escaping lists, variable elements, calls, reordering, or numeric/type coercion.

### C. Paired identity/membership predicate inversion — tier 2, lower priority

minidom.Document.cloneNode uses `COMPARE_OP is; POP_JUMP_IF_TRUE` on one side and `COMPARE_OP is not; POP_JUMP_IF_FALSE` on the other. These are paired Boolean inversions. A narrowly guarded two-instruction rewrite can match them when the branch has no independent incoming edge. The analogous `in`/`not in` pair is possible. Do not extend this to arbitrary `==`/`!=`: user-defined __eq__ and __ne__ need not be complements.

This resolves an intermediate mismatch, but DOES NOT accept minidom as a whole: after this repair there remain differing reachable branch destinations inside cloneNode. Likewise lib/rexec initially appeared to need only dead-jump pruning in copy_only, but later its test function showed a changed reachable exception-handler continuation. Both files must remain rejected.

## Actual decompilation discrepancies

The other 40 files still have unresolved reachable operation/control-flow differences after the prototype rules. This is not a proof that all 40 produce different results on intended game inputs. It is evidence that blanket normalization is unjustified; several concrete cases clearly change behavior. A rare path is not an unreachable path without a proof or an explicit assumption.

### Incorrect try/except/else scope

In ai_useskill_wait3s.n0_CBTRSequenceNode, the original handler continuation goes to the call of c_func after either successful four-value unpacking or the three-value ValueError fallback. Decompiled source puts that call in try/else, so it runs only if there was no exception. The handler instead goes back to the loop condition. Related behavior-tree functions share this pattern.

Conceptual original:

```python
try:
    a, b, c, mode = child
except ValueError:
    a, b, c = child
    mode = 0
result = run_child(a)
```

Decompiled shape:

```python
try:
    a, b, c, mode = child
except ValueError:
    a, b, c = child
    mode = 0
else:
    result = run_child(a)
```

In start_settle (1725f788.enc), an independent snapshot-saving try block is similarly moved into the previous try's else clause. A failed first operation now skips the snapshot operation. These outputs need decompiler repair, not equivalence rules that ignore exception continuations.

### Lost conditional-expression fallback inside a loop

BattleEngineSnowFun.create_snow_man_by_sl originally assigns params[0] when nonempty, otherwise (0, 0), then constructs and creates the entity. Decompiled source instead puts entity creation under `if len(params) > 0`; the false branch goes to FOR_ITER. The default-position entity is no longer created. The extra backward jump is a symptom of the changed branch, not merely harmless loop scaffolding.

### Conditional expression turned into short-circuit expression

HitNode_1083.get_monster_config originally chooses dict() for None, otherwise helpers.clone(self.extra_params). Decompiled output is:

```python
extra_params = self.extra_params is None and dict() if 1 else helpers.clone(self.extra_params)
```

For an existing dictionary this assigns False and then attempts item assignment on False. The original clones the dictionary. The changed POP_JUMP_IF_FALSE/JUMP_IF_FALSE_OR_POP must not be normalized together; their branch and stack meanings differ. 40d00312.enc has a related malformed conditional expression.

### Misnested conditional bodies

MiracleSandShopHelper._is_enable_by_id (d222ff82.enc) puts subsequent validation inside the else of one ID branch. The original continues validation after either ID branch. Other rejected files have comparable skipped assignments, calls or return paths. Membership normalization or dead-code pruning cannot establish those as equivalent.

## How to extend the control-flow tier safely

More complete diagnostics should name the innermost failing function, operation and edge. The current “implicit block/exception/generator flow” reason is a capability gate, not a diagnosis that the output is harmless or wrong.

A future tier-3 extension should compare block-stack state at paired nodes, including loop end targets, handler scopes, value-stack restoration and exception/unwind edge roles. Handle simple loops first; add try/except only with matched handler entry and exit states. Retain finally, with and generator rejection until their return/raise/break/continue/resumption effects are modeled. Merely setting graph_supported=true or treating SETUP_EXCEPT as an ordinary branch could accept the wrong try/else output above.

The diagnostic graph triage included structural handler/end roots to expose differences; it is not a production proof engine. It deliberately stopped short of inferring arbitrary symbolic conditions, trusting intended argument types, or accepting many-to-one graphs as equivalent.

## Recommended next steps

1. Implement A and B in tier 2 with adversarial tests and work limits. Prototype result: seven additional accepted modules, no production coverage claim yet.
2. Improve failure diagnostics to expose changed branch roles and the deepest function rather than returning the broad outer unsupported-flow reason.
3. Repair uncompyle6 reconstruction of try/else and conditional-expression/if scope, with the original bytecode remaining the acceptance authority.
4. Add C as a restricted predicate-pair normalization; it currently helps isolate further differences rather than increasing complete-file coverage.
5. Extend tier 3 with block/handler state if that is still needed after backend repairs. Never ignore exception paths to raise the acceptance percentage.

Reference for stack/block/branch semantics: [official Python 2.7 opcode documentation](https://docs.python.org/pt-br/2/library/dis.html). Production code was unchanged during this investigation.

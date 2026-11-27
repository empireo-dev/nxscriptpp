# Compilation and staged native verification

`Worker::compile` uses embedded CPython **2.7.3**. Decompilation remains entirely in memory:

1. Validate the Python 2.7 container and obtain source from persistent pycdc.
2. Compile that source with CPython 2.7.3.
3. Run the C++ verifier, progressing through its tiers only as necessary.
4. If the result is different **or inconclusive**, decompile the original with bundled uncompyle6 3.2.6.
5. Compile and run the same staged verifier on the fallback source.
6. Publish source only after a `same` result. Otherwise throw an error requesting investigation, including the verifier's reason.

Pycdc exceptions and compilation errors in its generated source select uncompyle6, as do `different` and `inconclusive` verification results. Errors from the fallback or failed fallback verification reject the job without publishing an intermediate artifact.

A transport-neutral progress callback announces `pycdc`, `uncompyle6`, and `complete`. The worker process flushes these updates to the master before entering each backend. If IPC disconnects during the pycdc attempt, the master terminates/reaps the child, replaces its process and pipes, and retries the same original input with `force_uncompyle6`. This flag travels from JobItem through JobWire/WorkerJob to Worker::decompile; it bypasses pycdc initialization and execution. Only one such retry is allowed. A fallback crash records a communication failure and the replacement worker continues with other jobs. The original input is reread; this recovers the decompilation stage, not the dead process's in-memory buffers. No processing timeout is implemented yet.

The implementation is in [verify.cpp](../src/worker/tools/verify.cpp), separated from the compiler/import adapter in [python_tools.cpp](../src/worker/tools/python_tools.cpp). It does not use uncompyle6's historical Python verifier.

## What the result means

[verify.h](../src/worker/tools/verify.h) exposes `VerificationResult` with a status, tier and reason:

| Status | Meaning | Decompiler action |
| --- | --- | --- |
| `same` | Matched under the supported normalized-instruction/control-flow model | Accept this source |
| `different` | Conflicting metadata, operations or operands under a supported correspondence | Try fallback, or reject if this was the fallback |
| `inconclusive` | No supported correspondence established, unsupported flow, or a comparison limit reached | Same conservative action as different |

`different` is **not** a proof of inequivalence for arbitrary Python programs. For example, differently expressed but equivalent arithmetic can still conflict with this model. Only `same` converts to true in the C++ API. Neither other state can accidentally become an acceptance because its enum value is nonzero.

The reported tier is the highest one used for a successful comparison, including nested functions. A failed graph/normalization attempt reports its corresponding tier and reason. No additional comparison is run just to improve diagnostics after a successful fast match.

## Tier 1: exact resolved instruction sequence

Decode once into logical instructions and resolve their operands. Fold EXTENDED_ARG into its logical argument, resolve constant/name/local/closure indices, and map jump addresses to instruction indices. Require the same instruction sequence, operand meanings and destinations.

This already accepts different:

- Constant and global-name table ordering.
- Physical EXTENDED_ARG widths that express the same argument.
- Filenames, first source lines, line tables and stack-size metadata.

It recursively compares nested code constants. Argument/local counts, flags, code names, local-variable layout and function docstrings remain significant. Tier 1 also requires identical cell/free-variable slot order; permutations are eligible only for tier 2. Module/class docstrings are checked through the actual instructions storing them, rather than assuming the first constant is always a docstring.

Constants retain their types. Floating and complex components retain their bit patterns. Frozen sets are matched using typed fingerprints followed by actual value comparison, so hashes are never sufficient to certify equality. Mutable or unsupported constants remain inconclusive: value equality alone cannot establish matching aliasing behavior.

## Tier 2: local normalization, retaining physical order

If tier 1 cannot match, build a canonical view that:

1. Skips NOP instructions.
2. Skips unconditional jumps whose destination is already the next instruction.
3. Treats JUMP_FORWARD and JUMP_ABSOLUTE alike when their canonical destinations match.
4. Relocates every explicit jump target through the skipped instructions.
5. Normalizes closure slot order and capture construction by binding, as described below.
6. Folds supported constant-only tuple construction in the comparison view.

The remaining operations must still match in physical order.

### Jump chains around implicit flow

If the first local comparison fails on code with implicit block, exception or generator flow, tier 2 can also follow acyclic unconditional jump chains. It pairs every remaining instruction in physical order and compares the resolved entry, explicit targets, and fallthrough edges. A jump chain can vary in length if both versions reach the same paired instructions.

Consuming Boolean branches compare false and true destinations in that order. Block setup instructions retain their corresponding destinations. BREAK_LOOP, CONTINUE_LOOP, return and raise have no physical fallthrough. YIELD_VALUE keeps the checked edge where execution resumes. END_FINALLY and other block instructions keep their own operation and operands. The comparison preserves these instructions and their order, including ordinary instructions in dead regions. Jump-only cycles remain inconclusive.

### Immediate Boolean tests and terminal returns

If earlier comparisons fail, a consuming branch can be matched to one immediately
preceded by UNARY_NOT. The operand's truth test still runs exactly once, and
the true and false edges must match after inversion. Identity comparisons
support the analogous IS/IS NOT inversion. A separate jump entry into the
branch prevents either rewrite. Rich comparisons and value-retaining branches
retain their own opcodes and operand semantics.

An untargeted trailing LOAD_CONST None and RETURN_VALUE pair may be skipped
when it immediately follows RETURN_VALUE or RAISE_VARARGS. Setup targets and
jump targets into either instruction prevent that rewrite.

### Closure binding normalization

Cell and free-variable names must match separately, with no duplicates or names appearing in both roles. Local-variable layout stays strict. LOAD_DEREF, STORE_DEREF and LOAD_CLOSURE already resolve slot indices to binding names; permuting slots without correctly updating uses therefore fails comparison.

For the compiler-shaped sequence `LOAD_CLOSURE ...; BUILD_TUPLE; LOAD_CONST <child code>; MAKE_CLOSURE`, associate each supplied parent cell with the corresponding entry in the **child's** co_freevars. Sort those associations by child binding name in the comparison view. The supplied cells must then match by their resolved parent binding names. This allows both the parent's cell-slot order and the child's free-slot order to change while preserving which binding each child actually receives. The operand of MAKE_CLOSURE and all default-value construction remain significant.

This is more than comparing sets of names: reordering a child's freevars without reordering its supplied cells must fail even if its body was remapped correctly. A parent comparison that otherwise matches exactly must recheck its capture constructions whenever a nested comparison required normalization. Multi-level closures and sibling functions are checked recursively.

The view retains instruction count and jump destinations. It only reorders contiguous, side-effect-free LOAD_CLOSURE operations belonging to that construction. An incoming explicit jump anywhere inside the construction prevents normalization. Unknown tuple-producing patterns, mismatched capture counts, and ambiguous binding tables remain inconclusive. Exact unmodified compiler sequences still pass tier 1. No inspected script is executed by this analysis.

### Constant-tuple construction

Tier 2 also matches a contiguous sequence of constant expressions ending in BUILD_TUPLE against LOAD_CONST of the resulting tuple. Elements must be supported exact scalar constants or recursively immutable exact tuples. Empty, singleton, nested and partly folded tuples are supported. Element order, types and floating/complex bit patterns remain significant; ordinary Python equality is insufficient. Mutable containers, code objects, frozen sets and other unsupported elements are not folded by this rule.

A small literal stack tracks only adjacent LOAD_CONST/BUILD_TUPLE expressions. Any runtime operation (including calls, variable loads and arithmetic) or an explicit jump target resets that stack. An incoming jump may start an expression but cannot enter an expression that gets folded midway, including at BUILD_TUPLE itself. Consumed instruction roots become NOPs in the comparison view, and the existing normalization redirects jump destinations through them. Nested roots are erased once, keeping the instruction pass linear. Input code objects and their constant pools are never modified.

Synthesized tuples live until the comparison ends and use the existing typed constant comparator. Construction, constant inspection and nesting are bounded by the existing work/depth limits. Closure construction is normalized first; tuples containing LOAD_CLOSURE operations are not literal tuples. The resulting safe views are also available to tier 3 if graph comparison is needed. Exact inputs still use tier 1 without synthesis.

This rule follows compiler-style immutable literal folding: it compares values and program operations, not allocation count or identity/sharing of immutable tuple objects. Those identity distinctions are outside this comparison model, just as constant-pool identity was already outside typed constant matching. It does not authorize list/set/dict construction folding or runtime expression evaluation.

## Tier 3: reachable control-flow correspondence

If local normalization fails and both code objects use supported flow, create an instruction-level control-flow graph. Straight-line instruction chains represent the interiors of ordinary basic blocks; explicit block objects are unnecessary.

NOPs and unconditional jump chains become redirects to the next meaningful operation. A cached resolution pass follows each transparent instruction at most once. Jump-only cycles return inconclusive instead of disappearing.

Starting at both entries, traverse paired operations and their labelled successors:

- Ordinary operations retain their execution order along each path.
- POP_JUMP_IF_FALSE and POP_JUMP_IF_TRUE can match despite opposite physical branch spelling, because edges are paired by **false** and **true** outcomes. Both variants pop their tested value.
- JUMP_IF_*_OR_POP instructions keep their distinct opcodes and taken/fallthrough roles. Their stack behavior cannot be confused with POP_JUMP.
- FOR_ITER keeps separate iteration and exhaustion edges.
- SETUP_LOOP keeps its body entry and unwind destination. A matching BREAK_LOOP
  unwinds the corresponding active loop. CONTINUE_LOOP keeps its resume
  destination, and POP_BLOCK remains a matched instruction.
- Return and raise are distinct terminal operations.

Maintain mappings in both directions. One meaningful operation cannot silently match several different operations on the other side. Revisited pairs close loops without repeatedly traversing them. There is no speculative graph-isomorphism search or combinatorial backtracking.

This accepts reordered blocks, noncyclic jump detours, and unreachable ordinary instructions after a terminal operation, while retaining operation/operand identity on every reachable path. It does not commute side-effecting operations, invent algebraic equivalences, merge duplicate meaningful blocks, or evaluate arbitrary expressions. The constant-only tuple rule above is the supported construction exception.

### Deliberately unsupported graph flow

If either code object contains the following, tier 3 returns inconclusive:

- SETUP_EXCEPT, SETUP_FINALLY or SETUP_WITH.
- END_FINALLY or WITH_CLEANUP.
- YIELD_VALUE.

Their implicit block-stack, exception or resumption edges require a richer model. Such code still has access to tiers 1 and 2. Rejecting an unsupported graph case is preferable to treating an exception handler as unreachable ordinary code.

## Cost and limits

The fast route does not construct canonical views or graph-matching tables. Decoded programs and nested code-pair outcomes are cached within one verification call, never across unrelated jobs.

After decoding (including jump-boundary lookups), normalization and graph traversal are approximately linear in instruction/edge count. Frozen-set fingerprint collisions are resolved by value comparison and bounded by the work budget. The current conservative limits are:

| Limit | Current value |
| --- | --- |
| Combined code/constant comparison nesting | 200 |
| Instructions per code object eligible for slower tiers | 250,000 |
| Shared additional-analysis/constant-matching work budget | 2,000,000 units per verification call |

Exceeding a limit returns inconclusive, not same. Large instruction streams can still pass tier 1. These are work bounds, not wall-clock timeouts for compilation or either decompiler.

The model assumes ordinary valid CPython bytecode. It is not a complete value-stack verifier. It deliberately excludes equivalence of bytecode introspection, tracing/profiling events, instruction timing, and asynchronous-interruption timing; addresses and debug metadata already differ during decompilation. It is not a general proof that two Python programs behave identically in every environment.

## Validation and initial corpus audit

Regression coverage includes positive and negative cases for all tiers: changed constants/names/operations, block reordering with branch polarity, side-effect ordering, short-circuit stack distinctions, terminal/dead code, nested functions, generator/exception restrictions, malformed targets and operands, transfer cycles, a 20,000-jump detour, size/nesting limits, mutable constants and typed frozen-set constants.

An initial audit of the 20 smallest scripts in the previously sampled real-script corpus accepted three pycdc outputs directly. The other 17 passed after uncompyle6 fallback, all through tier 1. The slower tiers are exercised by the structural regression fixtures; this small sample does not establish their acceptance gain or coverage over the full script base.

A targeted rerun on 2026-11-24 of the 15 scripts previously classified as closure-ordering cases accepted 14 through tier 2 using the current uncompyle6 fallback. One remained inconclusive with an unmatched instruction structure. This was a focused check, not a new full-corpus acceptance measurement.

Build and all six regression suites pass on Linux, including multi-level closures with mixed cells/freevars, parameters, reassignment, defaults and sibling functions. Negative closure fixtures cover wrong captures, unremapped dereferences, changed sibling logic, renamed/duplicate bindings, changed cell/free roles, unsupported capture construction and incoming jumps. Windows support remains configured but has not been executed in this environment.

## Large data expressions in the fallback

The native LiteralCompaction helper (worker/tools/literal_compaction.cpp) is active in the uncompyle6 route; no Python compaction module is bundled.
It identifies complete supported construction expressions of at least 384
bytecode bytes, replaces them with unique placeholder constants in temporary
code objects, and restores the rendered expressions after decompilation. Nested
code is handled recursively. Jumps and line offsets are relocated; expressions
with an incoming jump into their interior are left unchanged. No inspected code
is executed.

C++ builds the replacement expression tree, rewrites temporary code objects via the CPython C API, and restores string-token placeholders after uncompyle6 returns. Exact scalar constants use CPython's C-API repr; the helper does not evaluate inspected expressions. Marker prefixes are collision-checked, comments and unrelated quoted text are skipped, and depth/work limits bound preprocessing.

PythonTools::decompile owns candidate selection and uses the native verifier:
compact render -> restore -> compile/verify against original -> return if same.
On rendering/compilation/verification failure it tries the ordinary rendering,
which must independently pass the same verifier. Inputs with no replacements
use the ordinary result directly without duplicating a rejected comparison.
The Worker method accepts the already verified fallback buffer.

Tests cover large nested dictionaries, marker restoration, and ordinary-route
recovery after deliberately corrupted or failed restoration. A focused check
of item_ip_finalized.pyc (a9ea37b3.enc), previously exceeding the 120-second batch
limit, now passes tier 1. role_dress_finalized.pyc (5fff87d7.enc), which exposed
the tuple-folding issue, passes tier 2. Together those two fallback checks took
4.17 seconds with the native helper on this machine. This is not a full-batch acceptance measurement.
There is still no production wall-clock deadline for decompilation attempts.

## Embedded runtime

The interpreter is initialized once per worker. Standard-library and pinned decompiler sources are bundled and imported through an in-memory loader; sys.path is cleared. No external Python installation, site packages, extracted modules, temporary bytecode files or helper processes are required. The fallback package is imported only if needed.

Versions, checksums and licenses remain under lib/python_modules. The developer-only tools/generate_python_resources.py regenerates the checked-in resource header; ordinary CMake builds require neither Python 3 nor resource downloads.

## Background

Removing jump-only blocks and merging straight-line control flow are established compiler simplifications; see LLVM's [SimplifyCFG implementation overview](https://www.llvm.org/docs/doxygen/SimplifyCFGPass_8cpp_source.html). Our implementation is independent C++, restricted to the explicit Python 2.7 rules above. It does not link LLVM or import LLVM's broader optimization rules.

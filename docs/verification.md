# Compilation and staged native verification

`Worker::compile` uses embedded CPython **2.7.3**. Decompilation remains entirely in memory:

1. Validate the Python 2.7 container and obtain source from persistent pycdc.
2. Compile that source with CPython 2.7.3.
3. Run the C++ verifier, progressing through its tiers only as necessary.
4. If the result is different **or inconclusive**, decompile the original with bundled uncompyle6 3.2.6.
5. Compile and run the same staged verifier on the fallback source.
6. Publish source only after a `same` result. Otherwise throw an error requesting investigation, including the verifier's reason.

Tool errors (syntax errors, malformed bytecode, import errors and decompiler exceptions) propagate immediately. They are not ordinary comparison results. The surrounding process loop reports the failure and continues to the next job without publishing an intermediate artifact.

The implementation is in [verify.cpp](../worker/tools/verify.cpp), separated from the compiler/import adapter in [python_tools.cpp](../worker/tools/python_tools.cpp). It does not use uncompyle6's historical Python verifier.

## What the result means

[verify.h](../worker/tools/verify.h) exposes `VerificationResult` with a status, tier and reason:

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

It recursively compares nested code constants. Argument/local counts, flags, code names, variable binding layout, free/cell variables, and function docstrings remain significant. Module/class docstrings are checked through the actual instructions storing them, rather than assuming the first constant is always a docstring.

Constants retain their types. Floating and complex components retain their bit patterns. Frozen sets are matched using typed fingerprints followed by actual value comparison, so hashes are never sufficient to certify equality. Mutable or unsupported constants remain inconclusive: value equality alone cannot establish matching aliasing behavior.

## Tier 2: local normalization, retaining physical order

If tier 1 cannot match, build a canonical view that:

1. Skips NOP instructions.
2. Skips unconditional jumps whose destination is already the next instruction.
3. Treats JUMP_FORWARD and JUMP_ABSOLUTE alike when their canonical destinations match.
4. Relocates every explicit jump target through the skipped instructions.

The remaining operations must still match in physical order. This tier does **not** erase arbitrary jumps or forget where they go.

Exception, loop-block and generator instructions can pass this tier because their order and all explicit destinations still have to match. No exception-handler or generator-resumption graph is inferred or rearranged.

## Tier 3: reachable control-flow correspondence

If local normalization fails and both code objects use supported flow, create an instruction-level control-flow graph. Straight-line instruction chains represent the interiors of ordinary basic blocks; explicit block objects are unnecessary.

NOPs and unconditional jump chains become redirects to the next meaningful operation. A cached resolution pass follows each transparent instruction at most once. Jump-only cycles return inconclusive instead of disappearing.

Starting at both entries, traverse paired operations and their labelled successors:

- Ordinary operations retain their execution order along each path.
- POP_JUMP_IF_FALSE and POP_JUMP_IF_TRUE can match despite opposite physical branch spelling, because edges are paired by **false** and **true** outcomes. Both variants pop their tested value.
- JUMP_IF_*_OR_POP instructions keep their distinct opcodes and taken/fallthrough roles. Their stack behavior cannot be confused with POP_JUMP.
- FOR_ITER keeps separate iteration and exhaustion edges.
- Return and raise are distinct terminal operations.

Maintain mappings in both directions. One meaningful operation cannot silently match several different operations on the other side. Revisited pairs close loops without repeatedly traversing them. There is no speculative graph-isomorphism search or combinatorial backtracking.

This accepts reordered blocks, noncyclic jump detours, and unreachable ordinary instructions after a terminal operation, while retaining operation/operand identity on every reachable path. It does not commute side-effecting operations, invent algebraic equivalences, merge duplicate meaningful blocks, or fold arbitrary expressions.

### Deliberately unsupported graph flow

If either code object contains the following, tier 3 returns inconclusive:

- SETUP_LOOP, SETUP_EXCEPT, SETUP_FINALLY or SETUP_WITH.
- BREAK_LOOP or CONTINUE_LOOP.
- POP_BLOCK, END_FINALLY or WITH_CLEANUP.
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

Build and all three regression suites pass on Linux. Windows support remains configured but has not been executed in this environment.

## Embedded runtime

The interpreter is initialized once per worker. Standard-library and pinned decompiler sources are bundled and imported through an in-memory loader; sys.path is cleared. No external Python installation, site packages, extracted modules, temporary bytecode files or helper processes are required. The fallback package is imported only if needed.

Versions, checksums and licenses remain under third_party/python_modules. The developer-only tools/generate_python_resources.py regenerates the checked-in resource header; ordinary CMake builds require neither Python 3 nor resource downloads.

## Background

Removing jump-only blocks and merging straight-line control flow are established compiler simplifications; see LLVM's [SimplifyCFG implementation overview](https://www.llvm.org/docs/doxygen/SimplifyCFGPass_8cpp_source.html). Our implementation is independent C++, restricted to the explicit Python 2.7 rules above. It does not link LLVM or import LLVM's broader optimization rules.

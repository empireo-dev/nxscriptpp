# Decompilation and bytecode verification

Decompilers propose Python source. Embedded CPython 2.7.3 compiles each
candidate, and the native verifier compares the result with the input
bytecode. The worker executes the bundled support code and inspects the
game scripts as bytecode and source.

## Choosing a source candidate

The worker tries pycdcplus first. The adapter loads each script from memory
into a fresh module and resets the decompiler’s shared state around each call.
The initial render uses the default layout. When pycdcplus reports an
alternative, the worker can test other layouts, including changing the layout
of a single function identified by the verifier. Scoped retries are bounded.
Every candidate must pass verification for the whole module.

If the pycdcplus route produces no accepted candidate, the worker tries
uncompyle6. The fallback loads its modules and installs its patches lazily.
The patches preserve typed string literals and correct the parser’s handling
of shared continuations after exception handlers. The fallback can compact
large constant expressions in a temporary code object to reduce parser work.
It restores the expressions in the source before recompiling and verifying
against the original input. If the compact route fails, the ordinary render
gets its own comparison.

The decompilation path also recognizes a specific malformed branch in
`read_audio_base64` in `UgcManager.pyc`. It matches the instruction bytes and a
code fingerprint before repairing a working copy. Both backends verify
against that copy, and accepted source records the repair. Raw extraction
and opcode conversion preserve the original representation.

## What the verifier compares

The verifier compares code objects recursively, including nested functions
and typed constants. It resolves operands to their meanings, so constant and
name table positions can differ. The comparison ignores filenames and line
numbers.

| Tier | Comparison |
| --- | --- |
| Quick | Match logical instructions in order, their operands, and their jump targets. |
| Medium | Keep instruction order and normalize supported differences, including no-ops, trivial jumps, closure capture positions, and supported constant tuple construction. |
| Smart | Pair reachable instructions by control-flow edges. It can match reordered blocks, while requiring corresponding operations, operands, and branch outcomes. |

Smart handles ordinary branches and supported loops. Implicit exception,
cleanup, and generator flow use the ordered tiers. Unsupported cases and work
limits can leave a comparison inconclusive. The worker accepts only a match.

## Embedded runtime

Each worker initializes CPython when first needed. The compressed module
bundle includes the selected standard library and pure-Python fallback
dependencies. The bootstrap installs an in-memory importer and clears
`sys.path`, keeping the runtime independent of locally installed Python
packages. Normal builds use the checked-in bundle. Regenerate it after
editing embedded Python sources with `python3 tools/generate_python_resources.py`.

[Candidate selection](../../src/worker/worker.cpp) · [Verifier](../../src/worker/tools/verify.cpp) ·
[Fallback adapter](../../src/worker/tools/python_tools.cpp) · [Embedded modules](../../lib/python_modules)

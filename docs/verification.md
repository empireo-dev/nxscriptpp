# Compilation and verified decompilation

`Worker::compile` uses the embedded CPython **2.7.3** compiler. `Worker::decompile` uses the following flow, entirely in memory:

1. Decode/validate the Python 2.7 container.
2. Ask persistent pycdc to produce source.
3. Compile that source with CPython 2.7.3 and compare its code objects with the original using the **native C++ verifier**.
4. On a completed negative comparison, decompile the original with bundled uncompyle6 3.2.6.
5. Compile and verify the fallback output using the same verifier.
6. Return source only after verification succeeds. A second mismatch throws an error requesting investigation.

Tool errors (including compiler syntax errors, malformed bytecode, Python import errors and decompiler exceptions) propagate immediately. They are not classified as completed negative comparisons. The surrounding worker process catches the exception, reports failure, and continues with subsequent jobs. No partial source or intermediate artifact is published.

## What native verification checks

The implementation is in `worker/tools/python_tools.cpp`; it does not use the Python verifier. The installed uncompyle6 3.2.6 verifier has inconsistent mode guards and incomplete instruction/operand checks, so relying on its return value would be unsafe.

The native comparison checks argument/local counts, flags, code names, local/free/cell variable names, observable docstrings, and the instruction sequence. It recursively checks nested code constants. Each operand is compared according to its meaning: constant value, referenced name/local/closure variable, scalar argument, or destination instruction index for absolute/relative jumps. Constant types are preserved; floats and complex components preserve their bit patterns.

It ignores filenames, source line tables, first line numbers, stack-size metadata, constant/name table indices, and the physical EXTENDED_ARG representation. Thus different serialization, debug data, or constant-pool order need not cause a mismatch. Undefined opcodes, truncated operands and invalid jump destinations throw.

This is a **conservative normalized-instruction comparison**, not a general proof of program equivalence. Equivalent rewrites that change instruction structure (such as different control-flow arrangements or constant-folding strategies) can still fail. There is no weak/syntax-only success mode, no execution-based verification, and no relaxation after the fallback fails. A failure therefore means the output was not accepted, rather than proving a particular decompiler bug.

## Embedded runtime and packaging

The Python interpreter is initialized once per worker when needed. Standard-library and pinned decompiler source resources are bundled in the executable and imported through an in-memory loader; `sys.path` is cleared. No external Python installation, site packages, runtime module extraction, temporary `.pyc`, or helper process is needed.

The fallback package is imported only if the first comparison fails. Its source archive, dependency versions, checksums, and licenses are under `third_party/python_modules`. The developer-only `tools/generate_python_resources.py` regenerates the checked-in resource header. Ordinary CMake builds require neither Python 3 nor a network download for these resources.

Compilation/decompilation/native-verification integration tests and stock-interpreter comparisons have been run on Linux. Windows source/configuration support is retained but has not been executed in this environment.

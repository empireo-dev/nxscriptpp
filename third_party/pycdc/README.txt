pycdc / Decompyle++
==================

Upstream: https://github.com/zrax/pycdc
Revision: b4289760970dbc399684f1e155ec6d1ea1cc787e
Archive SHA256: d7d8c53d37a1a586097145b532fca02535db2f2f0999b3b1e910133c9941bf31
Archive size: 373111 bytes. Unpacked file contents: 1793998 bytes.
License: GNU GPL version 3; LICENSE and all upstream notices are retained.

The unmodified source archive is kept in the repository. CMake extracts it
locally and builds Pycdc::Pycdc as a static library containing the loader and
AST decompiler. No pycdc/pycdas executable is built or launched.

patches.cmake applies the following embedding changes to build-tree sources:
- Add a memory-reader entry point for .pyc input.
- Throw on truncated reads instead of terminating the worker process.
- Reset decompiler globals between scripts, including after exceptions.
- Model Python 2.7 closure cell loads/tuple consumption before default arguments;
  closure_patches.cmake checks capture bindings and rejects unsupported shapes.
- Check AST block-stack top/pop operations and throw on underflow instead of
  aborting the worker; the normal verified fallback handles the failure.
- Restore Python 2.7 decorated class declarations instead of expression placeholders.
- Preserve the next real instruction after a returning branch in Python 2.7.
- Preserve explicit relative import levels and local/global/cell from-import bindings.
- Use actual branch edges when folding Python 2.7 tested conditions; retain
  common elif-chain joins so returning alternate arms preserve shared cleanup.
- Preserve Python 2.7 value-producing Boolean expressions with expression joins.
- Retain actual break keywords during loop-block cleanup.
- Keep a sole None expression in a Python 2.7 lambda instead of emitting pass.
- Preserve numeric constant types, floating precision, component sign bits and
  negative-literal precedence; see docs/numeric_rendering.md.
  numeric_patches.cmake reapplies the checked-in numeric templates idempotently.

The worker retains its adapter and the library stays resident. Module data,
intern tables and ASTs are per-script. Calls within one process must remain
single-threaded. The worker recompiles and verifies decompiled output before
accepting it. The upstream archive and its checksum remain unchanged.

Brief repair history and uncompyle6 audit targets: docs/pycdc_patches.md.

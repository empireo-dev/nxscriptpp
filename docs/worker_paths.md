# Encryption/decryption path contract

Worker methods transform buffers and return `WorkerResult`: bytes, an output-relative path, and an optional error. `worker/job_io.cpp` owns file reads, dispatch, and atomic output publication. Worker has no dependency on WorkerJob or filesystem I/O.

The root `keys.h` holds the rotor key, XOR value/length, and archive hash seed. The rotor is created lazily and reused across independent files. Decryption of a bare marshal entry bypasses the wrapper.

## Decrypt

1. Require the encrypted wrapper prefix `1D 04` or `15 23`, then rotor-decrypt, zlib-inflate, XOR the first 128 bytes, reverse. The documented bare-marshal bootstrap exception starts with `63` and bypasses the wrapper; its marshal structure is still validated.
2. Read the module's original `co_filename` to recover its script path.
3. Use the encrypted file's parent relative to the input root as the output subtree.
4. Replace all code-object filenames with that relative encrypted folder, or an empty string for a flat input. This is an **untagged folder path**, as requested.
5. Return a Python 2.7 `.pyc` buffer and the recovered `.pyc` output path.

For example, `in/pkg/hash.enc` containing `ui/item.py` produces `out/pkg/ui/item.pyc`. Its code-object filenames now contain `pkg` rather than `ui/item.py`.

## Encrypt

1. Read the input `.pyc` (or bare marshal), interpreting its module filename as the saved encrypted folder. An empty string means the flat output root.
2. Derive the script path from its input-relative path, removing the saved folder prefix when present. A single-file `--path` overrides this derivation.
3. Use a `.py` script suffix, and bake that archive-relative source path into all code-object filenames, with backslash separators.
4. Reverse, XOR the first 128 bytes, zlib-compress at maximum compression (producing the documented `1D 04` prefix with the current key), rotor-encrypt.
5. Return an `.enc` buffer in the saved folder. Its filename is the original NeoX MurmurHash3 entry ID, computed from the `.nxs` path (with the original `lib/` prefix exception).

Thus encrypting the previous output tree recreates `out/pkg/<entry-id>.enc`, with `ui\\item.py` baked into the payload. Without saved folder metadata, encryption writes all entries directly into the output root.

Because metadata is deliberately untagged, a nonempty module filename is treated as a saved folder; it is not interpreted as an ordinary compiler source filename by this stage. Standalone compilation produces a clean buffer with empty code filenames; pack will use the same convention before its final encryption stage.

Paths must be portable and relative. Traversal, absolute paths, Windows device names, and invalid components are rejected. Publication also checks that the resolved destination stays inside the output root. Existing regular output files are skipped unless overwrite is enabled.

## Failure artifacts

These single-command operations return an empty buffer and an error on failure. They do not save partially decrypted/encrypted data. Pack/unpack remain drafts: retaining their last successful stage and writing it under a per-run `_failed`, `_failed_1`, etc. tree is deferred until those flows are implemented.

## Obfuscate and deobfuscate

These Worker methods consume buffers and return transformed `.pyc` buffers without consulting or rewriting baked-in filenames. Existing Python 2.7 headers, including timestamps, are preserved. Bare marshal input receives a default header.

The external I/O dispatcher uses exactly the input-relative path for both commands, preserving the input tree and filename. Undefined opcodes and malformed streams return an error with no intermediate artifact to publish.

## Compile and decompile

Compilation uses embedded CPython 2.7.3 with inherited future flags disabled and no execution of the compiled source. It emits a default `.pyc` header and empty code filenames, reserving baked archive paths for encryption. The input-relative output name receives a `.pyc` extension.

Decompilation uses the verified pycdc/fallback flow described in [verification.md](verification.md). Its output uses the input-relative name with a `.py` extension, ignoring baked paths. Tool failures and a failed second verification throw; the process loop reports the job failure and does not publish an intermediate artifact.

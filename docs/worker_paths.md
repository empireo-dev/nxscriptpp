# Encryption/decryption path contract

Worker methods transform buffers and return `WorkerResult`: bytes, an output-relative path, and an optional error. `worker/job_io.cpp` owns file reads, dispatch, and atomic output publication. Worker has no dependency on WorkerJob or filesystem I/O.

The root `keys.h` holds the rotor key, XOR value/length, and archive hash seed. The rotor is created lazily and reused across independent files. Decryption of a bare marshal entry bypasses the wrapper.

## Decrypt

1. Rotor-decrypt, zlib-inflate, XOR the first 128 bytes, reverse.
2. Read the module's original `co_filename` to recover its script path.
3. Use the encrypted file's parent relative to the input root as the output subtree.
4. Replace all code-object filenames with that relative encrypted folder, or an empty string for a flat input. This is an **untagged folder path**, as requested.
5. Return a Python 2.7 `.pyc` buffer and the recovered `.pyc` output path.

For example, `in/pkg/hash.enc` containing `ui/item.py` produces `out/pkg/ui/item.pyc`. Its code-object filenames now contain `pkg` rather than `ui/item.py`.

## Encrypt

1. Read the input `.pyc` (or bare marshal), interpreting its module filename as the saved encrypted folder. An empty string means the flat output root.
2. Derive the script path from its input-relative path, removing the saved folder prefix when present. A single-file `--path` overrides this derivation.
3. Use a `.py` script suffix, and bake that archive-relative source path into all code-object filenames, with backslash separators.
4. Reverse, XOR the first 128 bytes, zlib-compress, rotor-encrypt.
5. Return an `.enc` buffer in the saved folder. Its filename is the original NeoX MurmurHash3 entry ID, computed from the `.nxs` path (with the original `lib/` prefix exception).

Thus encrypting the previous output tree recreates `out/pkg/<entry-id>.enc`, with `ui\\item.py` baked into the payload. Without saved folder metadata, encryption writes all entries directly into the output root.

Because metadata is deliberately untagged, a nonempty module filename is treated as a saved folder; it is not interpreted as an ordinary compiler source filename by this stage. Compilation/pack flows must provide the corresponding clean buffer when implemented.

Paths must be portable and relative. Traversal, absolute paths, Windows device names, and invalid components are rejected. Publication also checks that the resolved destination stays inside the output root. Existing regular output files are skipped unless overwrite is enabled.

## Failure artifacts

These single-command operations return an empty buffer and an error on failure. They do not save partially decrypted/encrypted data. Pack/unpack remain drafts: retaining their last successful stage and writing it under a per-run `_failed`, `_failed_1`, etc. tree is deferred until those flows are implemented.

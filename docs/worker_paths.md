# Encryption/decryption path contract

Worker methods transform buffers and return `WorkerResult`: bytes, an output-relative path, an optional error, the failing stage/category, and the kind of diagnostic buffer. `worker/job_io.cpp` owns file reads, dispatch, and atomic output publication. Worker has no dependency on WorkerJob or filesystem I/O.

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

## Obfuscate and deobfuscate

These Worker methods consume buffers and return transformed `.pyc` buffers without consulting or rewriting baked-in filenames. Existing Python 2.7 headers, including timestamps, are preserved. Bare marshal input receives a default header.

The external I/O dispatcher uses exactly the input-relative path for both commands, preserving the input tree and filename. Undefined opcodes and malformed streams return an error with no intermediate artifact to publish.

## Compile and decompile

Compilation uses embedded CPython 2.7.3 with inherited future flags disabled and no execution of the compiled source. It emits a default `.pyc` header and empty code filenames, reserving baked archive paths for encryption. The input-relative output name receives a `.pyc` extension.

Decompilation uses the verified pycdc/fallback flow described in [verification.md](verification.md). Its output uses the input-relative name with a `.py` extension, ignoring baked paths. Tool errors select fallback. If both tools produce compilable source but neither passes verification, the final rejected source goes into `_unverified` as described below. Other failures produce an error without a standalone intermediate.

## Pack and unpack

Both compound methods contain their own full sequence and call the persistent tools directly; they do not delegate to the standalone Worker command methods.

- `pack`: CPython 2.7.3 compile -> native opcode obfuscation -> path baking, reverse, mask, zlib compression and rotor encryption. Compilation leaves filenames empty. The input-relative `.py` path (or single-file `--path`) becomes the baked archive path; encrypted output is flat.
- `unpack`: rotor decryption, inflation, unmask and reverse -> native opcode restoration -> pycdc source -> recompile/native verify -> uncompyle6 and its recompile/native verification when needed. The uncompyle6 stage includes the existing large-literal workaround. The original encrypted folder prefixes the recovered source path, exactly as for decrypt, with a `.py` suffix.

`in/archive/hash.enc` containing `ui/item.py` unpacks to `out/archive/ui/item.py`. Packing that source tree bakes `archive/ui/item.py` and creates a flat encrypted entry. Source text does not carry the untagged `co_filename` folder metadata used by the separate decrypt/encrypt bytecode round trip; pack does not invent source metadata or infer archive boundaries from directory names.

## Failure artifacts

The master reserves one tree per applicable category before dispatch. It creates `_failed` and/or `_unverified` if available, otherwise `_failed_1`, `_failed_2`, etc., independently for each category. Existing files, directories and symlinks with these names are preserved. All workers use the same reserved roots; empty reserved roots are removed when the master is destroyed.

`_failed` is for pack/unpack tool errors, refusals, exceptions or terminal process crashes. Worker retains the latest **completed** stage product in memory. An incomplete stage never replaces it. The I/O layer publishes that buffer at the recovered script-relative path with a `.pyc` extension:

| Command | Failing stage | Saved product |
| --- | --- | --- |
| pack | compile | None: no stage succeeded |
| pack | obfuscate | Compiled stock `.pyc` |
| pack | encrypt | Obfuscated `.pyc` |
| unpack | decrypt | None: no stage succeeded |
| unpack | deobfuscate | Decrypted obfuscated `.pyc` |
| unpack | decompile, compile generated source, or verify | Restored stock `.pyc` |

`_unverified` is for unpack **and standalone decompile** when both backends produced compilable candidates and both were rejected by native verification. It stores the final rejected uncompyle6 candidate as `.py`, retaining its source tree. It does not also save a `_failed` intermediate. A tool error on either route, or skipping pycdc after a crash, means this dual-rejection condition has not been established: report an ordinary failure, with a last-good artifact only for unpack. Standalone commands never write `_failed` intermediates.

For example, a terminal decompiler error on `in/archive/hash.enc` containing `ui/item.py` saves `_failed/archive/ui/item.pyc`. Dual verification rejection saves `_unverified/archive/ui/item.py`. Standalone `decompile in/pkg/item.pyc` saves `_unverified/pkg/item.py` on dual rejection, ignoring the baked path.

Artifact publication never overwrites another artifact. Colliding recovered paths receive a job-ID suffix, and a further counter if needed. `ResultWire` carries the precise artifact path separately from the normal output path. Failed/unverified jobs remain failed results and cause a nonzero CLI exit. Existing normal output files produce `skipped=true` unless overwrite is enabled.

A hard process death destroys its in-memory checkpoint. The master first retries pycdc deaths through uncompyle6 for decompile/unpack. For a terminal pack/unpack crash after a completed stage, one replacement process rereads the original input, rebuilds the last-good bytecode, and stops before the crashed stage to save it. It does not re-enter a crashed decompiler just to recover an artifact. Recovery itself is bounded; another crash is reported without an artifact. See [multiprocess_tutorial.md](multiprocess_tutorial.md#8-failure-handling-and-shutdown).

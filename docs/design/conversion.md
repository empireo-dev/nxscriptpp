# Script conversion and file output

`Worker` transforms buffers and returns bytes, an output-relative path, and
status. `execute_job` owns file I/O and dispatch. Keeping those responsibilities
separate lets compound operations pass bytecode between stages in memory and
lets tests exercise each transform directly.

## NeoX entries and script paths

`unpack` can get entries directly from NXPK archives. The archive adapter
resolves duplicate IDs by game mount priority and plans reads in archive
offset order, grouping nearby entries into ranges of up to 32 MiB when
possible. A single reader checks and decodes entries with `npk::core`
before handing them to the worker pool. Workers identify script payloads
from their contents and use the normal script conversion stages.
The build pins the bundled core in `lib/npkextpp/SOURCE.json`.

Decryption removes the NeoX wrapper and validates the marshaled Python 2.7
code object. The wrapper combines a rotor transform, zlib, a partial mask,
and byte reversal. Bare marshaled entries take a separate input path and
still receive structure validation. Wrapped payloads are expanded with a
64 MiB cap.

`decrypt` reads the source path from the module’s `co_filename` and uses it
to choose the output path. It replaces the code objects’ filenames with the
relative folder that held the encrypted entry. That replacement field is
empty for a flat input. `encrypt` reads the field as a destination folder and
takes the script path from the bytecode file’s path on disk, stripping the
saved folder prefix when present. It stores that script path in the code
objects and derives the encrypted entry name from the NeoX path hash.

`compile` writes empty code filenames. `pack` embeds the source path and
writes a flat set of encrypted entries. `unpack` recovers the folder tree as
source. In a decrypted bytecode tree, the path on disk identifies the script
and the field inside the `.pyc` identifies the encrypted-entry folder. The
conversion to source drops that second piece of information.

With an archive output, `pack` resolves the existing entry IDs and recovers
their embedded paths before dispatching the normal pack jobs into a staging
directory. Once all jobs succeed, a single call to the NXPK core replaces
the entries, keeping their original archive codec settings and verifying the
written data. This keeps compilation failures away from the archive and
serializes changes to its table of contents.

## Opcode conversion

The marshal reader records the instruction bytes, line table, and filename
fields for every nested code object. It validates the container before
replacing those fields. Other marshaled data is carried through.

Decoding maps both single NeoX opcodes and fused instruction groups to
standard Python 2.7 instructions. It resolves jump destinations to instruction
indices before choosing instruction widths. This keeps jumps stable when an
instruction expands or needs an `EXTENDED_ARG` prefix. The encoder can fuse
supported instructions again. Jump destinations and source-line boundaries
limit which instructions can be fused. Both directions relocate offsets
when the layout changes and preserve an existing Python 2.7 file header.

## File output

Embedded script paths are checked as portable relative paths. The file writer
also resolves the destination against the output root before creating the
file. It writes to a temporary file beside the destination and publishes the
result only after a successful write. With overwrite enabled, it renames the
completed file over the destination. With overwrite disabled, it uses a hard
link to publish without replacing a file that appeared during the write.

For compound jobs, each successful bytecode stage replaces the in-memory
checkpoint. A failed stage can return that checkpoint for inspection.
`decompile` and `unpack` can also keep the final source candidate when both
decompilers produce compilable source that verification rejects. Those
outcomes still count as failed jobs.

[Transforms and path handling](../../src/worker/worker.cpp) ·
[Opcode conversion](../../src/worker/tools/opcode.cpp) ·
[Marshal reader](../../src/worker/tools/marshal.cpp) · [File publication](../../src/worker/job_io.cpp)

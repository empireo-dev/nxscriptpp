# Handoff to the next pycdcplus agent

The next task is to reproduce the owner's newly failing script on Windows and
fix the smallest proven cause. Ask for the original `.enc` or stock `.pyc`, the
command and complete error, and the executable or revisions used. The sample
was reported after the last Ubuntu corpus sweep. Its bytes and failure mode
have yet to be confirmed. The existing corpus was fully verified through
pycdcplus in that sweep. Treat any future CN/TW client as a separate input set
and confirm that extraction and opcode restoration work before counting
decompiler failures.

## Repositories and Windows setup

Clone `empireo-dev/nxscriptpp` and `empireo-dev/pycdcplus` side by side. The
starting app revision for this handoff was `7e0dadf`. The bundled fork code is
`07e71f8`. Check `lib/pycdc/SOURCE.json` for the current pin.
Make decompiler repairs in the fork. The app owns NeoX decoding, candidate
selection, CPython 2.7.3 compilation, native verification, uncompyle6 fallback,
and worker recovery. The fork's history and `PATCHES.md` record the existing
fixes. Its `docs/notes/python27-reconstruction.md` maps the parser and documents
the failure patterns worth recognizing.

From `nxscriptpp` in a Windows x64 Visual Studio developer shell, configure
against the sibling checkout so local fork edits are picked up by the app.

```powershell
cmake --preset build-win -DNXSCRIPTPP_BUILD_TESTS=ON "-DNXSCRIPTPP_PYCDCPLUS_SOURCE_DIR=$PWD/../pycdcplus"
cmake --build --preset build-win --parallel 4
ctest --test-dir out/build-win --output-on-failure
```

The app goes to `out/bin-win/nxscriptpp.exe`. `build-win-debug` has its own
cache and output tree. The app embeds CPython 2.7.3. Python 3 is used by
developer scripts such as the bundler. [Windows build guide](../../BUILDING.md)

## Diagnose a single file

1. Reproduce with `nxscriptpp unpack` or `decompile` in a fresh output folder.
   Save the error and any artifacts. `_failed` holds the last completed
   pack/unpack stage when a tool fails. `_unverified` can contain rejected
   source, including for standalone `decompile`. A preserved candidate is a
   debugging input. If starting from `.enc`, run `decrypt` and then
   `deobfuscate` separately to save stock Python 2.7 bytecode. [Pipeline](../pipeline.md)
2. Build the fork standalone for `pycdas` (raw disassembly) and `pycdc` (default
   render). Use their `-o` option to save output, especially in Windows
   PowerShell, where redirection can change the encoding. Enable the fork's
   `ENABLE_BLOCK_DEBUG` and `ENABLE_STACK_DEBUG` CMake options for an offset,
   block, and saved-stack-depth trace. The app may try alternate layouts and
   fallback after a standalone default render fails.
3. Check an individual candidate with the app's `verify_candidate` tool. It
   uses embedded CPython 2.7.3 and the production verifier and reports the
   comparison status, tier, and failing code scope when available. For a
   bytecode diff, compile that candidate with `nxscriptpp compile` and run
   `pycdas` on the two `.pyc` files. Start at the indicated nested function.
   Compare resolved constants and names, branch destinations, and stack
   effects. Offsets and pool indices alone are weak evidence. [Candidate verifier](../../tools/audit/README.md#check-one-candidate-on-windows-or-linux)
4. Separate a malformed input or decoder issue, a decompiler error or crash,
   invalid generated syntax, a real bytecode difference, and an inconclusive
   comparison. An `uncompyle6` candidate that verifies is a useful reference
   for the intended scope. Both `different` and `inconclusive` require another
   candidate. Add a narrowly proven normalization only if the verifier is
   the cause. [Decompilation and verification design](../design/decompilation.md)

The worker can fall back after a pycdc exception, invalid rendered source,
or a failed comparison. If the worker process dies in the pycdc stage,
the master replaces it and retries that job with pycdc bypassed. A successful
`unpack` can therefore hide a direct pycdc failure. For fork regressions,
check the backend that produced the accepted output. [Worker recovery](../design/execution.md)

Two past investigations are worth keeping in mind. The large constant-table
timeout was in uncompyle6's parser. `src/worker/tools/literal_compaction.cpp`
now substitutes a marker in a working code object, restores the original
literal source after rendering, and leaves verification against the original
in place. The ordinary fallback render remains available. The final corpus
outlier, `UgcManager.pyc`, had an original branch that reached the same join
with different stack heights. Both the reference decoder and nxscriptpp
restored those bytes. The worker repairs one jump operand only when the
function's bytes and fingerprint match, and marks the accepted source.
Raw extraction preserves the bytes. If the new script looks malformed,
compare decoder outputs and establish the expected stack behavior before
considering any input repair.

## Validate and integrate a fix

Build a small CPython 2.7.3 reproduction that fails before the patch. For
decompiler behavior, `tests/pycdc_test.cpp` and `tests/branch_test.cpp` have
compile → decompile → verify fixtures. For a new verifier equivalence, use
`tests/verify_test.cpp` and include a near miss that must still reject. Follow
the reduced case with the original script, all native tests, and previously
passing inputs that exercise the same family. A common branch fix can recover
one script while moving an already correct loop boundary in another. Prefer
targeted failure groups and known-good checks while iterating. Keep corpus
data and generated files outside Git.

Commit each independent decompiler fix in `pycdcplus`. Once ready, refresh
the app's archive from the committed fork with
`py -3 tools/update_pycdcplus.py --source ../pycdcplus --revision HEAD`. Commit
the app-side pin, archive, and any integration fixtures in `nxscriptpp`.
Clear `NXSCRIPTPP_PYCDCPLUS_SOURCE_DIR` and validate the bundled build too.
The Linux corpus audit can capture candidates, distinguish the backend used,
and rerun failure subsets. Its inputs use local paths, so recreate manifests
against the new corpus location. [Corpus audit](../../tools/audit/README.md)

GitHub Actions supports artifact-only manual runs for both platforms. Keep
v0.9 unpublished until the owner requests release. A version-tag push
triggers publishing after both platforms pass.

# pycdcplus migration — 2026-11-25

The decompiler repairs are now source commits in the independent
[pycdcplus fork](https://github.com/empireo-dev/pycdcplus).
The fork starts at exactly the previously bundled upstream revision,
`b4289760970dbc399684f1e155ec6d1ea1cc787e`.

## Transferred commits

| Order | Commit | Repair |
| --- | --- | --- |
| 1 | `a44ca7580183` | Read pyc modules from memory-backed data |
| 2 | `2ade42ad178d` | Throw on truncated reads and validate buffer lengths |
| 3 | `b512e78e640f` | Expose reset of per-script decompiler state |
| 4 | `bb2b76c3fc82` | Render numeric constants without losing type or precision |
| 5 | `439bff3588c3` | Model Python 2.7 closure captures before default arguments |
| 6 | `fd9aff8d98ee` | Reject empty AST block stack accesses with exceptions |
| 7 | `a9a0c00fbde3` | Reconstruct Python 2.7 decorated class declarations |
| 8 | `91a1104ab01e` | Preserve real instructions after conditional returns |
| 9 | `52a153688a89` | Preserve Python 2.7 relative import levels |
| 10 | `29d5a4c4711c` | Retain local global and closure from-import bindings |
| 11 | `ea546cdc2f84` | Fold tested conditions using actual Python 2.7 branch edges |
| 12 | `f81b5d7d0ff8` | Retain terminal elif alternate arms and common joins |
| 13 | `a76be4b39c15` | Reconstruct value-producing Python 2.7 short circuits |
| 14 | `05ec1d17e106` | Preserve real break statements during loop cleanup |
| 15 | `cbce9a4f247b` | Preserve the sole None expression in Python 2.7 lambdas |

Two further commits expose the `Pycdc::Pycdc` static-library target with optional
standalone command-line tools, and add the fork README and PATCHES.md ledger.
The bundled fork revision is `3838a8a2c966fcd36dd6f53839e8868453913f9c`.

The transfer mechanically replayed the existing CMake transformations, partitioned
by behavior, and checked every resulting upstream source file against the
previously tested extracted build. The files match byte-for-byte; the numeric
helper header was copied exactly. The numeric commit also records its C++17
requirement. No new exception-handler algorithm or verifier relaxation was added.

## nxscriptpp integration

`lib/pycdc/SOURCE.json` records a pinned, locally bundled archive of the
fork, generated using `git archive` from the committed tree. The fork retains
upstream license notices, authorship and Git history. The stock archive, source
patch scripts, replacement templates and old patch generator were removed.
CMake builds the fork's library directly. Ordinary builds need neither Git nor a
network download for this dependency, and do not need a sibling clone.

For development against the checkout:

```sh
cmake --preset build -DNXSCRIPTPP_PYCDCPLUS_SOURCE_DIR=/path/to/pycdcplus
cmake --build --preset build --parallel 1
```

After committing changes in pycdcplus, refresh the bundled dependency:

```sh
python3 tools/update_pycdcplus.py --source /path/to/pycdcplus --revision HEAD
cmake --preset build -DNXSCRIPTPP_PYCDCPLUS_SOURCE_DIR=
cmake --build --preset build --parallel 1
```

The helper updates the archive and source pin without committing or pushing.
Commit the nxscriptpp dependency update together when ready. The blank override
returns to the bundled snapshot instead of the development checkout.

## Responsibilities retained here

The nxscriptpp adapter still handles its process-local session reset, bytecode
validation and output buffers. Compilation, native verification, uncompyle6,
worker recovery, regression tests and all benchmark infrastructure remain in
nxscriptpp. Historical audit artifacts and their source hashes are untouched.
New audit runs link the fork's library and hash the actual compiled fork source,
including checkout edits when using the development override.

## Migration validation

- All 54 native source/header/opcode files in the bundled snapshot match the
  fork checkout and the actual nxscriptpp extracted dependency sources.
- The fork's standalone static library, pycdc and pycdas build successfully.
- nxscriptpp builds against the local archive; all nine CTest suites pass.
- A one-worker, five-input integration audit matches every pre-migration outcome:
  two direct successes, two fallback successes (one after a real native crash),
  and one deliberate verification rejection. Monitored peak group RSS: 36.11 MiB.
- The development-checkout override configures with command-line tools disabled.
- Rebundling the pinned commit reproduces identical archive and pin bytes.

Linux was built/tested; Windows was not run. No full corpus rerun was needed for
this source-identical migration. Commits were created only in pycdcplus;
nxscriptpp changes remain uncommitted. The fork commits are local, not pushed.

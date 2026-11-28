# Failure-focused decompilation audits

## Check one candidate on Windows or Linux

Build the optional `verify_candidate` target with `NXSCRIPTPP_BUILD_TESTS=ON`.
For example, in a Windows x64 Visual Studio developer shell:

```powershell
cmake --preset build-win -DNXSCRIPTPP_BUILD_TESTS=ON
cmake --build --preset build-win --target verify_candidate
.\out\bin-win\tests\verify_candidate.exe original.pyc candidate.py
```

On Linux use the `build` preset and `./out/bin/tests/verify_candidate`.
Pass a stock, deobfuscated Python 2.7 `.pyc` and one `.py` candidate. The
tool compiles the candidate with the embedded CPython 2.7.3 runtime and prints
the production verifier's status, tier, reason, and best available failing
code scope. Exit codes are `0` for a verified match, `1` for `different` or
`inconclusive`, and `2` for usage, read, bytecode, or compilation errors.
The tool compares the original as supplied. The worker's narrowly matched
input repair and its decompiler retries take place in the full pipeline.

For a direct look at the fork's output, build its standalone tools with Ninja
from the same developer shell and use their output-file options.

```powershell
cmake -S ../pycdcplus -B out/pycdcplus-probe -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build out/pycdcplus-probe --parallel 4
.\out\pycdcplus-probe\pycdas.exe --pycode-extra -o original.dis original.pyc
.\out\pycdcplus-probe\pycdc.exe -o candidate.py original.pyc
```

Add `-DENABLE_BLOCK_DEBUG=ON -DENABLE_STACK_DEBUG=ON` at configure time for a
parser trace. If the default standalone output contains non-ASCII source and
has no encoding declaration, add the UTF-8 declaration the worker normally
adds before verification. The worker can also try alternate render layouts.

## Linux corpus audits

Run from the repository root after building with CMake. These Linux developer
tools compile a diagnostic executable from the project's existing objects and
copies of the driver sources. They do not edit production sources or execute
the inspected game scripts. Verification rules stay unchanged.

## Sample and baseline

```sh
python3 tools/audit_decompilation.py sample \
  --corpus /path/to/unpacked/script/_unnamed --count 10000 \
  --output out/build/audits/sample.json
python3 tools/audit_decompilation.py run \
  --manifest out/build/audits/sample.json --work-dir out/build/audits/baseline
```

Sampling balances ten file-size deciles and uses a fixed seed. Every encrypted
input is hashed. A manifest can include an earlier sample, preserving regression
anchors while adding new files. A work directory must be new to prevent old
outputs from affecting results.

The default pipeline uses the actual master/worker dispatch and crash recovery.
Logs retain each backend's verification outcomes and exceptions. Preparation
errors, memory limits, timeouts and crashes remain distinct from semantic
verification rejection.

## Memory bounds

Defaults are two workers, a 768 MiB inherited address-space limit per process,
a 1536 MiB process-group RSS watchdog, and recycling after 32 completed jobs per
worker. `--stage-timeout 300` bounds backend processing; native verification is
excluded from that timer. Limits are audit-only and
recorded in `run.json`, along with monitored peak group RSS.

Resource exhaustion is logged without allocating another error string. The
audit worker exits so the existing master can replace it; this prevents a
memory-starved interpreter from poisoning later jobs. A pycdc-stage exit uses
the existing forced-fallback retry. Resource-limited results belong to the
`incomplete` set and are not proof of incorrect decompilation.

Use `--workers`, `--memory-mib`, `--total-memory-mib`, `--recycle-after` and
`--stage-timeout` to adjust this policy. A larger per-process allowance can be
used with one worker to recheck isolated resource-limited files.

## Rerun only failures

Each completed run exports these manifests under `failure_sets/`:

- `pycdc_failed.json`: all attempted pycdc candidates that were not accepted.
- `pycdc_only_failed.json`: pycdc failed, but uncompyle6 succeeded.
- `both_failed.json`: both backends failed without a resource/crash ambiguity.
- `incomplete.json`: unresolved resource failures, crashes, timeouts or startup failures.
- `uncompyle6_failed.json`: attempted fallback failures, useful for fallback-only reruns.
- `unresolved.json`: every input without accepted output, including preparation errors.
- `preparation_failed.json`: decrypt/deobfuscate errors before either backend.

```sh
python3 tools/audit_decompilation.py run \
  --manifest out/build/audits/baseline/failure_sets/pycdc_failed.json \
  --work-dir out/build/audits/pycdc-patch1 --backend pycdc --save-candidates
python3 tools/audit_decompilation.py run \
  --manifest out/build/audits/baseline/failure_sets/both_failed.json \
  --work-dir out/build/audits/pipeline-patch1
```

`--backend pycdc` skips uncompyle6; `--backend uncompyle6` skips pycdc. Optional
`--save-candidates` retains pycdc text for diagnosis, including invalid source.
Candidates are not accepted output. Names are job IDs from `stdout.txt`. When pycdc renders two candidates for verification, the capture contains the latest one.

Failure manifests retain source hashes, embedded paths and hashed prepared
bytecode cache locations. Reruns reuse verified cached inputs. Missing caches
are reconstructed from the original encrypted files. Keep only metadata and
manifests in documentation; binaries, game sources and caches stay under the
ignored build tree.

## Interrupted runs

```sh
python3 tools/audit/recover.py recover \
  --from-work out/build/audits/interrupted --output out/build/audits/recovered
python3 tools/audit_decompilation.py run \
  --manifest out/build/audits/recovered/resume_manifest.json \
  --work-dir out/build/audits/resumed
python3 tools/audit/recover.py merge --manifest out/build/audits/sample.json \
  --runs out/build/audits/recovered out/build/audits/resumed \
  --output out/build/audits/complete
```

Recovery keeps only jobs with a recorded successful native verification,
successful worker completion and a saved output file. Everything else is
rechecked. Merging requires disjoint shards covering the original sample and
remaps job IDs; it never treats an interrupted job as a completed rejection.

## Combine successive patches

```sh
python3 tools/audit/overlay.py \
  --baseline out/build/audits/complete \
  --reruns out/build/audits/pycdc-patch1 out/build/audits/pycdc-patch2 \
  --output out/build/audits/current
```

This produces a composite summary and updated failure manifests without running
known-good inputs again. It checks input hashes, requires completed saved output
and native verification for new successes, retains earlier verified fallback
evidence, and rejects a rerun that regresses an already accepted backend. The
ordered transitions identify which patch added each accepted output. This is an
incremental result, not a claim that every input was rerun with the final build.

## Work on pycdcplus

Decompiler repairs now live directly in the separate pycdcplus repository. To
work against that checkout, configure nxscriptpp with
`-DNXSCRIPTPP_PYCDCPLUS_SOURCE_DIR=/path/to/pycdcplus`, build, then run the same
failure-only audits. The audit links the fork's library and hashes its actual
compiled sources, including uncommitted checkout edits.

After committing the fork changes, run
`python3 tools/update_pycdcplus.py --source /path/to/pycdcplus --revision HEAD`
to refresh nxscriptpp's bundled source archive and pin. Configure with
`-DNXSCRIPTPP_PYCDCPLUS_SOURCE_DIR=` to return to the bundled version.

## Checking for regressions

Compare the candidate and baseline using the same input manifest. Include
files the baseline already verifies to detect regressions. Use
`--backend pycdc` to compare the primary decompiler independently of fallback.

On Linux with systemd, use a transient scope to apply a memory limit to the
whole process group, including the compiler:

```sh
systemd-run --user --scope --collect \
  -p MemoryHigh=512M -p MemoryMax=768M -p MemorySwapMax=128M \
  cmake --build --preset build --parallel 1
```

This caps the entire child scope, including the compiler. Existing per-worker
address-space/RSS limits do not constrain the desktop app or all tool/build
processes. Scope limits contain our jobs; system-wide pressure policy can still
terminate other app groups. Do not infer desktop memory usage from worker RSS.

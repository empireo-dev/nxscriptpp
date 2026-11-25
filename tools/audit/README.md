# Failure-focused decompilation audits

Run from the repository root after building with CMake. These Linux developer
tools compile a diagnostic executable from the project's existing objects and
copies of the driver sources. They do not edit production sources or execute
the inspected game scripts. Verification rules stay unchanged.

## Sample and baseline

```sh
python3 tools/audit_decompilation.py sample \
  --corpus /path/to/unpacked/script/_unnamed --count 10000 \
  --include docs/benchmarks/verification-1000-2026-11-24/manifest.json \
  --output build/audits/sample.json
python3 tools/audit_decompilation.py run \
  --manifest build/audits/sample.json --work-dir build/audits/baseline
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
  --manifest build/audits/baseline/failure_sets/pycdc_failed.json \
  --work-dir build/audits/pycdc-patch1 --backend pycdc --save-candidates
python3 tools/audit_decompilation.py run \
  --manifest build/audits/baseline/failure_sets/both_failed.json \
  --work-dir build/audits/pipeline-patch1
```

`--backend pycdc` skips uncompyle6; `--backend uncompyle6` skips pycdc. Optional
`--save-candidates` retains pycdc text for diagnosis, including invalid source.
Candidates are not accepted output. Names are job IDs from `stdout.txt`.

Failure manifests retain source hashes, embedded paths and hashed prepared
bytecode cache locations. Reruns reuse verified cached inputs. Missing caches
are reconstructed from the original encrypted files. Keep only metadata and
manifests in documentation; binaries, game sources and caches stay under the
ignored build tree.

## Interrupted runs

```sh
python3 tools/audit/recover.py recover \
  --from-work build/audits/interrupted --output build/audits/recovered
python3 tools/audit_decompilation.py run \
  --manifest build/audits/recovered/resume_manifest.json \
  --work-dir build/audits/resumed
python3 tools/audit/recover.py merge --manifest build/audits/sample.json \
  --runs build/audits/recovered build/audits/resumed \
  --output build/audits/complete
```

Recovery keeps only jobs with a recorded successful native verification,
successful worker completion and a saved output file. Everything else is
rechecked. Merging requires disjoint shards covering the original sample and
remaps job IDs; it never treats an interrupted job as a completed rejection.

## Combine successive patches

```sh
python3 tools/audit/overlay.py \
  --baseline build/audits/complete \
  --reruns build/audits/pycdc-patch1 build/audits/pycdc-patch2 \
  --output build/audits/current
```

This produces a composite summary and updated failure manifests without running
known-good inputs again. It checks input hashes, requires completed saved output
and native verification for new successes, retains earlier verified fallback
evidence, and rejects a rerun that regresses an already accepted backend. The
ordered transitions identify which patch added each accepted output. This is an
incremental result, not a claim that every input was rerun with the final build.

## Emit a reviewed upstream patch

`make_source_patch.py` converts reviewed before/after source trees into guarded,
idempotent CMake replacements. The before tree must include all earlier patches
in the intended order. For example:

```sh
python3 tools/audit/make_source_patch.py \
  --base /tmp/pycdc-before --patched /tmp/pycdc-after \
  --files FastStack.h ASTree.cpp --name value \
  --output third_party/pycdc/value_patches.cmake
```

Review the emitted replacement code, then check fresh archive application,
repeat application, and equality with the actual build sources. This helper is
for development; building the project consumes the checked-in CMake patches.

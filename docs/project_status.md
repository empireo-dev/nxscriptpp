# Project checkpoint — 2026-11-27

## Current priority

The app flow and UI are implemented. The latest pycdcplus series repairs
return values, nested conditionals and loop edges. The
[full unpack report](benchmarks/pycdcplus-goal-500-2026-11-27/REPORT.md)
records the corpus results and the remaining failure count.

One executable, OS core count and worker heuristic in main, and buffer-only
Worker methods remain the application's design. Commits and pushes are authorized
for nxscriptpp. The pycdcplus series is committed in its local fork checkout.

## Decompiler checkpoint

The [regression follow-up](benchmarks/pycdcplus-regressions-2026-11-27/REPORT.md)
records the loop ownership repair and the bounded second pycdc layout.

- Fork: /home/deer/projects/pycdcplus; origin empireo-dev/pycdcplus.
- nxscriptpp bundles pycdcplus revision `74a276bd4569590a9b32c2cce034f6d6df30b3e4`.
- The earlier target batch is committed locally. One handler-boundary repair
  covers two survey targets, and a separate commit handles missing exception
  stack state as a recoverable error.
- nxscriptpp consumes the fork archive pinned in third_party/pycdc/SOURCE.json.
  Source edits belong in the fork, not CMake patch scripts. A development checkout
  override and tools/update_pycdcplus.py are available.
- Earlier incremental 10,000-file result: 7,426 pycdc (74.26%), 2,303 fallback,
  9,729 accepted overall (97.29%), 271 unresolved. This combines baseline and
  failure-only reruns; it is not a fresh whole-corpus measurement.
- In the earlier 10,000-file sample, 262 ordinary dual-backend failures and
  nine resource/crash-ambiguous cases remained. Three known pycdc crash inputs persist; one already passes fallback.
- Terminal-handler fix passed focused examples but recovered no whole modules.
- Generator-expression fix added 12 direct successes, all formerly handled by
  fallback. Unsupported compound filters and other generator shapes still reject.
- The native verifier remains conservative; do not increase acceptance by
  overlooking actual changed branches, values, exception scopes or captures.
- The 12-patch series retains 3,500/3,500 direct pycdc successes and recovers 304
  of the prior 2,574 pycdc failures.
- Full 47,438-file audit: direct pycdc goes from 35,199 (74.20%) to 36,644 (77.25%).
  Overall verified output goes from 46,194 to 46,223. No verified files regress.
  The complete [paired benchmark](benchmarks/pycdcplus-twelve-2026-11-26/REPORT.md)
  records resource-limited cases and open targets.
- The twenty-repair series adds 47 reduced compile/verify cases. Ten repairs
  came from failed-file investigation and ten from implementation review.
  The fixed 3,500-file set retains all direct pycdc acceptances.
- The twenty-repair full audit verifies 42,580 directly with pycdc (89.76%) and
  46,390 with both backends (97.79%). All 46,223 prior verified files retained
  acceptance. Four direct pycdc successes now require uncompyle6.
- The failure-pattern series recovers 570 of the 4,858 previous pycdc failures,
  including the four demoted direct passes and 43 previous unresolved files.
  The 3,500 known-good files still pass directly. The targeted remainder of
  1,005 prior unresolved cases is in
  `build/audits/patterns/prior-unresolved-still-rejected.json`.
- The next round recovers 703 of 4,288 remaining pycdc failures, including 78
  formerly unresolved files. All 4,070 regression files still pass directly.
- Ordered jump-chain matching in verifier tier 2 recovers another 163 files
  on the same pycdc output. This brings the batch to 866 direct recoveries
  and retains all 4,070 regression passes. The remaining 893 previously
  unresolved inputs are in
  `build/audits/recurring/prior-unresolved-after-verifier.json`.
- The target-batch series recovers 184 of the 3,422 remaining pycdc failures,
  including 23 previously unresolved files. All 4,936 direct regression
  inputs still verify. The 870 remaining previously unresolved inputs are
  in `build/audits/target-batch/remaining-prior-unresolved.json`.

References:

- [Repair ledger](pycdc_patches.md)
- [Latest patch results](benchmarks/pycdcplus-generators-2026-11-25/REPORT.md)
- [Fixed 3,500 good files](benchmarks/pycdc-regression-3500-2026-11-25/README.md)
- [Large sample and baseline failures](benchmarks/verification-10000-2026-11-24/REPORT.md)
- [Verifier design](verification.md)
- [Audit workflow](../tools/audit/README.md)

The latest full survey has 735 direct pycdc failures out of
47,438 and 263 unresolved after fallback. The
[500-file target report](benchmarks/pycdcplus-goal-500-2026-11-27/REPORT.md)
records the repairs, new verifier rules and paired results. Retained output,
prepared bytecode and failure manifests are in `build/audits/goal-500/full`.
Previous full-run statistics are archived in
`build/audits/goal-500/previous-full-stats`.

## Already implemented in the application

- CMake and static dependencies: embedded CPython exactly 2.7.3, pycdcplus, rotor,
  zlib, supporting embedded Python modules, CLI11 and Boost infrastructure.
- CLI parsing/validation for eight commands; input discovery and type filtering.
- Single executable with private worker-mode argument; persistent worker process
  slots, OS cap, simple worker-count heuristic, asynchronous framed pipe IPC.
- Tool initialization is lazy and persistent per worker; Worker has no job-object
  or file-I/O dependency.
- Six standalone command flows: decrypt, encrypt, deobfuscate, obfuscate, compile,
  decompile. Native opcode transforms, markers, wrapping and documented bytecode
  path behavior exist. These commands are wired into the normal I/O dispatcher.
- Verified pycdc output, uncompyle6 fallback on errors/rejection, verification of
  fallback output, native large-literal workaround and three verifier tiers.
- Master detects broken worker IPC, replaces the process, and retries decompile
  or unpack once with forced uncompyle6 when pycdc crashes. Terminal pack/unpack
  crashes after completed stages get one checkpoint-only recovery request.
  Persistent logical slots; retries are bounded.
- File I/O outside Worker; temporary files and atomic publication; overwrite
  protection; output-root checks; basic processing/communication errors and timings.
- Complete independent pack/unpack Worker pipelines, with last-good stage buffers.
- Per-run `_failed*` trees for pack/unpack tool failures; `_unverified*` rejected
  source for unpack and standalone decompile only after both compilable candidates
  fail verification. No standalone `_failed` intermediates. Existing trees stay.
- Resolved output/artifact paths, stage/category and explicit skipped status in
  results and IPC; progress carries the recovered script path.
- Idle worker exits on IPC EOF, normal stop/reap path, twelve focused CTest suites,
  including real multiprocess compound flows and bounded crash recovery.

These are implemented foundations, not a claim of final cross-platform release
validation. The six commands have not yet had one final app-level acceptance pass.

## Work still required

### Compound flows and integration completed in this step

- unpack: unwrap/decrypt -> deobfuscate -> pycdc -> recompile/native verify ->
  uncompyle6 and its recompile/native verify when necessary.
- pack: compile -> obfuscate -> path baking/wrapping/encryption.
- Each compound method spells out its full flow, rather than calling standalone
  Worker commands; I/O and dispatch remain outside Worker.
- A later tool failure returns the most recent completed bytecode stage. The I/O
  layer writes it under the reserved `_failed*` tree; first-stage failures have
  nothing to save. Colliding artifact paths receive suffixes rather than being lost.
- Both compilable sources rejected -> final rejected uncompyle6 `.py` goes under
  `_unverified*`, for unpack and standalone decompile. A mixed tool error/rejection
  remains an ordinary failure, with an intermediate only for unpack.
- Master chooses both roots once per run, extends crash retry to unpack, and can
  reconstruct checkpoints after terminal compound-stage crashes without re-entering
  a crashed decompiler. Checkpoint reconstruction is attempted only once.
- No source metadata was invented for archive subfolders. Decrypt/encrypt retain
  the untagged co_filename folder round trip. Unpack keeps that folder in the
  source tree; pack bakes the complete source input-relative path and emits a flat
  encrypted entry. Source text carries no bytecode folder metadata.
- Tests cover file/tree pack/unpack, --path, skip/overwrite, exact last-good bytes,
  artifact counters and collisions, dual rejection, mixed failure, first-stage
  failure, forced fallback, process death and queue continuation.

See [path/artifact contracts](worker_paths.md) and the updated
[multiprocess tutorial](multiprocess_tutorial.md).

### Before UI

- Shared total/per-worker/folder counts, retry-inclusive average times, current
  files/stages, errors, progress, elapsed time and recent-throughput ETA are now
  exposed by Master::get_statistics(). See [statistics.md](statistics.md).
  The UI observes these statistics on the same event loop; see [ui.md](ui.md).
- Keep empty input a normal completion and display the explanatory message later.
- Review graceful shutdown/parent loss on both platforms. EOF works when idle;
  prompt termination of a busy worker after hard parent death is not an explicit
  implemented policy. Do not assume Windows automatically kills every child.

### 4. Implement UI last

Implemented in `ui/`: adaptive terminal dashboard, totals/ETA, stable worker rows,
all folder rows, retained final errors, automatic plain reporting, independent
50 ms refresh and steady-clock heartbeat animation with a three-second loop and one-second error
overlay. Master supplies a transport-neutral RunObserver and drains worker
stderr separately. FTXUI DOM/screen are bundled and statically linked; Asio remains the only event loop.
The live viewport does not accumulate frames in scrollback; folders use two
columns, regular heartbeats have a steady three-second period independent of completions, and displayed timing
estimates sample once per second. A simulated
`ui_preview` target supports visual tuning. Native Windows validation and broader
final integration remain. See [UI behavior and checks](ui.md).

### 5. Final integration/release checks

Run all eight real command flows on a modest representative set: file/tree,
overwrite/skip, --path, encrypted subfolders, empty selection, failure artifacts,
and worker crash/fallback. Check intended round trips and path behavior.
Validate the standalone build/runtime on Windows as well as Linux, including
static dependency/resource packaging and required distribution notices.

Optional/later decisions, not automatic blockers: CPU affinity, more sophisticated
worker-count heuristics, configurable timeouts and production memory/recycling
policy. They are not complete product features today. Audit watchdogs/recycling
are diagnostic-only and must not be mistaken for production implementations.

## Resource precautions

The OS log confirmed systemd-oomd killed an application group under sustained
user-session memory pressure. Audit limits alone did not cover compilers or the
desktop frontend. Builds should be serial and run in a separate transient scope
with explicit group memory limits; keep tool output small. The last bounded
build used MemoryHigh=512 MiB, MemoryMax=768 MiB, MemorySwapMax=128 MiB and peaked
at under 440 MiB, with no limit events. Prefer small integration checks during app
assembly; resume the frozen good/failure corpora when decompiler work restarts.

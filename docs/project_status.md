# Project checkpoint — 2026-11-25

## Current priority

Finish the complete nxscriptpp application flow before further decompiler fixes.
Pack/unpack, artifact routing and their master/IPC integration are implemented.
Shared run statistics and the terminal UI are implemented; next: lifecycle and
final integration/release review.
Once the app works end to end, resume pycdcplus fixes toward 85% verified direct
acceptance, then prioritize uncompyle6 repairs and investigate verifier limits.
Use compile-plus-native-verification acceptance, not merely syntactically valid
source, as the decompiler metric. Do not resume patch hunting during app work.

The user's later decisions take precedence over stale details in design.md.
In particular: one executable; OS core count queried plainly in main; heuristic
called in main; 128 inputs per additional worker; no public worker-count option;
Worker owns tools and buffer transformations, while the process loop owns I/O.
No nxscriptpp Git commits by the assistant. Commits are authorized in pycdcplus.

## Decompiler checkpoint

- Fork: /home/deer/projects/pycdcplus; origin empireo-dev/pycdcplus.
- Bundled revision: 7f84595890db7e19a759cc3ac8a5602bd886b2fb.
- Fork history: 15 migrated source repairs, library build/docs, terminal-handler
  repair f1fa9c6, generator-expression repair 7f84595. Local commits were not pushed.
- nxscriptpp consumes the fork archive pinned in third_party/pycdc/SOURCE.json.
  Source edits belong in the fork, not CMake patch scripts. A development checkout
  override and tools/update_pycdcplus.py are available.
- Current incremental 10,000-file result: 7,426 pycdc (74.26%), 2,303 fallback,
  9,729 accepted overall (97.29%), 271 unresolved. This combines baseline and
  failure-only reruns; it is not a fresh whole-corpus measurement.
- Remaining: 262 ordinary dual-backend failures, nine resource/crash-ambiguous
  cases. Three known pycdc crash inputs persist; one already passes fallback.
- Terminal-handler fix passed focused examples but recovered no whole modules.
- Generator-expression fix added 12 direct successes, all formerly handled by
  fallback. Unsupported compound filters and other generator shapes still reject.
- The native verifier remains conservative; do not increase acceptance by
  overlooking actual changed branches, values, exception scopes or captures.
- The next investigation should start with actual failing-module evidence.
  Merely containing a reported bug pattern did not predict whole-module recovery.

References:

- [Repair ledger](pycdc_patches.md)
- [Latest patch results](benchmarks/pycdcplus-generators-2026-11-25/REPORT.md)
- [Fixed 3,500 good files](benchmarks/pycdc-regression-3500-2026-11-25/README.md)
- [Large sample and baseline failures](benchmarks/verification-10000-2026-11-24/REPORT.md)
- [Verifier design](verification.md)
- [Audit workflow](../tools/audit/README.md)

Every subsequent decompiler patch must rerun ALL 3,500 good inputs as well as the
relevant failure pool. The baseline and generator patch both retained 3,500/3,500.
The latest refreshed fast-failure manifest is
benchmarks/pycdcplus-generators-2026-11-25/pycdc_failed.json (2,574 inputs).
Earlier audit outputs and cached prepared inputs stay under ignored build/audits.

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

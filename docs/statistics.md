# Master statistics for the UI

`Master::get_statistics()` returns a const reference to the run's `RunStatistics`.
Read it on the same Asio event-loop thread that dispatches jobs, as the
dashboard refresh timer does. It is live state, not a thread-safe snapshot. The UI samples displayed average
times and ETA once per second; this does not throttle these underlying statistics. No rendering
or heartbeat code is implemented here.

- `get_total()`, `get_counts()` and `get_progress()` provide discovered jobs,
  completed jobs and progress (0–1). Every final result advances completion once,
  including failures and skips. An empty input is complete.
- Counts separate `good` (newly published output), `skipped` (existing output) and
  `failed`. These sum to `completed`. `unverified` is a subset of failures, not an
  additional outcome. A successful crash recovery is good, with restart counters.
- `get_average_ms()` is optional until a timed job completes. Time is measured by
  the master's steady clock from first dispatch to final result. It includes IPC,
  I/O, failed attempts, process replacement and checkpoint recovery for that job.
  It excludes initial pool creation and queue waiting. Both successes and failures,
  including skips, contribute. A job never dispatched due to loss of all workers
  contributes to counts/errors but not the timed average. The worker-reported
  `ResultWire::duration_us` remains available separately for the final attempt.
- `get_workers()` is indexed by persistent logical slot ID, not OS CPU/PID. Each
  entry holds completion counts/average, restarts, current job, original input,
  recovered output path and current stage. Filename state changes at dispatch and
  progress updates, and clears at completion. Replacing a process retains its
  slot's counters and job timer. Heartbeats can later observe its completion and
  failure counts.
- `get_failures_by_stage()` counts final failures only; an unknown stage is
  represented by `ProcessingStage::complete`. Communication versus processing
  failure remains explicit in each error record. Recovered crashes increment
  restart counts without adding a final failure.
- Display `get_root()` first, then `get_folders()` (a sorted map of resolved
  top-level directories), then `get_unresolved_failures()`. Folder totals describe
  completed jobs, not the number discovered so far. Skips are separate from good
  outputs in each folder too. Grouping uses the normal recovered output path,
  never `_failed` or `_unverified`. Failures before path recovery belong only to
  the unresolved row, whose other columns can show dashes.
- `get_errors()` retains every final error with job/worker IDs, original input,
  resolved output, artifact path, message, processing stage and failure kind. It
  includes both tool errors and communication failures; the UI can distinguish them.
- `get_elapsed()` freezes at completion. `get_eta()` samples cumulative completed
  jobs and wall-clock time at most once per second into a `std::deque`, retaining
  two minutes and one preceding baseline. Each interval receives weight
  `(max(0, 1 - age / 120 seconds))²`, using its ending timestamp. The estimated
  global rate is weighted completed jobs divided by weighted elapsed seconds;
  ETA is remaining jobs divided by that rate. This is the same method used by
  npkextpp, adapted from bytes-plus-file work to completed scripts and a two-minute
  window. Zero-completion intervals are included, so short large-file stalls
  reduce the rate gradually rather than discarding the previous history.
  At least five completions and one second of data are required. Once no progress
  remains in the window, show a placeholder; completion reports zero. Queries
  update only the estimator's observation cache, not job counters or processing
  timing. Displayed estimates still refresh once per second.


All completion paths, including terminal crashes and undispatched jobs after
infrastructure failure, pass through `Master::record_result()`. Retry attempts do
not create extra completed jobs. Statistics store only a bounded throughput window;
full errors and existing final results remain available after the run.

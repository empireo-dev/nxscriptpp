# Python 2.7 Script Recovery Tool

## Project Description & Technical Design

**Status:** Preliminary architecture specification  
**Language:** C++23  
**Platforms:** Windows and Linux  
**Build system:** CMake + Ninja  
**License:** GPLv3  
**Distribution:** Single executable per platform

---

# 1. Project Overview

Develop a cross-platform, high-performance command-line application for recovering encrypted, obfuscated, and compiled Python 2.7.3 scripts.

The application supports individual files, small directories, and large recursive directory trees.

The primary workload consists of approximately 50,000 small files totaling around 1 GB, distributed across a deep directory hierarchy containing roughly 10–20 files per directory.

An existing implementation performs the work in approximately 1.5–2.5 hours. The performance goal of the rewrite is approximately 10–15 minutes, although actual performance must be established through testing.

The application is not an archive unpacker in the conventional sense. Each script is an independent file that may undergo several layers of encryption, obfuscation, and compression.

### 1.1 Primary objectives

- Parallel processing using independent worker processes.

- Minimal process startup overhead through persistent workers.

- Single-file executable distribution.

- Native implementation of encryption and deobfuscation stages wherever possible.

- Integration of pycdc for Python bytecode decompilation.

- Python 2.7.3-based recompilation and verification.

- Robust error reporting and recovery from worker crashes.

- Clear separation between orchestration and processing logic.

- A visually active, dynamically updated terminal dashboard.

### 1.2 Design principles

- Prioritize correctness, modularity, and maintainability.

- Avoid unnecessary abstractions and additional frameworks.

- Keep workers independent and single-threaded.

- Keep the master unaware of processing implementation details.

- Keep individual transformation stages independently testable.

- Avoid premature optimization of disk I/O or dynamic scheduling.

- Separate processing events from UI refresh events.

- Preserve opportunities for later optimizations without complicating the initial implementation.

---

# 2. Application Architecture

## 2.1 Single executable, multiple operating modes

The application consists of two primary static-library components:

- **Master:** Orchestration, scheduling, process management, and UI.

- **Worker:** File I/O and the complete script recovery pipeline.

A third shared component, **Common**, contains types and IPC utilities used by both.

The final executable starts in one of two modes, selected by its entry point.

```
scripttool.exe / scripttool            |           main()            |       Mode selection         /      \     Master     Worker
```

The master launches additional instances of the same executable using Boost.Process v2.

**No additional executable files are extracted or created at runtime.**

The master and worker remain separate components in source code and CMake, despite sharing one executable.

## 2.2 Proposed project structure

```
project/├── CMakeLists.txt├── app/│   └── main.cpp├── master/│   ├── CMakeLists.txt│   ├── Master.cpp│   ├── ProcessPool.cpp│   ├── WorkerSlot.cpp│   └── ui/│       ├── CliUI.cpp│       ├── HeartbeatUI.cpp│       └── Statistics.cpp├── worker/│   ├── CMakeLists.txt│   ├── Worker.cpp│   ├── Pipeline.cpp│   ├── Rotor.cpp│   ├── BytecodeDecoder.cpp│   ├── BytecodeAssembler.cpp│   ├── PycdcAdapter.cpp│   └── PythonRuntime.cpp├── common/│   ├── Protocol.cpp│   ├── Protocol.hpp│   ├── Job.hpp│   └── Result.hpp├── third_party/│   ├── pycdc/│   ├── rotor/│   └── python273/└── tests/
```

The structure is illustrative. Individual files and classes may be combined where appropriate.

The master must not depend on Python or pycdc implementation details.

## 2.3 Program startup and arguments

### 2.3.1 Mode selection

Before normal CLI parsing, inspect the command line for a special internal worker-mode argument.

Instead of exposing an ordinary `--worker` option, use a long, distinctive internal token to prevent accidental worker invocation.

The token is an internal mode selector, **not a security boundary**. Command-line arguments can be inspected by other processes.

The internal token must not appear in normal help output or command-line completion.

Initial design:

- Worker mode is accepted only when the expected internal invocation arguments are present.

- Normal mode continues into the master's command-line parser.

- Worker IPC uses inherited standard input and output pipes, so no additional command-line communication endpoint is required.

- Worker-specific initialization information may be communicated through the initial IPC exchange rather than ordinary CLI arguments.

### 2.3.2 Normal CLI arguments

At minimum:

```
--in PATH--out PATH--overwrite--jobs N
```

Requirements:

- `--in` must be specified and must exist.

- Input may be a file or directory.

- Output location must be validated.

- Prevent recursive processing of generated output by rejecting an output directory inside the input directory tree.

- Existing output files are protected unless `--overwrite` is enabled.

- Worker count may be explicitly overridden.

- Default worker count is selected automatically.

CLI11 is a candidate argument parser.

### 2.3.3 Master initialization

The master:

1. Parses and validates arguments.

2. Initializes the terminal UI.

3. Enumerates accepted input files.

4. Filters files based on the requested operation.

5. Constructs the job queue.

6. Assigns sequential job IDs in discovery order.

7. Estimates the workload.

8. Selects a worker count.

9. Starts and assigns worker processes.

10. Begins asynchronous dispatch.

---

# 3. Jobs, Workers, and Scheduling

## 3.1 Job model

Each job represents one input file.

The master assigns a unique sequential identifier.

```
struct Job {    std::uint64_t id;    std::filesystem::path path;};
```

Common job settings, such as operation type and input/output roots, need not be duplicated in the persistent job queue.

They can be included when creating an IPC request or otherwise communicated to the worker.

## 3.2 Worker lifetime

Workers are persistent.

Each worker:

1. Starts once.

2. Initializes its minimal runtime.

3. Waits for a job through IPC.

4. Lazily initializes processing libraries if required.

5. Processes one file.

6. Sends a result.

7. Returns to waiting.

8. Exits only after receiving a stop command or encountering a fatal failure.

Python and pycdc are initialized lazily. Operations involving only native encryption or decryption should not initialize either library unnecessarily.

Each worker performs its own file I/O.

## 3.3 Worker count heuristic

Worker count is selected once at startup.

The initial heuristic is deliberately simple:

- One worker for a single file.

- Approximately one additional worker for every 256 accepted files.

- Never exceed the selected available CPU count.

- Allow manual override through CLI arguments.

File sizes or cumulative effort may be considered in a later heuristic.

Do not implement runtime performance-based worker-count adjustment in the first version.

## 3.4 CPU affinity and worker identity

Workers may be pinned to specific logical processors.

- Windows: Native process-affinity APIs.

- Linux: Native affinity APIs.

- Boost.Process manages launching and process lifetime.

CPU IDs should be selected from processors actually available to the application rather than assuming contiguous IDs.

The OS still controls scheduling within the permitted CPU affinity.

Worker IDs are stable logical slot identifiers, distinct from operating-system process IDs.

If a worker crashes and is restarted, its replacement uses the same logical worker slot.

## 3.5 Master scheduling model

Use **Boost.Process v2 and Boost.Asio**.

No separate task-scheduling framework is required.

The master maintains:

- A queue of pending jobs.

- A fixed collection of worker slots.

- The currently dispatched job for each busy worker.

- Completed-result statistics.

A worker slot can directly own its current dispatched job:

```
struct WorkerSlot {    std::uint32_t workerId;    std::optional<Job> currentJob;    // Process and pipe connection state};
```

An explicit bitmap or separate dispatched-job lookup table is unnecessary if each worker coroutine already owns its slot.

The exact representation can be finalized during implementation.

### 3.5.1 Event-driven dispatch

The master runs one Boost.Asio coroutine per worker.

Each coroutine:

1. Takes a job from the common pending queue.

2. Moves it into the worker slot.

3. Sends the job over IPC.

4. Asynchronously waits for a result.

5. Validates the result and updates statistics.

6. Clears the worker slot.

7. Takes another job if available.

8. Otherwise sends a stop command.

Only one master thread needs to execute the Asio event loop initially.

### 3.5.2 Asio interfaces

The master uses:

- `boost::asio::io_context`

- `boost::asio::co_spawn`

- `boost::asio::awaitable`

- `boost::asio::async_read`

- `boost::asio::async_write`

- `boost::asio::steady_timer`

Boost.Process provides the child processes and connected pipes.

The worker itself may use ordinary blocking reads and writes.

No polling loop or dedicated controller thread per worker is necessary.

## 3.6 IPC protocol

Use redirected standard input and output pipes.

IPC is a length-prefixed binary protocol.

**Master → Worker**

- Message type.

- Job ID.

- Operation type.

- Input path.

- Output path or relevant directory information.

- Stop command.

**Worker → Master**

- Job ID.

- Success/failure.

- Failure stage.

- Error description.

- Original input path.

- Resolved output path, when available.

- Last available successful artifact path.

- Per-job processing duration.

- Other processing metadata required by the UI.

Worker stdout is reserved exclusively for IPC. Diagnostic text must use stderr or be returned as structured data.

---

# 4. File Processing and Recovery Pipeline

## 4.1 File I/O

**Each worker performs its own file I/O.**

The master only discovers files and sends paths. The worker reads the input, performs transformations, and writes the output.

This simplifies IPC and avoids transferring potentially large buffers between processes.

The initial implementation will not implement centralized I/O, preloading, or batched processing.

Future optimization may introduce prefetching or batch processing for HDD workloads.

## 4.2 File path resolution

The application must preserve the existing system of paths embedded inside processed files.

### 4.2.1 Decryption

Immediately after decryption, recover the baked path from the decrypted file.

- Remove the baked path metadata from the file contents.

- Apply the recovered path to the output directory tree.

- If the encrypted input unexpectedly resides in a subtree, preserve the information required to restore that subtree when re-encrypting.

### 4.2.2 Encryption

Immediately before encryption, bake the relevant file path into the contents.

If the input already contains a baked path:

- Extract and remove the previous baked path.

- Use it to determine the output-tree location of the resulting encrypted file.

- Bake the appropriate current path according to the existing format.

The original application's exact path-encoding rules are authoritative.

### 4.2.3 General requirements

All operations have directory semantics on at least the input or output side.

Recovered paths must be validated to prevent absolute paths, `..` traversal, or other malformed names from escaping the designated output root.

The worker reports the resolved path to the master once it becomes available.

## 4.3 Native processing pipeline

The complete recovery pipeline is:

```
Read binary file       |Reverse byte order       |Remove partial XOR mask       |Zlib decompression       |Rotor decryption       |Extract baked file path       |Python opcode restoration       |pycdc decompilation       |Python 2.7.3 compilation       |Existing Python verification       |Write output
```

The exact order, transformations, and special cases must be checked against the working implementation before replacement.

In particular, confirm byte-order reversal versus bitwise inversion; these are different operations.

Job types may execute only selected stages.

### 4.3.1 Buffer strategy

Use `std::vector<std::uint8_t>` for owning file buffers.

Prefer in-place operations for:

- Byte reversal.

- XOR masking.

- Rotor encryption/decryption.

Zlib decompression creates a new output buffer because the decompressed size differs.

Use `std::span` where convenient for non-owning function parameters.

### 4.3.2 Rotor implementation

Reuse the historical CPython `rotormodule.c` algorithm.

Adapt its C implementation to a standalone C++ object:

```
class Rotor {public:    explicit Rotor(std::string_view key);    void encrypt(std::span<std::uint8_t> data);    void decrypt(std::span<std::uint8_t> data);};
```

The object retains key-derived tables between operations but resets the active rotor positions for independent file encryption/decryption.

Preserve original copyright, license notices, and modification history.

### 4.3.3 Zlib

Link zlib statically.

Use its `inflate()` API for decompression of streams with unknown expanded size.

Apply a maximum output-size limit to avoid pathological allocations.

Confirm whether the existing format is zlib-wrapped DEFLATE, raw DEFLATE, or another supported stream type.

---

# 5. Python Bytecode Restoration and Verification

## 5.1 Bytecode restoration

Scripts contain shuffled Python opcodes and custom fused opcodes.

The substitution and fusion tables are already available.

Implement a decoder, intermediate representation, and assembler rather than directly rewriting bytecode while scanning.

### 5.1.1 Instruction representation

An instruction contains:

```
struct Instruction {    std::uint8_t opcode;    std::uint32_t argument;    // Symbolic target for jump instructions    std::optional<std::size_t> target;    std::size_t offset;    std::size_t encodedSize;};
```

The exact fields may be refined.

`EXTENDED_ARG` is decoded into the logical instruction's 32-bit argument.

It is inserted again only when encoding requires it.

### 5.1.2 Transformation algorithm

1. Decode the obfuscated bytecode.

2. Expand fused opcodes into standard instructions.

3. Preserve original-position mappings.

4. Resolve jumps into symbolic instruction references.

5. Calculate instruction sizes and byte offsets.

6. Relocate absolute and relative jumps.

7. Repeat layout calculations if `EXTENDED_ARG` expansion changes offsets.

8. Serialize standard Python 2.7 bytecode.

Use stable instruction identities for jump destinations rather than relying on indices that may become invalid when instructions are inserted.

Handle Python exception, loop, and conditional control-flow instructions.

Recursively process nested code objects.

### 5.1.3 Metadata preservation

Preserve original line-number information where feasible.

Python 2.7 uses:

- `co_firstlineno`

- `co_lnotab`

Decode line transitions, map their original bytecode positions to restored instruction positions, and re-encode the table.

Expanded fused instructions inherit the most appropriate available original line annotation.

Exact source-line reconstruction may be impossible where the obfuscator discarded information.

Also preserve or recalculate relevant code-object metadata, particularly stack-size requirements.

## 5.2 pycdc integration

Integrate pycdc as a statically linked C++ library.

Adapt the executable-oriented implementation to expose an in-memory interface.

No per-file subprocess or temporary `.pyc` file should be required merely to invoke pycdc.

The worker processes one job at a time, so pycdc does not need to become globally thread-safe for this architecture.

Replace inappropriate `exit()` paths with recoverable exceptions where feasible.

## 5.3 Python 2.7.3 integration

Link the required Python interpreter library into the final executable.

The goal is not to distribute a separate Python runtime installation or extract one at startup.

Initialize Python only when a job requires recompilation or verification, and reuse it for subsequent jobs in the same worker.

Preserve and invoke the existing Python verification module, including its established bytecode comparison and normalization logic.

Do not replace it with a simplistic binary comparison.

The precise packaging strategy for Python modules and interpreter dependencies must be verified during build integration.

---

# 6. Error Handling and Worker Recovery

## 6.1 Recoverable failures

Every worker job is wrapped in an exception boundary.

C++ exceptions are caught and converted into structured results.

Python exceptions are collected through the Python C API and translated into useful diagnostics.

Failures include a processing stage and message.

The worker then continues with the next job.

## 6.2 Fatal failures

A worker may terminate unexpectedly because of:

- Native memory errors.

- Fatal Python failures.

- Explicit termination inside third-party code.

- Other unrecoverable failures.

The master detects broken IPC or unexpected child-process termination.

It must:

1. Identify the in-flight job.

2. Record the interruption.

3. Reap the dead process.

4. Start a replacement worker in the same logical slot.

5. Continue the remaining queue.

A bounded retry policy prevents repeatedly restarting workers on the same corrupted input.

A configurable timeout may be introduced to recover from hung workers.

## 6.3 Output safety

Use temporary output files and commit successful results into their final locations.

Avoid leaving partial outputs that could be mistaken for valid results.

Respect `--overwrite`.

---

# 7. Terminal UI

## 7.1 Overview and rendering architecture

The application uses a **dynamic CLI dashboard**, not a graphical UI.

Its visual goal is to emphasize high processing throughput through rapidly changing filenames, counters, progress indicators, and independent CPU heartbeat animations.

### 7.1.1 Rendering frequency

- Preferred default: approximately 20 FPS.

- Acceptable range: 15–30 FPS.

- State updates occur immediately when jobs complete.

- Terminal redraws are controlled independently by an Asio timer.

- Rendering must never intentionally delay job dispatch.

Use FTXUI DOM/screen for framed panels, layouts, colors, and tables.

Boost.Asio remains the master event loop. Avoid introducing a second event loop for the UI.

When output is redirected or the terminal lacks necessary capabilities, use a simpler noninteractive reporting mode.

### 7.1.2 Separation of concerns

The master owns scheduling and processing statistics.

The terminal UI observes this state and renders it.

Individual heartbeat objects own their animation state.

The renderer should not contain processing logic, and the processing components should not depend on terminal layout details.

### 7.1.3 UI refresh

The UI redraws at its configured frame rate, independently of job completion events.

Processing events update statistics immediately. They do not trigger separate full-screen redraws.

With one thread executing the Asio event loop, scheduler callbacks and UI updates can share state without extra synchronization, provided all state access remains on that thread.

Terminal rendering must remain lightweight.

## 7.2 Dashboard layout

Display the following regions vertically:

```
+-------------------------------------------------------+|                    APPLICATION LOGO                   |+-------------------------------------------------------+| TOTAL                              Workers: 8          || Completed: 12345   Avg: 85ms   Failed: 142            || [######################.................]  62.5%      || ETA: 04m 32s                                          || Failures by stage: decrypt 20, unzip 5, ...           |+-------------------------------------------------------+| CORES                                                 || CPU  HB   CURRENT FILE             COUNT AVG   FAILED || 0    ●    engine/update.pyc        1523  82ms  12     || 1    •    world/scene.pyc          1518  89ms  18     || 2    ⬤    ui/menu.pyc              1477  80ms  21     || ...                                                   |+-------------------------------------------------------+| FOLDERS                                               || Folder                  Total      Good      Failed   || [root]                   1000       991         9     || \animations              3200      3187        13     || \engine                  5100      5060        40     || \world                   4000      3971        29     || [unresolved]               --        --         51     |+-------------------------------------------------------+| RECENT ERRORS                                         || Error: Verification mismatch                          || Original: scripts/engine/logic.enc                     || Resolved: engine/logic.pyc                             || Stage: Verification                                   || Artifact: output/engine/logic.pyc                      |+-------------------------------------------------------+
```

The values are illustrative.

**The layout should remain flexible.** Core statistics may be displayed as rows or arranged in columns if the terminal is sufficiently wide. A multi-column core layout is not a requirement.

Display folders in two side-by-side table columns on normal-width terminals,
falling back to one column on very narrow terminals. Keep the live dashboard
inside a fixed terminal viewport; overflow is retained in the final report.

There is **no requirement to keep the error section permanently visible** at the bottom of the screen. Users are expected to review errors primarily after processing finishes.

### 7.2.1 Logo

A static application logo or ASCII/Unicode title appears at the top.

It should be visually distinctive without consuming excessive terminal height.

### 7.2.2 Total statistics

Display:

- Worker count.

- Completed files.

- Average processing time.

- Failed files.

- Breakdown of failures by processing stage.

- Overall progress bar.

- Completed/total file count or percentage.

- Estimated time remaining.

The total count is based on all accepted jobs discovered during initialization.

The progress bar advances when jobs finish, successfully or unsuccessfully.

#### ETA

Estimate ETA from recent or smoothed global completion throughput.

Avoid erratic changes from individual job durations.

Show a temporary placeholder until sufficient data exists for a meaningful estimate.

Average processing time may be reported separately from ETA throughput. Refresh
displayed global/per-worker averages and ETA once per second, while keeping counts
and animation live at the normal rendering rate.

### 7.2.3 Per-core statistics

Display one entry per worker/core.

Fields:

- Logical CPU identifier.

- Heartbeat animation.

- Current filename.

- Completed job count.

- Average processing time.

- Failed count.

No per-core breakdown of failure stages is necessary.

The preferred presentation is a compact, aligned table. Depending on terminal width and available space, the implementation may use rows or a multi-column arrangement.

Filename changes should appear on the next UI frame after dispatch.

Worker statistics persist when a crashed worker is restarted in the same slot.

The heartbeat belongs to the logical worker slot, not to the operating-system PID.

## 7.3 Folder statistics

The master maintains statistics grouped by resolved top-level output folder.

### 7.3.1 Grouping

When a worker reports a completed or failed job, it includes the recovered output-tree path when available.

The master extracts its top-level directory and updates the corresponding folder statistics.

Use alphabetical ordering for normal folder entries.

Special rows:

- `[root]` — files directly under the output root.

- `[unresolved]` — files that failed before the output path could be recovered.

`[root]` appears first.

`[unresolved]` always appears last.

### 7.3.2 Folder columns

```
Folder                  Total    Good    Failed
```

The values represent completed jobs assigned to that folder.

For `[unresolved]`, display:

```
[unresolved]              --      --        23
```

The total and good columns use dashes because those values are not applicable to this special grouping.

Unresolved failures still contribute to the global processed and failed counts.

### 7.3.3 Column sizing

Folder-name width should adjust dynamically:

- Minimum approximately 20 terminal columns.

- Maximum approximately 40 columns.

- Truncate excessively long names with an ellipsis.

- Preserve consistent column alignment.

When a new folder appears, insert it in alphabetical order and reflect the updated table on the next redraw.

### 7.3.4 Viewport and final report

The live dashboard redraws in place without adding old frames to scrollback.
Its visible worker/folder rows adapt to terminal dimensions, with an overflow note
when needed. The complete final report includes every worker, folder and error
and is printed once after restoring the ordinary screen. There is no fixed row
limit on that final report.

`Skipped` counts existing output files preserved when overwrite is disabled.
It is separate from new good outputs and failures. `[unresolved]` counts failures
before an output path could be recovered, not a directory on disk.

## 7.4 Error list

Display failures in a dedicated section below the folder table.

Each error entry contains:

- Error message or description.

- Original input filename/path, including its original encrypted extension.

- Resolved/recovered filename/path when available.

- Processing stage that failed.

- Path to the last successfully produced artifact, if one exists.

Fields unavailable at the time of failure should be omitted or shown with a placeholder.

A failure before path extraction contributes to `[unresolved]`.

The UI must distinguish ordinary processing failures from worker crashes.

The errors are not required to remain visible during processing when the folder table expands.

The full collected error information should remain available for review after processing finishes.

## 7.5 Heartbeat animation component

Implement a specialized, self-contained class named `HeartbeatUI`.

Each worker slot owns one instance.

The heartbeat has:

- A regular animation.

- An optional temporary skipped-beat animation.

- A stopped state.

### 7.5.1 Public interface

Proposed C++ interface:

```
class HeartbeatUI {public:    using Time = std::uint64_t;    using Clock = std::chrono::steady_clock;    explicit HeartbeatUI(std::uint32_t seed);    void advance_time(Time steps = 1);    void calibrate_time(Time cycleDuration);    void skip_beat();    void start();    void stop();    std::string_view symbol() const;    Color color() const;private:    // Virtual time, animation definitions,    // calibration and skipped-beat state.};
```

`Color` may be an FTXUI color or a small independent color type.

The class contains its own symbols, colors, relative phase weights, and timing state.

It should not require a separate animation view class.

### 7.5.2 Virtual time

The heartbeat maintains a simple virtual time counter.

```
heartbeat.advance_time(steps);
```

The class does not know whether those units represent elapsed display frames or completed jobs.

That decision belongs to the caller.

The regular symbol and color are derived from virtual time.

### 7.5.3 Symbol animation

Use approximately five visual dot sizes.

Candidate glyphs:

```
·  ∙  •  ●  ⬤
```

The complete expanding/contracting sequence may be:

```
· → ∙ → • → ● → ⬤ → ● → • → ∙
```

Actual glyph support and visual alignment must be checked in Windows Terminal and Linux terminals.

A compatible fallback may be provided.

Each phase has a relative weight describing its duration.

Example:

```
struct SymbolPhase {    std::string_view symbol;    unsigned weight;};static constexpr std::array phases = {    SymbolPhase{"·", 3},    SymbolPhase{"∙", 2},    SymbolPhase{"•", 2},    SymbolPhase{"●", 1},    SymbolPhase{"⬤", 2},    SymbolPhase{"●", 2},    SymbolPhase{"•", 3},    SymbolPhase{"∙", 4}};
```

Weights are relative. They do not need to sum to 100.

For a specified total cycle length, individual phase lengths are calculated proportionally.

Use cumulative boundaries to minimize rounding errors.

The exact weights will be tuned in trial runs.

### 7.5.4 Independent color animation

Color progression may have a different phase sequence and cycle duration from symbol-size progression.

Both animations derive from the same virtual time counter but have independent weighted schedules.

This allows the color and size cycles to drift relative to one another.

For example, size may expand and contract over one cycle while color transitions between darker green, turquoise, bright green, and back at a different rate.

Both `symbol()` and `color()` remain independent accessors.

### 7.5.5 Randomized initial phase

Each heartbeat starts at a randomized virtual-time offset.

Use a lightweight pseudorandom generator or deterministic hash of worker ID and a run-specific seed.

Randomness is used only for initialization, not every frame.

The goal is to prevent synchronized heartbeat animations across CPU rows.

## 7.6 Heartbeat calibration

The heartbeat uses two timing modes during a run.

### 7.6.1 Before calibration

For the first **64 completed jobs globally**, heartbeat animation is driven by the UI refresh timer.

For example, with a 20 FPS display and a desired 7.5-second cycle, the initial cycle length is approximately 150 virtual units.

Every render tick advances the running heartbeats.

The same regular animation is used; there is no separate loading-spinner animation.

### 7.6.2 Global one-time calibration

After the first 64 jobs complete, calculate a single global calibration scale.

Let:

- `elapsed` = elapsed processing time over the calibration interval.

- `completed` = completed jobs.

- `workers` = number of participating worker processes.

- `targetCycleTime` = desired visual heartbeat period (7.5 seconds, five times slower than the initial version).

Approximate average processing time per worker:

```
globalAvg = elapsed / completedperWorkerAvg = globalAvg * workers
```

Determine completed jobs per heartbeat cycle:

```
cycleJobs = targetCycleTime / perWorkerAvg
```

Round and clamp the result to a valid cycle length.

This estimates the number of jobs one worker should complete during a full heartbeat.

The estimate assumes the worker pool is substantially occupied during calibration. It is sufficient for visual animation purposes.

### 7.6.3 After calibration

Call:

```
heartbeat.calibrate_time(cycleJobs);
```

for each heartbeat.

From this point onward:

- UI timer ticks no longer advance regular heartbeat time.

- Each completed job advances the corresponding worker heartbeat.

- Faster workers naturally pulse faster.

- Slower workers pulse more slowly.

- The scale is shared across all workers.

**Calibration is performed only once. No periodic recalibration.**

Preserve the current animation phase when switching from timed to completion-driven progression to avoid visible discontinuities.

If the workload contains fewer than 64 files, the heartbeat remains time-driven until processing finishes.

## 7.7 Skipped heartbeat on error

When a worker reports a processing failure, trigger a separate one-shot skipped-beat animation.

The skipped beat temporarily overrides the regular symbol and color.

### 7.7.1 Visual sequence

The desired effect is:

```
Current size     ↓Small dot, red     ↓Large dot, bright red     ↓Recovery at maximum regular size     ↓Resume regular heartbeat
```

The error animation should be short and noticeable, approximately 400–500 ms initially.

Exact timings will be tuned visually.

### 7.7.2 Independent steady-clock timing

The skipped-beat animation uses:

```
std::chrono::steady_clock
```

It is independent of the regular virtual-time clock.

Calling:

```
heartbeat.skip_beat();
```

records the start time and activates the temporary overlay.

The existing UI refresh timer continues drawing frames.

No additional asynchronous timer, event registration, or callback is required.

### 7.7.3 Lazy completion

The skipped-beat animation is evaluated when `symbol()`, `color()`, or `advance_time()` is called.

While active, `symbol()` and `color()` return the skipped-beat animation's values.

After its real-time duration expires, they return the regular heartbeat's recovery appearance at maximum dot size.

On the next `advance_time()` call after expiration:

1. Clear the skipped-beat state.

2. Position the regular virtual clock at the maximum-size phase.

3. Resume normal progression.

This avoids needing a completion callback for the skipped-beat animation.

### 7.7.4 Multiple errors

Initial policy:

- If an error animation is already active, ignore additional `skip_beat()` requests until it completes.

- Continue recording every actual error in statistics.

- Avoid endlessly restarting the red animation when many files fail rapidly.

### 7.7.5 Start and stop

`stop()` disables the heartbeat display.

When stopped:

```
○
```

is always returned, in a neutral dim color.

`start()` re-enables the heartbeat.

The normal clock state may be preserved on stop so the animation can resume without resetting its random phase.

`advance_time()` should have no effect while stopped.

## 7.8 UI integration with Boost.Asio

The master has one central event loop.

Processing completion events and UI rendering events are handled independently.

### 7.8.1 Processing event

When a worker reports a result:

1. Update master statistics.

2. Update per-worker statistics.

3. Update folder statistics.

4. Add error details if necessary.

5. Advance the corresponding heartbeat when in completion-driven mode.

6. Trigger `skip_beat()` for failures.

7. Dispatch the next job.

### 7.8.2 Rendering event

Every approximately 50 ms:

1. Advance timed heartbeats if calibration is incomplete.

2. Read the current UI state.

3. Sample heartbeat symbols and colors.

4. Render the dashboard.

5. Schedule the next UI refresh.

The renderer must not be called separately for every completed file.

The UI should maintain consistent alignment and avoid excessive terminal output where practical.

The folder list may grow vertically, pushing the errors further down the terminal rather than forcing the interface into a fixed-height viewport.

---

# 8. Packaging and Dependencies

## 8.1 Final executable

Produce one standalone executable per supported platform:

- `scripttool.exe` — Windows.

- `scripttool` — Linux.

Compile or link the relevant components into it:

- Master.

- Worker.

- Shared IPC code.

- Rotor implementation.

- Zlib.

- pycdc.

- Python 2.7.3 interpreter library.

- Required supporting libraries and application resources.

Python-related modules required for verification must be made available without requiring a separately installed Python runtime.

The exact method of bundling those resources remains an implementation detail.

Avoid runtime extraction of secondary executables.

Static linkage must be confirmed for each dependency on both Windows and Linux.

Platform system-library dependencies may still exist, especially on Linux.

## 8.2 Licensing

The complete application will be distributed under GPLv3.

Preserve:

- pycdc GPLv3 licensing requirements.

- Historical rotor copyright and permission notices.

- CPython licensing notices.

- Zlib licensing notices.

- Notices for all other bundled third-party dependencies.

Distribute the corresponding source code and required build information in compliance with GPLv3.

---

# 9. Testing and Implementation Plan

## 9.1 Testing strategy

Implement independently testable components.

### 9.1.1 Native transformations

Test byte reversal, XOR masking, zlib decompression, and rotor compatibility against known outputs from the existing application.

### 9.1.2 Bytecode restoration

Test ordinary Python 2.7 bytecode decoding and re-encoding before testing shuffled and fused custom opcodes.

Cover:

- Absolute and relative jumps.

- `EXTENDED_ARG`.

- Nested code objects.

- Line-number-table relocation.

- Invalid or truncated instructions.

### 9.1.3 Python integration

Test pycdc integration, recompilation, and the existing verification module separately.

### 9.1.4 Worker infrastructure

Test:

- Persistent worker communication.

- Ordinary job failures.

- Unexpected process termination.

- Worker replacement.

- Job identity and result association.

- Safe shutdown.

### 9.1.5 Terminal UI

Test:

- Small and large terminal dimensions.

- Unicode symbol alignment.

- Flexible core-statistics layout.

- Adaptive folder-column sizing.

- Vertical folder-table growth.

- Errors being pushed below the visible terminal area.

- ETA formatting.

- Rapidly changing counters.

- Randomized heartbeat phases.

- Initial timed animation.

- Global calibration transition.

- Completion-driven animation.

- Skipped-beat overlay.

- Stopped and restarted heartbeats.

The heartbeat should be unit-testable using an injectable clock or explicit time values, even if its production interface uses `steady_clock` internally.

## 9.2 Implementation priorities

Suggested implementation sequence:

1. Establish CMake project and static-library boundaries.

2. Implement dual-mode executable entry point.

3. Implement the common IPC protocol.

4. Implement persistent Boost.Process workers and Asio dispatch.

5. Implement worker error reporting and crash recovery.

6. Implement native file transformation stages.

7. Implement Python bytecode IR and restoration.

8. Integrate pycdc.

9. Integrate Python 2.7.3 recompilation and verification.

10. Implement terminal UI, statistics, and heartbeat animation.

11. Verify static packaging on both platforms.

12. Perform end-to-end and performance testing.

The terminal UI and heartbeat can be developed independently using simulated job events before the complete processing pipeline is functional.

---

**Implementation note:** This document describes the intended architecture and behavior. Implementation details not explicitly fixed should be chosen for simplicity, reliability, and cross-platform maintainability.

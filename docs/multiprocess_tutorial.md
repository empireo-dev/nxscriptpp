# Multiprocess tutorial: how our master and workers communicate

This walkthrough follows the current implementation in nxscriptpp. It explains the infrastructure we have now, including places where processing and recovery are still drafts.

Read it alongside these files:

| File | Responsibility |
| --- | --- |
| [main.cpp](../src/main.cpp) | Choose master or worker mode; start the master |
| [master.h](../src/master.h), [master.cpp](../src/master.cpp) | Own child processes, distribute jobs, collect results |
| [worker/worker_main.cpp](../src/worker/worker_main.cpp) | Receive messages, call the persistent Worker, send results |
| [worker/job_io.cpp](../src/worker/job_io.cpp) | Dispatch commands and read/write files outside Worker |
| [worker/worker.h](../src/worker/worker.h), [worker/worker.cpp](../src/worker/worker.cpp) | Own processing tools; eventually perform each job |
| [ipc/protocol.h](../src/ipc/protocol.h), [ipc/protocol.cpp](../src/ipc/protocol.cpp) | Turn requests/results into bytes and back |

## 1. The pieces, before following the code

### Processes and objects are different things

A **process** is a running instance of the executable, with its own memory. A C++ **object** is something living inside one process.

We build one executable, then run several instances of it:

```text
nxscriptpp launched by the user       -> master process
nxscriptpp launched with worker flag  -> worker process 0
nxscriptpp launched with worker flag  -> worker process 1
...
```

Every process starts in the same `main()`. The hidden worker argument makes a child take the `worker_main()` branch. Without that argument, it continues through master initialization.

The master process contains one `Master` object and several `WorkerSlot` objects. Each child process contains its own `Worker` object. A `WorkerSlot` is the master's record of a child, not the child's actual `Worker` object.

Memory is separate. The master cannot call a member function on the child's `Worker`, and a pointer in the master cannot identify an object in the child. Instead, it sends bytes describing a job.

### What the two Boost libraries do

**Boost.Process v2** launches the child executable, connects its standard streams, and provides process operations such as waiting for termination.

**Boost.Asio** manages the master's pipe reads/writes and process-wait completions through an event loop. It lets the master wait for many children without dedicating a master thread to each child.

The application-specific **IPC protocol** defines what the bytes mean. IPC means interprocess communication. Boost does not know what a job, operation, or result is; our protocol supplies those definitions.

### The communication channels

Each child has two one-way framed IPC pipes and a separate diagnostic pipe:

```mermaid
flowchart LR
    M[Master process] -->|Job and stop frames| I[Child stdin]
    I --> W[Worker process]
    W -->|Result frames through saved output handle| O[Master readable pipe]
    O --> M
    W -->|Diagnostics through stderr| D[Master diagnostic pipe]
    D -->|Captured by UI or forwarded to stderr| M
```

The names `worker.input` and `worker.output` describe the child's direction:

| Master-side member | Asio type | Master action | Child-side connection |
| --- | --- | --- | --- |
| `input` | `writable_pipe` | Write requests | Child stdin |
| `output` | `readable_pipe` | Read results | Initially child stdout; then a private saved handle |
| `diagnostics` | `readable_pipe` | Drain tool output | Child stderr |

The master's own stdin and stdout are not consumed by these connections. The master dashboard uses the terminal independently of worker IPC.

## 2. How `init_workers()` sets up the pool

### Step 1: `main()` calculates the requested count

After parsing arguments, `main()` checks worker mode. In master mode it:

1. Calls `std::thread::hardware_concurrency()` and clamps a zero result to one.
2. Constructs `Master`, whose constructor discovers qualifying files and creates `_jobs`.
3. Calls `eval_core_count(master.get_jobs(), max_core_count)`.
4. Calls `master.init_workers(core_count)`.
5. Calls `master.run()`.

The current heuristic returns zero for no jobs. Otherwise it requests `1 + jobs.size() / 128`, capped at the supplied maximum. For example, 128 jobs request two workers, if the cap permits it.

That OS count is a limit on how many workers we create. The implementation does not currently pin workers to particular CPU cores; the OS schedules them.

### Step 2: reject initialization after dispatch has started

`init_workers()` checks `_run_started`. Once dispatch has begun, adding workers is rejected with `std::logic_error`.

The method clears `_workers_initialized` while attempting initialization. It sets it again only after the operation succeeds and the pool is nonempty. That flag is a guard against running jobs with no initialized workers; it is not a readiness response from the child.

### Step 3: clamp the requested pool size

```cpp
const auto target = std::min(count, _max_core_count);
```

The constructor supplied `_max_core_count`. A caller cannot bypass that cap by passing a very large request.

`target` is the desired total pool size, not a number of additional workers. The method only grows the pool. Calling it with a smaller count does not remove existing workers.

### Step 4: find our own executable

```cpp
const auto executable = boost::process::v2::ext::exe(
    boost::process::v2::current_pid());
```

This obtains the executable path for the current process, so the master can launch another instance of itself.

### Step 5: construct each `WorkerSlot`

The loop creates `std::unique_ptr<WorkerSlot>` entries until the pool reaches `target`.

A slot holds:

- An ID, assigned from the current pool size.
- A writable pipe for requests.
- A readable pipe for results.
- A Boost.Process child-process object.
- An optional `current_job` ID for failure accounting.

The slot constructor initializes the two pipe objects with `_io_context`, then constructs `child`:

```cpp
child(context, executable, {worker_mode_argument},
      boost::process::v2::process_stdio{input, output, {}})
```

Constructing `child` launches the OS process. `process_stdio` connects stdin and stdout to the pipes; the third binding connects stderr to its own diagnostic pipe. A separate coroutine drains it, preventing verbose tools from blocking on a full pipe. Boost handles the corresponding pipe connections during launch.

The child starts immediately. It does not wait for the master to call `_io_context.run()` before entering its own `main()`.

### Step 6: the child enters worker mode

The child parses its hidden argument and enters `worker_main()`. It initializes IPC, creates a persistent `Worker`, and blocks waiting for its first message.

`init_workers()` does not send a job or perform a startup handshake. Successful process creation does not prove that all child initialization has succeeded. An early child failure is discovered when dispatch later encounters a closed pipe or abnormal exit.

### Why use `unique_ptr` for slots?

The vector may move its `unique_ptr` entries as it grows, but the pointed-to slots remain at stable addresses. The dispatch coroutines and completion handlers refer to those slots.

The `Master` owns them for the duration of `run()`. They are not temporary objects created inside the dispatch loop.

## 3. How the master's `run()` starts dispatch

### Step 1: check the initial state

`Master::run()` returns normally if there are no qualifying jobs. Otherwise it rejects a missing worker pool or a second attempt to run dispatch.

It marks `_run_started`, reserves result storage, and creates `first_worker_error`, which will retain the first infrastructure exception reported by a dispatch coroutine.

Before dispatch it also reserves the applicable diagnostic directories in the output: `_failed` for pack/unpack and `_unverified` for unpack/decompile. If a name already exists, it increments that category's suffix. The chosen absolute roots travel with every request so workers agree on the run's directories. The master's destructor removes a reserved directory only if it is empty.

### Step 2: start one coroutine per worker

For each slot, `run()` calls:

```cpp
boost::asio::co_spawn(
    _io_context,
    dispatch_worker(*worker),
    completion_handler);
```

A coroutine is a function whose execution can suspend and later resume with its local state intact. Here, each coroutine coordinates one child's entire sequence of jobs.

`co_spawn` schedules that coroutine on the Asio context. It does not launch another OS process or create a dedicated thread. The child process was already launched by `init_workers()`.

The completion handler runs when that coroutine finishes or fails. Its `std::exception_ptr` is empty for normal completion and holds the exception for failure.

### Step 3: run the event loop

```cpp
_io_context.run();
```

This call runs scheduled coroutine work and processes asynchronous completions. It waits when there is outstanding work but nothing ready to execute. It returns when the scheduled work has finished and no outstanding work remains in this context.

Our program calls it on one master thread. Consequently, only one master coroutine or completion handler executes at a time.

The `{1}` in `_io_context{1}` is a concurrency hint, not a mechanism that prevents someone from calling `run()` on additional threads. Our current single-thread behavior comes from how we actually use the context.

## 4. One trip through `dispatch_worker()`

### Step 1: prepare the common paths

Each dispatch coroutine calculates absolute input/output roots. If input is a single file, its parent directory becomes `input_root`.

This preparation happens once per coroutine, before its job loop.

### Step 2: claim the next job

```cpp
const auto& job = _jobs[_next_job++];
worker.current_job = job.id;
```

All dispatch coroutines share `_next_job`. There is no `co_await` between checking the queue condition and claiming the item, and these operations execute on the same thread. Therefore, two coroutines cannot claim the same item in our current implementation.

This scheduling is safe because of the single-thread execution model, not because `++` is an atomic operation.

`current_job` lets the completion handler identify the job if the child or connection fails before returning a result.

### Step 3: construct and serialize the request

The master creates a `JobWire` containing the job ID, operation, input path, roots (including artifact roots), overwrite option, optional script path, force-uncompyle6 retry flag, and optional `stop_before` stage for checkpoint recovery after a crash.

`encode_job_frame()` serializes it into a byte vector. We do not write the memory representation of the C++ struct: it contains paths and optional values whose internal layout is unsuitable for communication between processes.

Only job descriptions travel over IPC. Script contents are not sent through these pipes. The worker processing code is intended to read/write the files itself.

### Step 4: asynchronously write the complete frame

```cpp
co_await asio::async_write(
    worker.input, asio::buffer(frame), asio::use_awaitable);
```

Read this as: “write all these bytes; if completion requires waiting, suspend this coroutine and let the event loop run other work; resume here when the operation completes.”

`async_write` is a composed operation: it handles partial lower-level writes until the whole buffer has been transferred or an error occurs. It does not mean the worker has finished the job, or even that the worker has read every byte yet.

`use_awaitable` chooses the coroutine interface. With this form, an I/O error is reported by throwing when the coroutine resumes.

`asio::buffer(frame)` describes existing memory; it does not make a copy. The coroutine retains the local `frame` vector while suspended, so its bytes remain valid until the awaited write completes. An asynchronous operation generally requires its buffers to outlive that operation.

### Step 5: read the result header, then its payload

The coroutine awaits an exact four-byte header, decodes the payload size, allocates a payload buffer, and awaits that many bytes.

`async_read`, like `async_write`, handles partial transfers. A pipe is a byte stream: a single write by one process is not guaranteed to correspond to a single read by the other.

While this coroutine is waiting for its child, the event loop can serve every other worker.

### Step 6: validate and record the result

Progress payloads are decoded and their job IDs checked before updating the slot stage and recovered output-relative path and reading the next frame. For the final result, `decode_result()` validates the payload. The master also checks that `result.id == job.id`. Results include normal output and artifact paths, processing stage, failure category, duration, and an explicit flag for skipped existing output.

A different ID is a protocol failure. It would mean that the response does not belong to the one job this slot is waiting for.

The master appends the result and clears `current_job`. A reported processing failure is still a valid result; the coroutine can continue and send another job.

### Step 7: repeat, or stop the child

The coroutine returns to the shared queue. A fast worker can therefore claim more jobs than a slow worker. Jobs are assigned as workers become available, rather than divided into fixed batches in advance.

Each worker has at most one job in flight. Result order follows arrival/handling order, which can differ from discovery order; the IDs identify jobs independently of vector position.

When no jobs remain, this coroutine:

1. Sends a stop frame to its child.
2. Closes its request pipe.
3. Asynchronously waits for the child to exit.
4. Closes the result pipe.
5. Throws if the exit status is nonzero.

Closing a pipe and waiting for a process are different operations. Waiting observes the child's termination and collects its exit status.

## 5. What the worker does in its loop

### Step 1: prepare binary IPC

`init_ipc()` puts stdin/stdout into binary mode on Windows, avoiding text-mode byte transformations. It also unties `std::cin` from `std::cout`, so input operations do not automatically flush ordinary stdout.

### Step 2: protect the result pipe from library output

Initially, child stdout is the pipe back to the master. Sending a debug line or Python `print` into it would corrupt the binary protocol.

`open_ipc_output()` therefore:

1. Flushes stdout.
2. Duplicates its OS file descriptor, preserving another handle to the result pipe.
3. Wraps that saved handle in a binary `FILE*`.
4. Redirects ordinary stdout to stderr.

The saved descriptor still points to the original pipe. Redirecting stdout does not redirect that duplicate.

`IpcOutputBuffer` adapts the saved `FILE*` to C++'s `std::streambuf` interface. A dedicated `std::ostream output` uses it for protocol messages. Its write/flush operations become `fwrite`/`fflush` on the saved pipe.

The resulting routing is:

```text
protocol writer -> private ostream -> saved descriptor -> master
ordinary stdout -> stderr                             -> diagnostic pipe
ordinary stderr                                       -> diagnostic pipe
```

The custom stream buffer is an adapter between two I/O interfaces. It is not an additional process or communication channel.

### Step 3: create one persistent processing object

```cpp
Worker worker;
```

This is outside the message loop. Its lazy tools can survive across jobs. The transport loop does not recreate the processing object for every input file.

Worker exposes one buffer-based method for each of the eight commands. Pack and unpack each spell out their own full sequence using the persistent tools. Worker does not perform filesystem I/O or depend on WorkerJob.

### Step 4: block until a message arrives

```cpp
while (auto payload = ipc::read_message(std::cin)) {
    // ...
}
```

The worker uses ordinary blocking reads. It has only one request stream and processes one job at a time, so it does not need its own Asio event loop here.

Blocking this worker does not block the master or other workers: they are separate processes.

### Step 5: recognize stop or decode a job

A valid stop message returns zero from `worker_main()`. Otherwise, the worker requires a job message and decodes it.

It converts `JobWire` to `WorkerJob`. The job ID stays in the transport layer; the processing object receives the operation and paths without needing to know about scheduling or message framing.

### Step 6: call the processing object and form a result

The loop starts a steady-clock timer and calls `execute_job(worker, job, message.id, progress_callback)` in `worker/job_io.cpp`. That function reads the input, dispatches to the appropriate Worker method, checks its returned error/category, and publishes the returned buffer into the normal output or the appropriate artifact tree. It returns the result for IPC. Worker methods receive buffers and individual arguments, rather than WorkerJob.

A caught processing exception becomes a `Failure` inside the result. It does not terminate the worker loop. The worker records elapsed microseconds, serializes the result, writes it to the dedicated output stream, and flushes it.

The duration measures `execute_job()`, including file I/O and the command method. It excludes time waiting for the next request and sending the result.

Protocol decoding and result-writing errors occur outside the processing catch block. Those errors leave the loop instead of being converted into ordinary processing failures.

## 6. What the messages look like

Every message has the same outer frame:

```text
[4-byte unsigned payload length, little-endian][payload]
```

The length excludes the four-byte header. Our protocol rejects zero-sized payloads and payloads over 1 MiB.

The payload starts with one byte identifying its type:

| Value | Message | Direction |
| --- | --- | --- |
| 1 | Job | Master to worker |
| 2 | Result | Worker to master |
| 3 | Stop | Master to worker |

A stop frame is exactly these five bytes:

```text
01 00 00 00  03
-----------  --
length = 1   stop
```

A job payload contains, in order:

```text
job type: 1 byte
job ID: 8 bytes
operation: 1 byte
input path
input root
output root
overwrite flag: 1 byte
script-path-present flag: 1 byte
optional script path
force-uncompyle6 flag: 1 byte
failed artifact root
unverified artifact root
stop-before-present flag: 1 byte
optional stop-before stage: 1 byte
```

A progress payload contains its one-byte message type, eight-byte job ID, one-byte ProcessingStage, and output-relative path (empty until known). Compound commands report before each tool stage; standalone commands report reads, their tool stage/backend and publication. The uncompyle6 stage includes recompilation and verification inside PythonTools.

A result payload contains:

```text
result type: 1 byte
job ID: 8 bytes
failure-present flag: 1 byte
if failure is present:
    failure stage: 1 byte
    error message string
    processing stage: 1 byte
    failure kind (failed/unverified): 1 byte
duration in microseconds: 8 bytes
output-relative path
artifact path relative to output root (empty when none)
skipped-existing-output flag: 1 byte
```

Integers are little-endian. A string is a four-byte byte-count followed by its bytes. Paths use the same string encoding with UTF-8 and generic path separators. Boolean fields must be zero or one. The decoder also rejects invalid enums, truncated fields, and trailing bytes.

These rules are our serialization format. Sharing a C++ header between master and worker does not by itself serialize anything.

## 7. A complete two-worker example

Suppose the queue contains jobs 0, 1, and 2:

```mermaid
sequenceDiagram
    participant M as Master event-loop thread
    participant A as Worker process A
    participant B as Worker process B
    M->>A: Job 0
    M->>B: Job 1
    Note over M: Both dispatch coroutines await results
    B->>M: Result 1
    M->>B: Job 2
    A->>M: Result 0
    M->>A: Stop
    Note over M,A: Await A's exit
    B->>M: Result 2
    M->>B: Stop
    Note over M,B: Await B's exit
    Note over M: io_context.run() returns after all work finishes
```

The workers perform CPU work concurrently in separate processes. In the master, the coroutines take turns executing short pieces of scheduling/I/O code on one thread.

Suspending a coroutine preserves its local state. It does not suspend the event loop, and it does not suspend the child process.

## 8. Failure handling and shutdown

### An ordinary processing error

The worker catches the processing exception and returns a failure result. The master stores that result, clears the slot's current job, and keeps dispatching. At the end, `main()` returns a failure exit code if any stored result contains a failure.

Pack/unpack return the last fully completed stage buffer on a tool failure, and the I/O layer saves it under the reserved `_failed` tree. First-stage failures have no checkpoint. If both decompilers produce compilable source but both fail native verification, unpack and standalone decompile instead save the last rejected `.py` under `_unverified`. These are still failed results, never normal outputs. [worker_paths.md](worker_paths.md#failure-artifacts) describes the exact paths and stage products.

### A child crash or protocol/pipe failure

The master reads zero or more progress frames before the final result. Each contains the job ID, current processing stage and the resolved output-relative path when known. The worker flushes an update before entering a tool stage. Worker itself only calls a transport-neutral callback; worker_main translates it into IPC.

When the response pipe breaks, dispatch_worker closes both endpoints, terminates and asynchronously reaps the child. For decompile/unpack, if the last stage was pycdc (or its verification) and the job has not already been retried, it sets JobItem::force_uncompyle6, creates a replacement process and pipes in the same slot, and resends that job. JobWire and WorkerJob carry this flag; the new process rereads the original input and bypasses pycdc. Other queued jobs keep their normal backend choice.

If unpack then crashes in uncompyle6, processing is terminal, but its in-memory checkpoint died with the process. One more replacement request sets `stop_before` to reconstruct the decrypted/restored `.pyc` without entering either decompiler. It publishes that bytecode under `_failed`, and the master records the original communication failure with the recovered artifact path. The same checkpoint-only request handles unpack deobfuscation crashes and pack obfuscation/encryption crashes, saving the preceding successful stage. It never retries a first-stage crash to manufacture a checkpoint. Standalone commands have no `_failed` checkpoint recovery.

For example: unpack reports `pycdc`, crashes, retries with forced uncompyle6, reports `uncompyle6`, crashes, and receives one checkpoint-only request. That request runs decrypt and deobfuscate, saves stock `.pyc`, and returns. If checkpoint reconstruction also crashes, the job ends without an artifact. Retries are bounded; each job gets one final result and subsequent queued jobs continue. Worker replacement never increases the configured worker count.

The co_spawn completion handler remains a final safety net for errors escaping recovery, such as failure to launch a replacement or failure during shutdown. It records any in-flight job failure and retains the infrastructure exception. Other slots continue; any undispatched jobs left after all slots stop are recorded as failures.

There is no processing timeout yet; a stuck tool can still keep the master waiting. The large-literal workaround now runs inside the uncompyle6 stage; PythonTools verifies restored source and can try an ordinary candidate if compaction fails. It does not supply a wall-clock timeout.

### A closed request pipe

The worker distinguishes clean EOF before the next frame from EOF halfway through a frame:

- No bytes of a new header, followed by EOF: normal end of input; exit the loop.
- A partial header or partial payload: protocol error; throw.

If the master dies and its pipe handles close, a worker waiting for a new message can exit on EOF. A worker already processing does not automatically get interrupted by this read loop; a later result write may fail, or it may reach the next read and see EOF. There is no explicit cross-platform parent-death kill mechanism in this code.

## 9. Reading the coroutine-related C++ syntax

| Expression | Meaning here |
| --- | --- |
| `awaitable<void>` | A coroutine result managed through Asio, with no returned value |
| `co_await operation` | Wait for this operation, suspending this coroutine when necessary |
| `use_awaitable` | Request Asio's coroutine-based completion interface |
| `co_spawn(context, task, handler)` | Schedule a coroutine and specify how its completion is handled |
| `std::exception_ptr` | A retained exception that can be rethrown later |
| `std::optional<id>` | Either an ID is present, or this slot has no current job |

The completion lambda captures `[this, worker, &first_worker_error]`:

- `this` copies the pointer to the owning `Master`.
- `worker` copies the pointer to this particular slot.
- `&first_worker_error` refers to the local variable in `Master::run()`.

That reference remains valid because `run()` stays inside `_io_context.run()` while these tasks and completion handlers execute. The slots and `Master` also remain alive throughout this interval.

A useful reading order in the editor is `main()` -> `init_workers()` -> `WorkerSlot` constructor -> `Master::run()` -> `dispatch_worker()` -> `worker_main()` -> protocol helpers. Follow one job from serialization to result validation before tracing several workers at once.

## 10. UI observer and refresh timer

`main()` passes a Dashboard observer to `Master::run()`. It starts a 50 ms timer on the same Asio context and reads the live statistics there. Result notifications update the heartbeat state without drawing. When the last dispatch coroutine exits, its completion handler stops the observer timer so it cannot keep the loop alive. The final report follows loop completion and final statistics. The diagnostic-pipe coroutine supplies bounded worker log tails to the observer; without an observer, it forwards bytes to stderr. See [ui.md](ui.md) for animation, resize and plain-output behavior.

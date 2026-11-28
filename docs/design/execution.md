# Execution and worker recovery

The application uses one executable for the command-line process and its child
workers. The parent owns the input queue, dispatch, and run statistics. Each
child processes one file at a time and keeps its compiler, decompilers, and
rotor state for reuse. Process isolation lets the parent replace a worker
whose native decompiler crashes without losing the remaining queue.

## Scheduling and process lifetime

The parent scans the input for regular files with the command’s extension.
It sizes the pool from the job count, starting at one worker for a nonempty
queue and adding one per 128 jobs up to the reported logical CPU count. Each
logical worker slot claims a job when it is free. One Boost.Asio event loop
drives all parent-side dispatch and progress updates, so queue and statistics
updates are serialized. Worker numbers stay stable across process replacement.

The parent finds its own executable and launches it in worker mode with
Boost.Process. A child exits on a stop frame or on EOF between requests. Once
the queue drains, the parent sends stop frames and waits for the children.

## Worker protocol

Each child has a request pipe, a framed reply pipe, and a separate pipe for
ordinary tool output. The child duplicates the reply handle before redirecting
ordinary stdout to stderr. That keeps C, C++, and Python output off the
framed channel. The parent drains the third pipe asynchronously so a verbose
tool cannot stall on a full pipe.

Frames have a four-byte little-endian payload length, followed by a message
type and fields. Frame payloads are limited to 1 MiB. Paths travel as UTF-8,
and the parent checks that progress and result IDs match the active job.
A loose-file worker reads the input itself. For archive jobs, the request
frame declares the length of the decoded entry bytes sent immediately after it.

| Message | Purpose |
| --- | --- |
| Job | Input path, operation, output roots, and options for a single file. |
| Progress | Job ID, processing stage, and output path when known. |
| Result | Final status and output information for the job. |
| Stop | End the child’s request loop. |

## Recovery

A normal conversion error returns a result and leaves the process available
for another job. Broken IPC causes the parent to reap and replace the process.
When a worker dies during pycdcplus decompilation or verification, the
replacement retries that input through uncompyle6. A compound job that dies
after reaching a recoverable bytecode stage can be replayed once up to the
failed stage to recover the last completed intermediate. The result retains
the original failure. Both decisions use the last progress frame received.

Other jobs continue as slots become available. If the pool cannot continue,
the parent records the undispatched jobs as failures. Recovery reacts to
process or IPC failure and has no production wall-clock deadline for a worker
that is still running.

[Parent and scheduling](../../src/master.cpp) · [Protocol](../../src/ipc/protocol.cpp) ·
[Worker loop](../../src/worker/worker_main.cpp) · [Recovery tests](../../tests/recovery_test.cpp)

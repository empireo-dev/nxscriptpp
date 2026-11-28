# Progress and terminal rendering

`RunStatistics` owns counts, current jobs, stage information, and errors.
The parent updates it on the same event loop that dispatches work. The
renderer observes that state through `RunObserver`, which also lets tests
exercise the scheduler without a terminal.

## Counters and timing

The parent records one completion per job, including skips and failures.
Folder totals use the first component of the resolved output path. Failures
before path resolution are counted separately. Average job duration starts
when a slot claims the job and includes any retry in that slot.

Workers return the decompiler and verification tier that accepted the final
source. The parent counts that pair once when the job writes its output.

ETA divides the number of remaining jobs by recent completion throughput.
It samples wall time and completions at one-second intervals over a
two-minute window and gives more weight to recent intervals. Intervals with
no completions count toward the rate. The dashboard samples its displayed
averages and ETA once a second, while counts and current stages can update
on each redraw.

## Rendering

A 50 ms Asio timer drives the FTXUI dashboard on the parent’s event loop.
Each worker slot has a green status dot. A failed job turns its slot red for
four presented frames. Frames dropped during a resize do not count toward
the four.

The live view uses an alternate screen. It limits rows and columns to the
viewport and drops a frame if the window changes size before the write. The
final report leaves the alternate screen and includes all folders and errors.
With redirected output or a terminal that cannot display the live view, the
dashboard emits a plain final report.

[Statistics](../../src/statistics.h) · [Dashboard](../../src/ui/dashboard.cpp) ·
[Terminal handling](../../src/ui/terminal.cpp)

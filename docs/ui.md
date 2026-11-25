# Terminal dashboard

The normal CLI displays a colored FTXUI dashboard automatically. Command syntax is
unchanged. `Master::run(RunObserver*)` supplies event notifications; the concrete
`ui::Dashboard` observes statistics and owns an Asio steady timer. The existing
master event loop runs both dispatch and the 50 ms UI refresh. Completion events
update heartbeats but never redraw the terminal themselves. The last dispatch
coroutine stops the refresh timer, allowing the loop to drain even when workers
fail; the final report is rendered after statistics have been finalized.

## Display

The dashboard contains the logo, totals/average/progress/elapsed/ETA, failures by
stage, worker rows, all resolved top-level folders, and recent errors. Skips and
unverified failures remain explicit. A logical worker ID identifies a stable pool
slot; it does not imply CPU affinity. Worker rows show current resolved paths
when available, otherwise original input paths, plus the current processing stage.

Folders are displayed in two side-by-side table columns on normal-width terminals
(78 columns or wider), with repeated numeric headers. Reading down the left column
and then down the right preserves alphabetical order, with `[root]` first and
`[unresolved]` last. Very narrow terminals fall back to one column. Labels abbreviate
when needed; full error paths remain available in the final report.

`Good` counts newly published outputs. `Skipped` means an existing regular output
file was preserved because overwrite was disabled; it is separate from both good
and failed. `[unresolved]` counts failures before an output path was recovered,
for example an invalid encrypted input. It is not an actual output directory.

The live display uses an alternate terminal screen and replaces rows in place,
within the current terminal dimensions. It never appends live frames to scrollback,
even when the workload has more workers, folders or errors than fit on screen.
Overflow notes identify entries retained for the final report. Resizing redraws
the viewport. Normal teardown and SIGINT/SIGTERM restore the original screen and
cursor; console mode/codepage are also restored on Windows. The final report is
printed once to the ordinary terminal, with every folder and error retained.

FTXUI's statically linked DOM and screen libraries provide framed panels, table
separators, color and the progress gauge; its component event loop is not used.
The pinned, unmodified MIT source archive and license are bundled under
`third_party/ftxui`, so configuration needs no new network download.

Average times (global and per worker) and ETA are sampled for display only once
per second. Counts, progress, file names and heartbeats still update at 20 FPS.
Completion forces a final timing sample. The statistics themselves remain live.

When stdout is redirected, `TERM` is absent/dumb on Linux, or the Windows console
cannot enable VT output, only one plain final report is emitted. It retains table
frames but contains no ANSI escapes. `NO_COLOR` disables styling while retaining
interactive refresh. A non-UTF-8 Linux locale uses ASCII border and heartbeat
fallbacks. Unicode paths are sanitized before FTXUI sees them.

## Heartbeats

`HeartbeatUI` owns the five-size weighted animation, an independent color cycle,
a randomized initial phase, a stopped state and a 450 ms error overlay. Its clock
can be supplied by tests. Before 64 global completions, each refresh advances
running heartbeats (an initial 150-step cycle at 20 FPS, or 7.5 seconds). Calibration runs once:

```
average per worker = elapsed * worker count / completed jobs
jobs per cycle = 5 * clamp(round(1.5 seconds / average per worker), 1, 4096)
```

Both regular timing modes are five times slower than the initial implementation.
Changing the scale preserves size and color phase. The short 450 ms failure
overlay is independent of that regular pulse speed. Afterwards only completed
jobs advance regular animation time; refresh ticks still evaluate error-overlay
expiry. A failure briefly shows the current size, a small red dot, a large bright
red dot and recovery at maximum size. Repeated failures do not restart an active
overlay. Stopped workers display a dim hollow circle. Slot animations survive
process replacement.

## Worker diagnostics

A third pipe per worker carries stderr separately from framed results. The master
drains it asynchronously throughout the child's lifetime, including replacements,
so verbose tools cannot block waiting for a full stderr pipe. With the dashboard,
up to the last 8 KiB per logical worker are retained and shown after the final
error list. These are diagnostic tails, not the full structured error history.
Without an observer (including benchmark probes), diagnostics are forwarded to
master stderr as before. Control characters and terminal escape sequences in paths,
messages and diagnostic tails are sanitized before display.

## Preview and checks

With `NXSCRIPTPP_BUILD_TESTS=ON`, build and run `build/ui_preview` (or the
corresponding Windows executable). It simulates 96 jobs across three slots, including
skips and verification failures, without touching game data. It exercises timed
animation, calibration and completion-driven animation on the same loop. Redirect
its output to see the plain report. It is a development tool, not an app command.

`terminal_dashboard` checks animation timing/recovery/calibration, stop/start,
Unicode truncation, escape sanitization, narrow/wide layouts, two-column folders, viewport limits, one-second timing
samples and complete final errors. `worker_crash_recovery` checks observer notifications through process death
and drains a diagnostic burst larger than typical pipe capacity. Existing real
command-flow tests remain in place. Windows code is implemented but still needs
native Windows Terminal/font and build validation.

The console support follows Microsoft's
[VT sequence documentation](https://learn.microsoft.com/en-us/windows/console/console-virtual-terminal-sequences)
and [GetConsoleMode documentation](https://learn.microsoft.com/en-us/windows/console/getconsolemode).
Existing output mode and codepage are restored on ordinary teardown.

For the Linux terminal-emulator checks, optionally install `pyte==0.8.2` and run
`python3 tools/check_ui_terminal.py` after building `ui_preview`. It checks zero
live scrollback growth, resizing, timing cadence, final-report completeness and
Ctrl+C restoration. This developer-only Python dependency is not part of the app.

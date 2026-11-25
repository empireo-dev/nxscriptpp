# Terminal dashboard

The normal CLI now displays the dashboard automatically. Command syntax is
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

Normal folder rows sort alphabetically between `[root]` and `[unresolved]`.
Names use approximately 20–40 columns when space permits. Long filenames and
folder labels are abbreviated; full paths remain in final error details.
Narrow terminals switch to multiple lines per worker/folder and wrap totals.
There is no fixed folder row limit.

The live error section shows the last three errors with short message excerpts;
the final report prints **every** retained error with its full message, original
input, recovered output, failed stage and artifact path. Worker crash/IPC failures
and unverified source have distinct labels. Artifact paths are relative to the
requested output directory. Empty selections print an explanation and exit
normally.

This is a small native ANSI renderer, with no new rendering dependency, raw input
mode, alternate screen, or hidden cursor. Within a screen it updates the existing
rows. As the table grows past the viewport, it scrolls naturally and refreshes the
visible tail. Offscreen scrollback is historical; a final report taller than the
viewport is printed afresh so every final row is available to review. Terminal
resizing starts a fresh frame. Resize/scroll behavior deliberately favors retaining
terminal history over keeping the header permanently pinned.

When stdout is redirected, `TERM` is absent/dumb on Linux, or the Windows console
cannot enable VT output, only one plain final report is emitted. There are no ANSI
sequences in that report. `NO_COLOR` disables colors while retaining interactive
refresh. A non-UTF-8 Linux locale uses ASCII heartbeat/ellipsis fallbacks. Unicode
path handling avoids splitting UTF-8 sequences; cell widths cover common combining,
CJK and emoji characters. Font-specific ambiguous widths may still vary.

## Heartbeats

`HeartbeatUI` owns the five-size weighted animation, an independent color cycle,
a randomized initial phase, a stopped state and a 450 ms error overlay. Its clock
can be supplied by tests. Before 64 global completions, each refresh advances
running heartbeats (an initial 30-step cycle at 20 FPS). Calibration runs once:

```
average per worker = elapsed * worker count / completed jobs
jobs per cycle = clamp(round(1.5 seconds / average per worker), 1, 4096)
```

Changing that scale preserves size and color phase. Afterwards only completed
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
Unicode truncation, escape sanitization, narrow/wide layouts and complete final
errors. `worker_crash_recovery` checks observer notifications through process death
and drains a diagnostic burst larger than typical pipe capacity. Existing real
command-flow tests remain in place. Windows code is implemented but still needs
native Windows Terminal/font and build validation.

The console support follows Microsoft's
[VT sequence documentation](https://learn.microsoft.com/en-us/windows/console/console-virtual-terminal-sequences)
and [GetConsoleMode documentation](https://learn.microsoft.com/en-us/windows/console/getconsolemode).
Existing output mode and codepage are restored on ordinary teardown.

# Python 2.7 terminal exception handlers — 2026-11-25

Fork commit: `f1fa9c6ce4c1bee8310ded2824789322c2ff2155`.
Reference: [upstream PR #578](https://github.com/zrax/pycdc/pull/578).

The fork now closes a returning or raising except arm and restores its saved
stack before reconstructing the next handler. END_FINALLY also handles a
container whose terminal handlers were already attached, retaining its else or
shared continuation. Any newly opened else region gets its own stack-history
entry. Without that entry, nested cleanup can consume a parent's stack and crash.
These changes are restricted to Python 2.7. No broad instruction-skipping loop,
new verifier rule or fallback change was introduced.

Seven native pycdc/compile/verifier round trips cover multiple typed handlers,
raise, bare except, else, nested handlers, finally and a return inside a try nested
within a handler. A standalone compiled CPython 2.7.3 fixture covers six of those
functions and passes the fork's token-comparison worker. The token expectation
allows a redundant else after returning handlers to be printed flat; native
verification independently confirms that output. All nine CTest suites pass.

The final audit reran the 2,586 saved pycdc failures and 32 relevant known-good
modules. It used one worker with 512 MiB address space, a 768 MiB RSS watchdog,
32-job recycling and a 90-second backend-stage timeout.

| Result | Count |
| --- | ---: |
| Known-good modules retained | 32/32 |
| New whole-module pycdc acceptances | 0 |
| Previously failing modules still rejected | 2,586 |
| Native crash inputs | 3, identical to the pre-patch set |
| Memory failures / timeouts | 0 / 0 |

Dispatch took 48.60 seconds; monitored peak group RSS was 114.53 MiB. This is a
failure-focused check, not a throughput benchmark. An earlier incomplete prototype
was rejected after adding crashes; its results are excluded from these counts.
The corrected stack-history handling above removes those regressions.

This fixes the demonstrated reconstruction bug but does not improve whole-module
acceptance on this sample. The aggregate remains 7,414 pycdc plus 2,315 fallback
successes (9,729/10,000). The prior failure-only manifests remain the same useful
workloads. Presence of handler returns alone did not predict module recovery.

Acceptance was tested with an instrumented copy using a temporary source tree.
The committed fork's ASTree.cpp and the bundled snapshot match that tested source.
The benchmark infrastructure stays in nxscriptpp. Linux was tested; Windows was
not run. The fork commit is local; nxscriptpp remains uncommitted.

# Python 2.7 generator-expression reconstruction — 2026-11-25

Fork commit: `7f84595890db7e19a759cc3ac8a5602bd886b2fb`.

The saved failure survey found 99 first syntax errors on lines containing lambda
output. Concrete examples included `sum((lambda .0: pass)(items))`: a hidden
<genexpr> function was being rendered as a lambda with an invalid argument name.
The fix recognizes its one-argument creation call and reconstructs the expression
using the actual outer iterable, yield and loop/filter ASTs. Generator delimiters
preserve laziness and Python's eager evaluation of the outer iterator. Captured
bindings, tuple unpacking, nested loops and supported filters remain in source.
Ordinary generator functions and existing list comprehensions retain their paths.

The supported shape is guarded: one outer-iterator load, one yield, balanced
blocks/stacks, statement-free expression loops and an implicit None return.
Nested generator construction is capped at 64 levels. Unsupported compound filter
edges still reject for fallback. None is a valid AST value, including both a None
yield and a None outer iterable. Sixteen controlled round trips and the compiled
fork fixture pass native verification; all nine CTest suites pass. No verifier
rules or uncompyle6 behavior were changed.

## Corpus check

This patch was tested against all 2,586 saved pycdc failures AND the newly fixed
[3,500-file good corpus](../pycdc-regression-3500-2026-11-25/README.md), not merely
small regression anchors. Every good input first passed a current-fork baseline.

| Outcome | Count |
| --- | ---: |
| Known-good pycdc results retained | 3,500/3,500 |
| Newly verified pycdc modules | 12 |
| Remaining pycdc failures | 2,574 |
| New total accepted modules | 0; all 12 previously passed fallback |
| Native crash inputs | Same three as before |
| Memory failures / timeouts | 0 / 0 |

The combined run uses one worker, 512 MiB address space, a 768 MiB RSS watchdog
and 32-job recycling. It took 82.40 seconds and peaked at 230.45 MiB monitored
RSS. These audit bounds preceded the new separate systemd build-scope protection.
This is not a throughput benchmark.

The incremental 10,000-file totals become 7,426 pycdc + 2,303 fallback = 9,729
accepted overall. This retains earlier verified successes; it is not a second
full 10,000-file run. The unresolved set remains 271. More generator syntax now
compiles, but other module defects or verifier limitations still prevent full
acceptance of many candidates.

## Newly verified directly by pycdc

| Input | Embedded path |
| --- | --- |
| 0a4faae0.enc | combat_logic/buff/Effect_337.pyc |
| 10f7f623.enc | combat_logic/buff/Effect_2228.pyc |
| 0f7b89a4.enc | module/mmo/comp/MMOBeastMoveComp.pyc |
| 4bc57bf4.enc | lib/pypinyin/style/bopomofo.pyc |
| 80bfcc0e.enc | lib/pypinyin/phonetic_symbol.pyc |
| 6e7c8a99.enc | combat_logic/quidditch/comp/sp_entity_comp/RelativeMoveComp.pyc |
| f62c7d53.enc | scene/decorate/EasterEggNewModel.pyc |
| 48098123.enc | lib/pypinyin/core.pyc |
| 0e26efde.enc | combat_logic/quidditch/comp/player_comp/ShootComp.pyc |
| cee6fd61.enc | lib/urllib3/filepost.pyc |
| aa083d71.enc | lib/gflags_validators.pyc |
| b304973f.enc | combat_logic/wizard_cards/WizardCardsConst.pyc |

`pycdc_failed.json` is the refreshed failure-only workload; `newly_accepted.json`
retains this patch's new fast-path regression cases. Full script candidates and
outputs stay under ignored build/audits. Archived evidence records actual audited
source hashes. The committed fork sources and bundled archive match that audited
prototype. Linux was tested; Windows was not run.


The final bundled-snapshot build and nine CTest suites also passed inside a
separate transient systemd scope, with MemoryHigh=512 MiB, MemoryMax=768 MiB and
MemorySwapMax=128 MiB. Peak cgroup memory was 414.09 MiB; no high/max/OOM events
were recorded. This includes compiler and child-process memory, unlike the
runtime-only audit RSS figures above. The fork commit is local and nxscriptpp
changes remain uncommitted.

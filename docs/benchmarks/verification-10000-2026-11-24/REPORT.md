# 10,000-script audit and three pycdc repairs

## Sample and baseline

The [manifest](manifest.json) contains 10,000 SHA-256-identified encrypted inputs
from a population of 47,438. Sampling uses seed 20261124, 1,000 inputs per file-size
decile, includes the previous 1,000-file sample, and adds 9,000 new inputs. The
largest selected encrypted input is 328,449 bytes. All inputs decrypt and
deobfuscate successfully. Audits compile and inspect code; they do not execute
game scripts. Acceptance always requires the existing native verifier.

The OS interrupted the first six-worker run. Recovery kept only 5,357 jobs with
successful native verification, a successful completion message and saved output.
The other 4,643 were rerun under memory limits. Together these disjoint shards
cover all 10,000 original hashes exactly once. An earlier memory-poisoned resume
was discarded entirely; none of its failures are used here.

| Result | Baseline | After three patches |
| --- | ---: | ---: |
| Verified through pycdc | 7,093 (70.93%) | 7,414 (74.14%) |
| Verified through uncompyle6 fallback | 2,630 | 2,315 |
| Total accepted | 9,723 (97.23%) | 9,729 (97.29%) |
| Unresolved | 277 | 271 |
| Both backends rejected without resource/crash ambiguity | 268 | 262 |
| Incomplete resource/crash cases | 9 | 9 |

The final column combines retained baseline successes and ordered failure-only
reruns. It is not a second full 10,000-file pass. In particular, 315 inputs move
from fallback to pycdc and six previously unresolved inputs become accepted.
Known-good modules are retained rather than repeatedly decompiled.

Successful verification tiers in the final combined result:

| Route | Tier 1 | Tier 2 | Tier 3 | Total |
| --- | ---: | ---: | ---: | ---: |
| pycdc | 6,973 | 177 | 264 | 7,414 |
| fallback | 1,863 | 240 | 212 | 2,315 |

## Three patches, applied and audited in order

The [patch ledger](../../pycdc_patches.md) records implementation details and
equivalent uncompyle6 investigation targets. CMake patches only extracted build
sources; the bundled upstream archive remains pristine.

| Patch | Failure-only workload | Other regression inputs | New pycdc acceptances | Newly accepted overall |
| --- | ---: | ---: | ---: | ---: |
| Value-producing short circuits | 2,907 | 0 | 311 | 6 |
| Preserve real loop breaks | 2,596 | 16 | 8 | 0 |
| Preserve `lambda: None` | 2,588 | 0 | 2 | 0 |

1. **Value-producing `and/or`.** Python 2.7's `JUMP_IF_*_OR_POP` keeps a selected
   operand. The old statement-condition reconstruction lost that operand and
   emitted empty branches in assignments, returns and call arguments. Separate
   expression joins retain the left operand and stack depth, compose nested and
   mixed chains, and preserve evaluation order. Chained-comparison cleanup stays
   on its existing path. Stack/nesting checks reject unsupported reconstruction.
   A static scan found 1,081 modules with these non-cleanup jumps; all had failed
   pycdc in the baseline. Whole-module acceptance still depends on other shapes.
2. **Loop breaks.** `POP_BLOCK` cleanup indiscriminately removed the final AST
   keyword, including a real `break`. Python 2.7 now retains `break`, preserving
   first-match lookup and loop-else behavior. All 16 already accepted modules
   included as regression anchors stayed accepted.
3. **None lambdas.** Cleanup deleted the sole None return, producing invalid
   `lambda: pass`. Preserve that expression for a Python 2.7 lambda. Twenty-four
   sample modules contain pure None lambdas; only two become wholly accepted,
   because the others still contain separate unsupported or incorrect shapes.
   This final pass also corrects a new expression-path assumption: pycdc uses
   a null AST reference for literal None. Stack depth, rather than pointer
   truthiness, establishes whether an operand exists.

Six previously unresolved modules now accepted directly through pycdc:

| Encrypted input | Embedded path |
| --- | --- |
| e9ff3719.enc | ui/forbidden_forest/ForestisAFKPanel_IP.pyc |
| 86620253.enc | ui/dance/DanceLine.pyc |
| 90ac704b.enc | ui/forbidden_forest/fantastic_beasts_investigation/FbiCatchResultPanel.pyc |
| 8479eb1b.enc | combat_logic/card/CardTaskDir/CardTask_34.pyc |
| 3c09d6ee.enc | ui/senior_tailor/SeniorTailorClueBuyPopupNew.pyc |
| d52c9f2b.enc | combat_logic/buff/Effect_4624.pyc |

The two final lambda recoveries are `349f702f.enc`
(`ui/beasts/BeastsFindChestPanel.pyc`) and `e36b30e2.enc`
(`ui/house/HouseNode.pyc`). Both already passed fallback.

## Validation and memory policy

All nine CTest suites pass. Forty direct pycdc/compile/native-verifier fixtures
exercise the new paths, including None and false-valued literals, mixed Boolean
chains, closures, calls, loop exits and lambda contexts. A changed AND-to-OR
candidate is still rejected. Fresh archive patching, idempotent reapplication,
and equality with actual build sources pass. Linux was built/tested; Windows was
not run. No verifier rules or uncompyle6 behavior were changed.

After the interruption, the audit driver added per-process address-space limits,
a group RSS watchdog, worker recycling after 32 jobs, and explicit classification
of memory exhaustion. A memory-starved audit worker exits and is replaced so it
cannot corrupt later results. These policies instrument diagnostic copies, not
the production dispatcher.

The bounded baseline resume used two workers, 768 MiB address space each and a
1,536 MiB group RSS watchdog; monitored peak group RSS was 817.29 MiB. Each pycdc
patch pass used one worker, 512 MiB address space and a 768 MiB group watchdog;
monitored peak group RSS was below 115 MiB. Their dispatch times were 41.06,
39.88 and 39.06 seconds, excluding diagnostic executable compilation/preparation.
These failure-only runs are not representative throughput benchmarks.

Nine unresolved resource/crash inputs were rechecked separately with one worker,
a 1,280 MiB address-space allowance and recycling after each job. Seven fallback
jobs still exhausted that allowance; two pycdc crashes were recovered by the
master but their fallback candidates were rejected. No input became accepted.
Monitored peak group RSS was 1,277.83 MiB. These cases remain incomplete, not
proven semantic failures. Neither the bounded baseline resume nor the patch
passes recorded a timeout.

Finally, both backends were rerun on all 262 remaining ordinary dual failures,
using one worker with 768 MiB address space, a 1,024 MiB group watchdog and
32-job recycling. None was accepted. The run took 948.89 seconds and peaked at
86.06 MiB monitored group RSS, with no crashes, memory failures or timeouts.
Fallback produced 260 verification rejections and two parser errors. Of those
260 verification results, 247 were inconclusive (214 unsupported implicit-flow
cases and 33 unsupported instruction-structure cases); 13 were reported mismatches
(ten constant/name, two constant-type and one argument/local/flag layout).
These are verifier diagnostics, not a proof that every inconclusive candidate
has wrong semantics. The nine isolated resource/crash cases were not repeated
in this final pass.

## Retained workloads

The `baseline/` and `final/` directories retain summaries, compressed per-input
evidence and failure-only manifests. Inputs and candidates stay under ignored
`build/audits/`, outside these documentation artifacts. Manifests include original
input hashes and prepared-cache hashes; missing caches are regenerated through
the actual decrypt/deobfuscate tools. See [audit usage](../../../tools/audit/README.md).

| Final selection | Inputs | Intended next run |
| --- | ---: | --- |
| `final/pycdc_failed.json` | 2,586 | pycdc-only patch evaluation |
| `final/pycdc_only_failed.json` | 2,315 | pycdc failed; fallback already verified |
| `final/both_failed.json` | 262 | Both-backend investigation |
| `final/incomplete.json` | 9 | Isolated resource/crash investigation |
| `final/unresolved.json` | 271 | Every input without verified output |

For example, the next pycdc patch can be evaluated directly against the retained
failure pool with a single bounded worker:

```sh
python3 tools/audit_decompilation.py run \
  --manifest docs/benchmarks/verification-10000-2026-11-24/final/pycdc_failed.json \
  --work-dir build/audits/pycdc-next --backend pycdc \
  --workers 1 --memory-mib 512 --total-memory-mib 768 --recycle-after 32
```

Resource failures stay visible. A verifier rejection is also not automatically
proof of incorrect semantics: some remaining candidates reach conservative
unsupported-flow gates. This audit does not weaken those gates to increase the
acceptance rate.

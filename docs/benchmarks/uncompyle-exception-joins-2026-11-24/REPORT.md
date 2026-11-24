# uncompyle6 exception-handler joins — 2026-11-24

## Root cause and repair

The pinned Python 2.7 parser has ambiguous `tryelsestmt`, `tryelsestmtl` and `tryelsestmtc` reductions. It can absorb a shared continuation into an else suite even though an exception-handler exit jumps into it. The minimal reproducer is four-value unpacking inside a loop, with a three-value ValueError fallback followed by an unconditional call. The output incorrectly executes that call only on success.

The patch registers an AST reduction check for those three rules. The except-handler tree begins with the successful try exit. If another unconditional handler jump reaches that same destination, the proposed else entry is a shared continuation and this AST is rejected. The existing try/except + following-statements rules then produce the correct scope. Relative, absolute, backward and continue jump tokens are handled using their decoded operands. Genuine success-only else clauses and all existing parser checks remain available.

The guard is installed once, lazily, by `uncompyle6_patches.py`; it operates on the Python 2.7 parser, not emitted text. The pristine bundled archive is unchanged. Regenerated embedded resources include the repair; normal builds still need neither a Python installation nor downloads. Input bytecode, pycdc and native verification rules were not changed.

## Validation

All seven test suites passed. Twelve new direct fallback round trips cover for/while continuations, genuine else, bare/multiple/nested handlers, independent adjacent try blocks, break/continue/return exits and finally. A deliberately misplaced else remains rejected by the native verifier. `generate_python_resources.py --check` passes. Linux was built/tested; Windows was not run.

The full audit uses the same 1,000 encrypted input hashes, fresh decrypt/deobfuscate preparation, six persistent workers and actual master/worker recovery. Diagnostic copies log verification results without changing acceptance. No game code was executed.

| Metric | Before | After |
| --- | ---: | ---: |
| Direct pycdc acceptance | 693 | 693 |
| Fallback acceptance | 267 | 279 |
| Total acceptance | 960 | 972 |
| Verification rejection | 40 | 28 |
| Worker crashes/restarts | 0 | 0 |
| Timeout attempts | 0 | 0 |

Final successful tier usage:

| Route | Tier 1 | Tier 2 | Tier 3 | Total |
| --- | ---: | ---: | ---: | ---: |
| pycdc | 670 | 14 | 9 | 693 |
| fallback | 220 | 27 | 32 | 279 |

Per-file transitions:

- accepted -> accepted: 960
- verification_rejected -> verification_rejected: 28
- verification_rejected -> accepted: 12

Newly accepted whole modules:

| Encrypted input | Embedded path |
| --- | --- |
| 55d6dc3c.enc | comm/data/activity_time_ip_finalized.pyc |
| 099e1425.enc | lib/urllib3/connectionpool.pyc |
| 3bbcabb9.enc | lib/pymongo/mongo_replica_set_client.pyc |
| 7b1da642.enc | lib/rexec.pyc |
| c884f9f5.enc | combat_logic/ai/ai_que_10.pyc |
| d4e42d35.enc | combat_logic/ai/ai_80313_boss.pyc |
| bc3d9ad5.enc | lib/uuid.pyc |
| 62734503.enc | combat_logic/ai/ai_TransOwl.pyc |
| 9c7584ca.enc | combat_logic/ai/ai_1018.pyc |
| 1c239be5.enc | combat_logic/ai/pvp_avada_high2.pyc |
| c6153258.enc | combat_logic/ai/zhuxian33402_wolf.pyc |
| a84e9efc.enc | combat_logic/ai/acromantula_hide12.pyc |

Dispatch took 74.62 seconds. This is not a controlled throughput benchmark.

The same guard also fixes exception scope in standard-library and other game modules, beyond the initially suspected AI family. Some newly accepted files previously appeared to need extra verifier normalization; correcting their reconstructed scope now lets them pass existing rules.

`MTCombatPlayer.start_settle` now has separate try blocks in the recovered source, but that module still fails whole-file verification because other differences remain. A first local repair does not guarantee a module passes. The remaining rejections require further investigation; this guard is not a general exception/control-flow decompiler.

Repair history and regression sources: [uncompyle6 patch log](../../uncompyle6_patches.md).

# pycdc relative import repair — 2026-11-24

`IMPORT_NAME` discarded the Python 2.7 level operand. Explicit relative imports lost their dots; an empty module name produced invalid source. The patch retains the level on each import AST and emits dots through both from-import printers without modifying shared module names. Levels -1 and 0 retain ordinary import behavior and existing future flags. Invalid level operands and unsupported relative/plain import shapes throw through the fallback path.

Nested fixtures exposed a second import defect: local/global/cell stores did not aggregate `IMPORT_FROM` names as the existing module-scope store path did. That produced ordinary assignments followed by a plain import. The patch now assembles these bindings into the retained import AST too. Both changes are guarded to Python 2.7.

See [the repair ledger](../../pycdc_patches.md) for the corresponding uncompyle6 audit targets and the brief history of all installed pycdc repairs.

## Validation

All six test suites passed. Fourteen direct pycdc round trips cover ordinary/absolute imports, relative levels 1–3, empty and dotted module names, aliases, multiple names, stars, repeated shared module names with different levels, local/global stores, closure cells and future absolute-import mode. These tests compile and verify the recovered code without executing imported code. The patch applies to the pristine upstream archive and can be reapplied idempotently; the archive SHA256 is unchanged. Linux was built/tested; Windows was not run.

The full corpus run uses the same saved 1,000 encrypted input hashes, fresh decrypt/deobfuscate preparation, six persistent workers and the actual master/worker recovery path. Diagnostic copies only log the real native verification results. Neither the verifier nor uncompyle6 was changed.

| Metric | Before | Import levels only | Complete import repair |
| --- | ---: | ---: | ---: |
| Direct pycdc acceptance | 589 | 676 | 693 |
| Fallback acceptance | 369 | 283 | 267 |
| Total acceptance | 958 | 959 | 960 |
| Verification rejection | 42 | 41 | 40 |
| Worker crashes/restarts | 0 | 0 | 0 |
| Timeout attempts | 0 | 0 | 0 |

Final successful tier usage:

| Route | Tier 1 | Tier 2 | Tier 3 | Total |
| --- | ---: | ---: | ---: | ---: |
| pycdc | 670 | 14 | 9 | 693 |
| fallback | 217 | 26 | 24 | 267 |

Per-file transitions against the previous production result:

- accepted -> accepted: 958
- verification_rejected -> verification_rejected: 40
- verification_rejected -> accepted: 2

Newly accepted encrypted inputs: `567e2dfa.enc`, `40d00312.enc`. See `prepared.tsv` for the decrypted tree paths.

Final dispatch took 106.94 seconds; this is not a controlled throughput comparison.

Other defects in import-bearing modules can still cause rejection after imports are repaired. Whole-file verification remains the acceptance criterion. The earlier [target investigation](../pycdc-next-target-2026-11-24/REPORT.md) describes the limited prototype that preceded this production change.

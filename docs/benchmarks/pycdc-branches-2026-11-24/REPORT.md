# pycdc tested conditions and elif joins — 2026-11-24

## Repairs

An empty condition block with a later target was previously treated as evidence of OR. In the affected AI functions these are nested conditions: the outer false edge enters the next elif, while the inner false edge skips to shared cleanup. Folding them to OR changes which calls run. For Python 2.7 pop-before-test conditions, the patch requires a shared target or an edge to the following body before folding. It retains polarity for positive/negated tests, handles chained OR and mixed AND/OR through common-false ancestors, and preserves the pending stack histories. Value-returning short circuits retain their separate upstream path.

Python can thread an early OR edge directly to a continue destination instead of the body's jump opcode. A constant-size lookahead through a copied bytecode reader recognizes that immediate unconditional body jump. It does not consume instructions or broadly chase arbitrary jump chains. The Bullet_2402 regression fixture covers this shape.

The second defect appeared after the first was repaired: collapsing an empty else into elif discarded the common chain exit. An elif ending in return then lost its alternate arm, so the following fallback return became unconditional and hid shared cleanup. Each conditional now retains the known join separately from its false target. A terminal elif immediately before its alternate arm opens an else ending at that retained join. Both behavioral repairs are limited to Python 2.7.

Implementation: `third_party/pycdc/branch_patches.cmake`, applied to extracted build sources after prior patches. The upstream archive is pristine. No verifier, uncompyle6 or input bytecode was changed. The [patch log](../../pycdc_patches.md) records symptoms and analogous uncompyle6 investigation targets.

## Validation

All eight test suites passed. Twenty direct pycdc/native-verifier round trips cover nested branches, elif chains, shared cleanup, returning branches, loops, positive/negative/chained/mixed Boolean tests and threaded OR-to-continue. A nested condition incorrectly replaced by OR remains rejected. Fresh full patch application, idempotent reapplication and equality with actual build sources were checked. Linux was built/tested; Windows was not run.

The full audit rechecks the same 1,000 encrypted input hashes, freshly decrypts/deobfuscates them, and uses six persistent workers through the actual master/worker recovery path. Diagnostic copies log verification outcomes without changing acceptance. No game code was executed.

| Metric | Before | After |
| --- | ---: | ---: |
| Direct pycdc acceptance | 693 | 707 |
| Fallback acceptance | 279 | 265 |
| Total acceptance | 972 | 972 |
| Verification rejection | 28 | 28 |
| Worker crashes/restarts | 0 | 0 |
| Timeout attempts | 0 | 0 |

Final successful tier usage:

| Route | Tier 1 | Tier 2 | Tier 3 | Total |
| --- | ---: | ---: | ---: | ---: |
| pycdc | 675 | 15 | 17 | 707 |
| fallback | 214 | 26 | 25 | 265 |

Backend route transitions:

- pycdc -> pycdc: 693
- fallback -> fallback: 265
- rejected -> rejected: 28
- fallback -> pycdc: 14

Files newly verified directly through pycdc:

| Encrypted input | Embedded path |
| --- | --- |
| 13e954a2.enc | scene/DanceFrameTestScene.pyc |
| 9c041fb6.enc | ui/decorate/PreviewTopInfoComp.pyc |
| fb94e1cf.enc | combat_view/card_skin/CardSkin_201602.pyc |
| d5e5ea70.enc | comm/storyline/nodes/scene_nodes/SActiveMoveColNode.pyc |
| 3f67487d.enc | module/zoo/logic/zoo_beast_model/ZooFerretModel.pyc |
| c884f9f5.enc | combat_logic/ai/ai_que_10.pyc |
| a34ba138.enc | scene/decorate/DecorationModel_17243.pyc |
| d4e42d35.enc | combat_logic/ai/ai_80313_boss.pyc |
| 62734503.enc | combat_logic/ai/ai_TransOwl.pyc |
| a2ece574.enc | combat_logic/ai/xiaozhizhu1.pyc |
| c6153258.enc | combat_logic/ai/zhuxian33402_wolf.pyc |
| a84e9efc.enc | combat_logic/ai/acromantula_hide12.pyc |
| ba13e1d9.enc | ui/mall/recommendGift/giftStyle/GiftSpineStyle.pyc |
| a9bebc56.enc | combat_logic/ai/ai_1010.pyc |

Dispatch took 66.36 seconds; this is not a controlled throughput benchmark.

Five of the six initial AI target modules pass as whole modules. ai_1018 now gets past the repaired branch chain, but another function still fails: n0130_CheckCardOrSkillUsedInPeriod loses value-returning AND behavior inside a format_to_const call. That separate expression-context defect was not patched. The lost break in pvp_avada_high2 and block-stack/syntax errors in the other recovered modules are also separate targets.

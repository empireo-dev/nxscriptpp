# Decompilation failure investigation — 2026-11-24

## Scope and totals

The baseline accepted **766/1,000**, not 916: 104 via pycdc, 662 via fallback. Failures were 84 completed verification rejections, 116 tool errors, 33 process aborts, and one timeout.

This investigation used the identical 1,000-file manifest and unchanged production verifier. Experiments were compiled under `/tmp`; no application fixes or verifier relaxations have been installed. Experimental results below are not claims about the current production binary.

## Is opcode restoration producing invalid input?

For every sampled file, the diagnostic tool saved the native decrypt output and restored stock bytecode. The reference application's Python opcode decoder processed the same decrypted input.

- **1,000/1,000 marshal payloads matched byte-for-byte.**
- These files contain **10,129 code objects**.
- A separate stock Python 2.7.3 pass checked **1,295,757 instructions**: known opcodes, complete operands, constant/name/local/closure indices, comparison indices and jump targets on instruction boundaries. All passed.

This strongly argues against a C++ decoder translation/table error in this sample. It does not formally prove the reference algorithm or every reconstructed program correct; the two decoders could share a mistake, and these checks are not a complete VM/stack proof.

## Confirmed causes

### 1. pycdc numeric rendering changes values or types

Upstream bytecode.cpp formats binary floating-point constants with `%g`: only six significant digits, and no decimal suffix for integral-valued floats.

A concrete sampled case is `rtt_preset/ws_book_14251.pyc` (d197ccad.enc): its `45.0` constant becomes `45`. The verifier is right to reject that type change. Limited precision can also alter nonintegral numeric values.

The experimental renderer uses 17 significant digits and adds `.0` when a finite floating literal otherwise looks like an integer. No verifier rule was weakened.

### 2. Docstring formatting causes legitimate strict rejections

Uncompyle6's print_docstring expands tabs, normalizes newlines and reindents triple-quoted strings. This changes the actual `__doc__` value. In `combat_logic/skill/Skill_200901.pyc` (b8f41dde.enc), tab-indented class documentation becomes space-indented documentation; executable instructions otherwise align in the inspected example.

The experiment prints docstrings through `repr(original_value)` instead, preserving bytes/unicode type and whitespace. It applies this to the helper references used for module/class/function rendering. pycdc docstrings were likewise printed as ordinary escaped string literals in the experimental AST renderer.

This is preferable to silently ignoring every docstring difference in verification.

### 3. All 33 native crashes are internal pycdc block-stack underflows

All 33 terminate with SIGABRT:

- 21: `std::stack<PycRef<ASTBlock>>::pop()` on an empty stack.
- 12: `std::stack<PycRef<ASTBlock>>::top()` on an empty stack.

A GDB reproduction for `ui/fight_club/BattleBuyResourceLimitPanel.pyc` traces the abort through `BuildFromCode`, `decompyle` and `print_src`. The corresponding bytecode also passes the independent decoder/sanity checks.

The assertions reveal invalid internal decompiler state. Disabling assertions would hide undefined behavior rather than solve it. Checked operations can convert these failures into recoverable exceptions, but cannot reconstruct the missing control-flow analysis on their own.

### 4. Current policy suppresses fallback on many recoverable pycdc failures

The 116 tool errors comprise:

- 77 compilation failures for pycdc-generated source (syntax/indentation errors or invalid assignment targets).
- 39 pycdc exceptions: 34 `std::bad_cast`, five “truncated pycdc input”.

These are input files whose restored code passed the independent checks; “truncated pycdc input” is a pycdc processing failure here, not evidence that the original encrypted file was physically truncated.

Following the existing instruction to throw on internal compiler/decompiler errors, the driver does not try fallback in these cases. Native aborts likewise prevent same-process fallback. That policy imposes a substantial acceptance ceiling independently of verifier strictness.

### 5. The reference tool's large-literal workaround was omitted

The original `_literal27.py` identifies complete large literal construction sequences, replaces them with unique marker constants before Python decompilation, and restores their source expressions afterwards. It does not execute the data or game code. The original tool also retains an uncompacted rendering route when compact rendering fails.

Our embedded fallback currently calls uncompyle6 directly and lacks this helper. That omission matters.

The timed-out file is `comm/data/item_ip_finalized.pyc` (a9ea37b3.enc). With the reference helper restored in the experimental runtime, it decompiled and passed **tier 1**, taking about **4.5 seconds** in an isolated run instead of exceeding 120 seconds.

### 6. Some remaining verifier rejections really are too strict

Detailed comparisons of the 36 experimental pipeline rejections found:

- 15 files containing closure cell/free-variable ordering differences.
- Six candidate cases involving constant-tuple folding differences.
- 15 with other control-flow/instruction differences needing further case-by-case analysis.

These categories describe observed differences, not proofs that every output in the category is correct. Some files have multiple differences.

Example: `ui/new_microblog/extra_content/NewMicroBlogExtraContent.pyc` (6cbeaa22.enc) has the same closure variable names in a different cell/free-slot order. The current verifier requires identical order and also compares LOAD_CLOSURE sequences literally. Slot order itself can change across compilation contexts; the important property is that each nested function captures the same binding. Simply sorting/ignoring the tuples would be unsafe: closure construction must be matched by binding name and corresponding captured cell.

Example: `comm/data/role_dress_finalized.pyc` (5fff87d7.enc) constructs `(1, 2)` through separate LOAD_CONST/BUILD_TUPLE instructions, while the experimental recovered source recompiles to LOAD_CONST of a tuple. The current verifier lacks that normalization. This comparison also exposes a regression in always using compacted literal rendering: baseline uncompacted fallback passed, whereas the compacted experiment became inconclusive. A production implementation should retain the verified uncompacted route rather than replace it unconditionally.

## Controlled experiment on the same 1,000 files

Changes: precise finite-float rendering; exact docstring rendering; reference large-literal reduction/restoration. The native verifier and normal failure policy were unchanged.

| Outcome | Baseline | Experimental renderers/helper |
| --- | ---: | ---: |
| pycdc verified | 104 | 522 |
| Fallback verified | 662 | 293 |
| Total verified | 766 | 815 |
| Verification rejected | 84 | 36 |
| Tool errors | 116 | 116 |
| Native aborts | 33 | 33 |
| Timeouts | 1 | 0 |

Transitions include 417 previously-fallback successes moving to pycdc, 49 previously-rejected files becoming accepted, the timed-out file becoming accepted, and one previously-accepted file becoming inconclusive due to the compaction/tuple-folding issue above. This is why the net gain is 49, not 50.

The experimental pycdc renderer covers finite binary floats and docstrings; it is not a comprehensive repair of all numeric/AST rendering, control-flow recovery or parser failures. It is also compiled with optimization, so wall-clock comparisons are not controlled throughput benchmarks.

## Diagnostic fallback despite the normal error policy

Separately, all **149** baseline tool-error/native-abort cases were sent directly to the corrected Python fallback, bypassing pycdc.

- **90** passed the unchanged native verifier.
- **59** remained rejected/inconclusive.

Combining those distinct recoveries with the normal experimental pipeline yields **905/1,000** verified files. This is diagnostic potential under a different failure policy, not current app behavior. Retaining the one baseline-only success would give a best-of-tested-routes total of 906, but that is not an implemented pipeline either.

Therefore neither the current integration nor these targeted corrections demonstrate 99.98% coverage. The remaining 95 failures at the 905-result configuration still need analysis; they must not be accepted simply by lowering verifier standards.

## Recommended implementation order

1. Fix numeric rendering and preserve docstrings exactly, keeping the verifier strict.
2. Restore the reference literal helper, retain the uncompacted candidate, and verify every candidate against the original bytecode.
3. Distinguish malformed-input failures from pycdc backend failures. If high coverage is the goal, try fallback after pycdc exceptions or invalid generated source. Contain/recover native backend aborts, preferably by eliminating unchecked stack operations and retaining worker crash recovery.
4. Add binding-aware closure normalization and narrowly scoped immutable-tuple construction/folding normalization with adversarial tests. Do not blanket-ignore closure layout or arbitrary operand differences.
5. Investigate the remaining real control-flow mismatches before expanding exception-flow verification or changing fallback versions.
6. Rerun this fixed sample, then test a larger independent sample. A 1,000-file sample alone cannot establish a 99.98% population success rate.

## Artifacts

`decoder_comparison.json` contains per-file native/reference comparisons. `decoder_sanity.py` is the independent stock-bytecode check. `experimental_results.jsonl` and `experimental_summary.json` contain the controlled rerun. `forced_fallback.json` contains the 149 direct-fallback tests. `remaining_diff.json` contains detailed scope/instruction observations for the 36 rejections.

Diagnostic source snapshots are retained alongside this report. All source corrections here remain experimental; production code and the original audit are unchanged.

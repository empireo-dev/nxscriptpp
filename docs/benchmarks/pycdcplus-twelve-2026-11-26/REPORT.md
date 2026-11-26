# Twelve pycdcplus repairs — 2026-11-26

The starting revision is `7f84595890db7e19a759cc3ac8a5602bd886b2fb`. The patched
revision is `3142d278cdeed4f94394076912cd3fa060b25090`. The fork is checked out at
that revision and nxscriptpp bundles its unmodified source archive.

`fd16b11` removes the repeated stack-history cleanup message. The cleanup and
other diagnostics remain. This housekeeping change is separate from the twelve
reconstruction repairs.

| # | Commit | Original failure | Repair |
| ---: | --- | --- | --- |
| 1 | `15d84b2` | `(a ** b) ** c` prints as a right-associative power chain | Group the left child when both operators are powers. |
| 2 | `4b82bcf` | Comparing two comparison results accidentally forms a three-way chain | Parenthesize comparisons used as comparison operands. |
| 3 | `3a52d3f` | `(a or b)(c)` and `(a + b)[c]` lose their receiver grouping | Parenthesize compound receivers of calls and indexing. |
| 4 | `f24de6d` | A function is defined and assigned again after applying decorators, changing evaluation order | Retain the function expression through a Python 2.7 decorator call chain and print the declaration with its decorators. Cover stacked decorators, defaults and captured variables. |
| 5 | `479b6d0` | `a[b:c,d:e]` prints an illegal parenthesized slice tuple | Print extended-slice components directly inside brackets. |
| 6 | `aa14c43` | `UNPACK_SEQUENCE 0` produces the illegal target `()` | Reconstruct an empty list assignment target, including in loop headers. |
| 7 | `1ddc50c` | Attribute, subscript, slice, global and closure loop targets can become `for None` with a spurious body assignment | Bind the actual store target in the loop header. |
| 8 | `17eab4b` | A compound `with ... as` target becomes a body assignment and the context expression is lost | Bind the target and original context in the `with` header. |
| 9 | `27f106a` | Successive list-comprehension filters overwrite earlier filters | Combine conditions that jump back to the same loop head in evaluation order. |
| 10 | `90f9c43` | An OR filter is dropped or rejected | Reconstruct forward true branches with a common success target and a final false edge back to the iterator. Reject other join shapes. |
| 11 | `723068e` | Python 2.7 `SET_ADD` in `<setcomp>` is unsupported | Read the hidden comprehension with its caller's iterable and reconstruct the set insertion. |
| 12 | `3142d27` | Python 2.7 `MAP_ADD` in `<dictcomp>` is unsupported | Recover the key and value in the right stack order. Compile/verify tests use calls in both positions to check their evaluation order. |

The native verifier is unchanged. Reduced cases for each issue failed on the
starting revision and pass on the patched one. The integration suite includes 21
new round trips. The fixed 3,500-file regression set retained 3,500 direct pycdc
acceptances with no fallback. The previous 2,574-file pycdc failure pool gained
304 direct acceptances (11.81%). Three inputs still crashed in pycdc.

The full runs use the same 47,438 encrypted inputs and pinned baseline/patched
revisions. They run the default pycdc-first pipeline, including fallback and
native verification, with three workers, 384 MiB address space per process,
670 MiB group RSS watchdog, 45-second stage watchdog and worker recycling every
32 files. The runs have separate systemd memory scopes. Corpus preparation and
resource-limited jobs are reported separately from verifier mismatches.

## Full-corpus results

| Outcome | Baseline | Patched | Change |
| --- | ---: | ---: | ---: |
| Verified by pycdc | 35,199 (74.20%) | 36,644 (77.25%) | +1,445 |
| Verified by uncompyle6 fallback | 10,995 | 9,579 | −1,416 |
| Total verified output | 46,194 (97.38%) | 46,223 (97.44%) | +29 |
| Unresolved | 1,244 | 1,215 | −29 |

The runs matched all 47,438 file identities. Every previously verified file
retained its acceptance. 1,416 fallback successes moved to pycdc and 29 files
that previously failed both routes now pass pycdc. The direct pycdc acceptance
rate rose by 3.05 percentage points. Neither run had preparation failures.

Of the 1,215 unresolved patched inputs, 1,170 are ordinary dual-backend
failures and 45 are resource or crash ambiguous. Both revisions recorded 15 pycdc crashes, four pycdc memory-limit results and
15 fallback watchdog timeouts. The watchdog killed no workers for group RSS.
Peak monitored group RSS was approximately 548 MiB per run. The baseline log
contained 29,650 copies of the removed stack-history diagnostic. The patched run
recorded zero.

The input manifest and saved paired statistics remain under
`build/audits/whole-2026-11-26`. The raw runs were removed after comparison.
Full run statistics and per-file outcome transition counts are in
[comparison.json](comparison.json).

## Deferred

- Value and branch comparison chains (`a < b < c`) need explicit handling of the
  duplicated comparator and cleanup edges. Nested comparison *expressions*,
  fixed above, are a different shape.
- `for`/`while` `else` with a conditional break still needs loop-exit and normal
  exhaustion reconstruction.
- Typed exception bindings to attributes, globals and subscript targets still
  lose the caught value in the handler header.
- More complex Boolean filter graphs and ternary expressions used directly as
  conditions need control-flow work beyond the new straight-line rules.

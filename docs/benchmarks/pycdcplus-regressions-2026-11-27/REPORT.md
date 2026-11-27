# Pycdcplus regression follow-up, 2026-11-27

The previous full survey demoted 29 direct pycdc passes. Its separate
5,120-file regression set contained 20 more demotions against a newer
baseline. The groups were disjoint. All 49 files reproduced with the same
compiler and verifier, changing only the pycdc revision.

- `f911c7e` closes a backward-tested guard inside the alternate of a for-loop
  body, while the enclosing loop retains ownership of its cleanup. In
  `c63e63f8.enc`, the prior build incorrectly moved statements following the
  loop into its body. This repair restored 32 of the 49 direct passes on the
  first layout.
- `2ab34ec` provides an alternate layout for shared-exit tests and loop-tail
  branch regions. For example, the first layout of `b9e21e9b.enc` split one
  short-circuit condition into nested guards. It retained the condition's
  evaluation order, but the verifier could not certify the resulting loop
  bytecode. Other regressions were actual decompilation errors, including
  invalid syntax in two files. `ae316149.enc` is among the 17 files restored by
  the alternate layout.

Both `decompile` and `unpack` first try the structured layout. When it fails
verification or compilation and pycdc encountered an ambiguous branch region,
they render and verify one folded layout before trying uncompyle6. Every
accepted layout goes through the same native verifier. No verifier acceptance
rules changed.

The normal `unpack` command produced all 49 outputs. They matched the outputs
from the pycdc-only audit byte for byte. The 8,387-file audit covered all
1,771 previous full-survey pycdc failures, plus the known-good regression
pool and recent recoveries. All 6,616 previously verified direct passes in
that set stayed verified. Pycdc recovered 78 more files, including 17 that
previously failed both backends. The audit leaves 1,693 from the previous
failure pool. See the [paired outcomes](comparison.json).

All 12 Linux CTest suites passed. The focused branch-layout case verifies
both renderings of a loop-tail alternate and checks that work after the
loop stays outside it.

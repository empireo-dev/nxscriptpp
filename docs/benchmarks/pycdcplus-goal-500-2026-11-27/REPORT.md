# Pycdcplus follow-up toward 500 failures

The starting revision, `2ab34ec`, left 1,693 failures in the latest targeted
audit. The reference full unpack had 47,438 encrypted inputs and 1,771
pycdc failures, before the regression follow-up that recovered 78 files.

| Fork commit | Repair |
| --- | --- |
| `78efe4a` | Render a constant-None return as a bare return. CPython can compile an explicit name reference to None differently when peephole optimization is skipped. |
| `b1960e0` | Track operand depth for chained stores of a None constant. Distinguish that operand from an empty simulated stack slot. |
| `d32cc0b` | Close nested threaded guards before the forward delimiter that opens their enclosing alternate. |
| `c94385e` | Preserve a nested conditional and its continuation within an enclosing else suite when the inner join occurs before the outer join. |
| `1a9daa9` | Reconstruct mixed predicates whose short-circuit success enters the shared statement body. |
| `473077e` | Keep a threaded nested-loop cleanup from creating an empty loop-else suite. |
| `91b1adc` | Use a forward absolute jump's own alternate join and retain conditional expression operands. |
| `03d5e02` | Reconstruct mixed predicates whose common rejection edge returns to the current loop head. |
| `0d35132` | Recover terminal alternate suites for while loops by checking their final backedge and POP_BLOCK. |
| `24b4a56` | Demangle private declarations in Python 2.7 classes with leading underscores. Keep the interned input string intact. |
| `74a276b` | Check the fixed-width tail opcodes before reading their operands. Seven earlier rejected files had picked up a spurious truncation error during tail lookahead. |

The verifier now recognizes immediate consuming Boolean branches with inverse
spelling and untargeted dead return epilogues. It also matches the setup,
unwind destinations and operation order of ordinary loops across equivalent
block layouts. Exception and generator flow still uses ordered matching.
The polarity trial alone recovered 53 files with the same pycdc output.
Earlier exact and ordered comparisons remain available.

The first integrated audit recovered 897 files and exposed one verifier
regression. The existing comparison order was kept ahead of the new local
rewrites to allow the original accepted comparison. Later experimental changes
to unconditional-loop parsing and general dead-code pruning were left out
after focused trials showed little whole-file benefit.

The second integrated audit recovered 958 of 1,693 failures and retained all
6,694 known-good inputs. It was run before the final bounded-lookahead fix.

## Full unpack results

The audit regenerated the bytecode from all 47,438 encrypted inputs and ran
both decompile routes as needed. Input names and hashes matched the previous
full survey.

| Outcome | Previous full unpack | Current full unpack | Change |
| --- | ---: | ---: | ---: |
| Verified directly by pycdc | 45,667 | 46,703 | +1,036 |
| Failed pycdc | 1,771 | 735 | -1,036 |
| Verified through uncompyle6 | 1,127 | 472 | -655 |
| Total verified | 46,794 | 47,175 | +381 |
| Unresolved | 644 | 263 | -381 |

The new direct rate is 98.45%. Every prior
direct pass remained a direct pass, and every previously verified file remained
verified. Pycdc recorded five errors and eight memory limits, with zero process
crashes. The audit used five workers and peaked at
1069.5 MiB group RSS. Decompilation took
16.2 minutes. All 12 Linux CTest suites passed.

The round ended at 735 pycdc failures. The outstanding cases were
spread across branch reconstruction, exception scopes and source values that
recompile differently. The last two broader trials recovered too few whole
files to justify carrying their changes. The goal of 500 remains open.

The [paired statistics](comparison.json) retain the full comparison. The
current generated run is in `build/audits/goal-500/full`. Previous run
statistics and manifests are in `build/audits/goal-500/previous-full-stats`.

# pycdc failures in the twelve recovered modules — 2026-11-24

Re-ran current pycdc on the twelve modules newly accepted by the uncompyle6
exception-join repair. Native verification rules were unchanged. Temporary
instruction dumps resolve operands after existing verifier normalization;
structural graph triage is diagnostic only, not an equivalence proof.
No game code was executed and production sources were not changed.

| pycdc outcome | Modules | Details |
| --- | ---: | --- |
| Invalid block-stack reconstruction, reported as exceptions | 4 | activity_time_ip_finalized, urllib3.connectionpool, pymongo.mongo_replica_set_client, uuid. Empty/underflow block access is the observed failure; the exact triggering branch pattern still needs isolation. |
| Invalid generated syntax | 1 | rexec.copy_except: a continue is emitted between the try body and its except clause. |
| Compiles but fails verification | 7 | All seven AI modules. Six have wrong conditional/branch reconstruction; the seventh drops a reachable break. |

The six repeated conditional failures are ai_que_10, ai_80313_boss, ai_TransOwl,
ai_1018, zhuxian33402_wolf and acromantula_hide12. Their failing ConditionalNode
or ProbabilityNode combines nested result/type checks as an OR, for example
`result == FAILURE or c_type == 'Condition'`, rather than retaining the nested
condition and outer else chain. They also expose a premature unconditional
return before executor cleanup. Correctness cannot be restored merely by
replacing the word OR with AND; enclosing branch/return structure must be fixed.
This is the next repeated pycdc target.

pvp_avada_high2.n01000_CheckAwadaLayer searches for a matching card. The original
breaks after assigning its kill count. pycdc omits that break, so it can continue
and overwrite the value from a later matching card. Differences in dead trailing
returns were also observed, but do not explain away the lost reachable break.

In these seven AI modules, the try/except continuation implicated in uncompyle6
is correctly outside the handler in pycdc's source. The current pycdc failures
are elsewhere. Its four block-state errors and rexec syntax error show that it
also has exception/loop-region problems, but they are not yet demonstrated to
have the same root cause as uncompyle6's ambiguous try/else grammar.

The original forty rejected modules were ordinary application/library modules:
13 UI, 7 AI behavior trees, 6 third-party libraries, 4 other combat, 3 storyline,
2 scene/decoration and 5 other game systems. The detailed input/path mapping is
in original_40_purposes.json. Categorization is based on paths and inspected
functions, not an execution trace.

They are not uniformly large or algorithmically exotic. Loops with exception
handlers, adjacent branches/returns, conditional expressions and breaks expose
specific reconstruction weaknesses. Modules are accepted as a whole: one wrong
helper among many otherwise correct functions rejects the entire file. The
twelve are now accepted via fallback; twenty-eight remain rejected overall.

from pathlib import Path
import json,csv,collections,statistics,hashlib
r=Path('/tmp/nx1000');exec((r/'summarize.py').read_text())
assert len(rows)==1000,len(rows)
manifest=json.loads((r/'manifest.json').read_text())
fields=['file','recovered_path','bytes','size_decile','outcome','pycdc_status','pycdc_tier','pycdc_exact_pairs','pycdc_local_pairs','pycdc_graph_pairs','pycdc_graph_unsupported','fallback_status','fallback_tier','fallback_exact_pairs','fallback_local_pairs','fallback_graph_pairs','fallback_graph_unsupported','error','returncode','seconds']
with (r/'results.csv').open('w') as f:
 writer=csv.DictWriter(f,fieldnames=fields);writer.writeheader()
 for row in rows:
  d={k:row.get(k,'') for k in fields};accepted=False;error=False
  for line in row['stdout'].splitlines():
   p=line.split('\t')
   if p[0]=='PATH':d['recovered_path']='\t'.join(p[1:])
   if p[0]=='RESULT' and len(p)>=5:
    d[p[1]+'_status']=['same','different','inconclusive'][int(p[2])];d[p[1]+'_tier']=int(p[3])+1;accepted|=p[2]=='0'
   if p[0]=='COUNTS':
    for key,v in zip(['exact_pairs','local_pairs','graph_pairs','graph_unsupported'],p[2:6]):d[p[1]+'_'+key]=v
   if p[0]=='ERROR':d['error']=' | '.join(p[1:]);error=True
  d['outcome']='timeout' if row.get('timeout') else 'crash' if row.get('returncode')!=0 else 'accepted' if accepted else 'tool_error' if error else 'verification_rejected'
  writer.writerow(d)
c=summary['highest_success'];total=sum(c.values())
lines=['# 1,000-script verification audit — 2026-11-24','',
'## Sampling and execution','',f'- Population: **{manifest["population"]:,}** `.enc` entries in `HPMA_PROJECT/unpacked/script/_unnamed`.','- Fixed seed: `20261124`; sort by encrypted size/name, split into ten equal-population size deciles, randomly choose 100 from each, then shuffle.',f'- Sample: 1,000 unique files; {sum(x["bytes"] for x in manifest["sample"]):,} encrypted bytes; size range {min(x["bytes"] for x in manifest["sample"]):,}–{max(x["bytes"] for x in manifest["sample"]):,} bytes.',
'- Actual Worker decryption → opcode deobfuscation → pycdc → compile/native verification → uncompyle6 fallback/verification when appropriate. Compiler/decompiler errors reject immediately, matching current policy.',
'- One isolated process per script, six concurrent processes, 120-second per-file timeout. Isolation contains native crashes. This measures acceptance/tier usage, not persistent-worker throughput.',
'- Native verifier instrumentation increments counters on real tier entry, including nested code pairs. No production source was changed. The diagnostic copy is compiled with `-O2`; other linked objects come from the current CMake build.',
'- Tier in a result is the highest tier used by its comparison (including nested functions), **not** proof that the graph matcher ran: unsupported graph flow returns an inconclusive tier-3 result before graph matching. Actual graph entry is counted separately below.','',
'## Successful results by highest required tier','', '| Route | Tier 1: exact | Tier 2: local normalization | Tier 3: control flow | Total verified |','| --- | ---: | ---: | ---: | ---: |']
for route in ('pycdc','fallback'):
 counts=[c.get(f'{route}:{i}',0) for i in range(3)]
 lines.append('| '+route+' | '+' | '.join(map(str,counts))+' | '+str(sum(counts))+' |')
strict=sum(c.get(f'{route}:0',0) for route in ('pycdc','fallback'))
lines+=['',f'**{strict}/{total} verified outputs ({strict/total:.2%}) passed tier 1.** This is conditional on a successful verification; errors and unresolved comparisons are counted separately.','',
'## Actual tier entry (number of files)','', '| Route | At least one code-pair comparison | Entered tier 2 | Actually entered tier 3 | Hit an unsupported graph case |','| --- | ---: | ---: | ---: | ---: |']
for route in ('pycdc','fallback'):lines.append('| '+route+' | '+' | '.join(map(str,summary['tier_files'][route]))+' |')
lines+=['','A file can enter several tiers, so these columns overlap. Code-object-pair counters, which can exceed file counts, are in summary.json and results.csv.','',
'## All completed verification outcomes','', '| Route | Same | Different | Inconclusive |','| --- | ---: | ---: | ---: |']
for route in ('pycdc','fallback'):
 counts=[sum(v for k,v in summary['route_results'][route].items() if k.startswith(str(i)+':')) for i in range(3)]
 lines.append('| '+route+' | '+' | '.join(map(str,counts))+' |')
lines+=['','Files that fail compilation never reach the native verifier. Do not include those errors in its failure rate.','',
'## Final outcomes across all 1,000 files','', '| Outcome | Count |','| --- | ---: |']
for key,value in summary['final'].items():lines.append(f'| {key} | {value} |')
lines+=['','### Error groups','']
errors=collections.Counter()
for row in rows:
 for line in row['stdout'].splitlines():
  p=line.split('\t')
  if p[0]=='ERROR':errors[p[1]]+=1
for key,value in errors.most_common():lines.append(f'- `{key}`: {value}')
lines+=['','### Recovered script categories','']
for key,value in summary['folders'].most_common():lines.append(f'- `{key}`: {value}')
lines+=['','Categories are recovered top-level source folders, not inferred semantic classifications. All input files have `.enc` extension. This is size-stratified sampling, not guaranteed quota sampling by source category.','',
'## Reading the result','',
'Tier 1 must be assessed separately for pycdc candidates and for fallback candidates. A high tier-1 share among accepted outputs can coexist with frequent pycdc fallthrough. Tier 2/3 successes measure extra acceptances supplied by the staged verifier; attempted tiers include unsuccessful work too.',
'','Do not weaken comparisons to mask native crashes, syntax errors, or unsupported exception/generator flow. These have different causes and need separate investigation.','',
'## Artifacts','',
'- `manifest.json`: selected inputs, encrypted sizes, strata, and SHA-256 hashes.',
'- `results.csv`: one row per input with route, tier, counters, outcome, and errors.',
'- `results.jsonl`: raw per-file records and diagnostic output.',
'- `summary.json`: aggregate counters.',
'- `probe.cpp`, `verify-instrumented.cpp`, `run.py`, `summarize.py`, `report.py`: exact diagnostic sources used. Runner/probe paths reflect the original `/tmp/nx1000` execution location; they are not added to the application build.','']
(r/'REPORT.md').write_text('\n'.join(lines))
print('\n'.join(lines[:65]))

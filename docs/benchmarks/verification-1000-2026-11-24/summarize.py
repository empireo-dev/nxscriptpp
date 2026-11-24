from pathlib import Path
import json,collections,statistics
out=Path('/tmp/nx1000');rows=[json.loads(s) for s in (out/'results.jsonl').read_text().splitlines()]
summary={'completed':len(rows),'route_results':{},'errors':collections.Counter(),'highest_success':collections.Counter(),'tier_files':{},'tier_code_pairs':{},'folders':collections.Counter(),'final':collections.Counter()}
for route in ('pycdc','fallback'):
 summary['route_results'][route]=collections.Counter();summary['tier_files'][route]=[0]*4;summary['tier_code_pairs'][route]=[0]*4
for row in rows:
 accepted=False
 for line in row.get('stdout','').splitlines():
  p=line.split('\t')
  if p[0]=='PATH' and len(p)>1:summary['folders'][p[1].split('/')[0] if '/' in p[1] else '[root]']+=1
  if p[0]=='RESULT' and len(p)>=5:
   route=p[1];status=int(p[2]);tier=int(p[3]);summary['route_results'][route][f'{status}:{tier}']+=1
   if status==0:summary['highest_success'][f'{route}:{tier}']+=1;accepted=True
  if p[0]=='COUNTS':
   for i,value in enumerate(map(int,p[2:6])):
    summary['tier_code_pairs'][p[1]][i]+=value;summary['tier_files'][p[1]][i]+=bool(value)
  if p[0]=='ERROR':summary['errors'][p[1]+': '+('\t'.join(p[2:]).split('\n')[0])[:160]]+=1
 if row.get('timeout'):summary['final']['timeout']+=1
 elif row.get('returncode',0)!=0:summary['final']['crash']+=1
 elif accepted:summary['final']['accepted']+=1
 elif 'ERROR\t' in row.get('stdout',''):summary['final']['tool_error']+=1
 else:summary['final']['verification_rejected']+=1
(out/'summary.json').write_text(json.dumps(summary,indent=2))
print(json.dumps({k:v for k,v in summary.items() if k!='folders'},indent=2))
print('top folders',summary['folders'].most_common(15))

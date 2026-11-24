from pathlib import Path
import json,collections,re
out=Path('/tmp/nx1000-pycdc-branches-final');root=Path('/home/deer/projects/nxscriptpp')
jobs={};final={};retry=set()
for line in (out/'stdout.txt').read_text().splitlines():
 p=line.split('\t')
 if p[0]=='JOB':jobs[int(p[1])]=p[2]
 elif p[0]=='FINAL':final[int(p[1])]=dict(failed=bool(int(p[2])),message='\t'.join(p[3:]))
 elif p[0]=='RETRY':retry.add(int(p[1]))
attempts=collections.defaultdict(list)
for line in (out/'stderr.txt').read_text().splitlines():
 m=re.search(r'AUDIT (BEGIN|STAGE|VERIFY|END) (\d+) ([-\d]+)(?: ([-\d]+))?',line)
 if not m:continue
 kind=m[1];job=int(m[2]);v=int(m[3])
 if kind=='BEGIN':attempts[job].append(dict(pid=v,stage=None,verifications=[],stages=[]))
 elif attempts[job]:
  a=attempts[job][-1]
  if kind=='STAGE':
   a['stages'].append(v)
   if v!=2:a['stage']=v
  elif kind=='VERIFY':a['verifications'].append(dict(route='pycdc' if a['stage']==0 else 'fallback',status=v,tier=int(m[4])+1))
  elif kind=='END':a['failed']=bool(v)
summary=dict(completed=len(final),final=collections.Counter(),successful_tiers={'pycdc':[0,0,0],'fallback':[0,0,0]},restarted_jobs=len(retry),recovered_after_restart=0,backend_error_fallbacks=0,verification_fallbacks=0)
rows=[]
for job,name in jobs.items():
 result=final[job];history=attempts[job]
 if not result['failed']:
  outcome='accepted';v=history[-1]['verifications'][-1];assert v['status']==0
  summary['successful_tiers'][v['route']][v['tier']-1]+=1
  summary['recovered_after_restart']+=job in retry
 elif 'verification rejected' in result['message']:outcome='verification_rejected'
 elif 'failed' not in history[-1]:outcome='process_failure'
 else:outcome='tool_error'
 summary['final'][outcome]+=1
 first=history[0];fast=[v for v in first['verifications'] if v['route']=='pycdc']
 if 0 in first['stages'] and 1 in first['stages']:
  if fast:summary['verification_fallbacks']+=1
  else:summary['backend_error_fallbacks']+=1
 rows.append(dict(file=name.replace('.pyc','.enc'),job=job,outcome=outcome,retried=job in retry,attempts=history,**result))
assert len(final)==len(jobs)==1000
assert len(list((out/'out').glob('*.py')))==summary['final']['accepted']
# Compare exactly the same files across saved runs.
for label,path in [('original','verification-1000-2026-11-24'),('rendering','verification-1000-rendering-2026-11-24')]:
 old=[json.loads(s) for s in (root/'docs/benchmarks'/path/'results.jsonl').read_text().splitlines()]
 def accepted(row):return not row.get('timeout') and not row.get('returncode',0) and any(l.startswith('RESULT\t') and l.split('\t')[2]=='0' for l in row.get('stdout','').splitlines())
 lookup={Path(row['file']).name:accepted(row) for row in old}
 counts=collections.Counter(('accepted' if lookup[row['file']] else 'failed')+' -> '+row['outcome'] for row in rows)
 summary[label+'_transitions']=dict(counts)
summary['run']=json.loads((out/'run.json').read_text())
(out/'summary.json').write_text(json.dumps(summary,indent=2)+'\n')
(out/'results.jsonl').write_text(''.join(json.dumps(row)+'\n' for row in rows))
print(json.dumps(summary,indent=2));print('FAILURES')
for row in rows:
 if row['failed']:print(row['file'],row['message'][:220])

old=[json.loads(l) for l in (root/'docs/benchmarks/uncompyle-exception-joins-2026-11-24/results.jsonl').read_text().splitlines()]
lookup={r['file']:r for r in old}
summary['before_branch_transitions']=dict(collections.Counter(lookup[r['file']]['outcome']+' -> '+r['outcome'] for r in rows))
def route(row):return 'rejected' if row['failed'] else row['attempts'][-1]['verifications'][-1]['route']
summary['route_transitions']=dict(collections.Counter(route(lookup[r['file']])+' -> '+route(r) for r in rows))
(out/'summary.json').write_text(json.dumps(summary,indent=2)+'\n')

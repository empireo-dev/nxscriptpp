from pathlib import Path
import json,concurrent.futures,subprocess,time
baseline=[json.loads(s) for s in Path('/tmp/nx1000/results.jsonl').read_text().splitlines()]
failed=[r for r in baseline if r.get('returncode',0)!=0 or 'ERROR\t' in r['stdout']]
def run(row):
 start=time.monotonic()
 try:
  p=subprocess.run(['/tmp/nxinvestigate/fallback-probe',row['file'],'skip-pycdc'],capture_output=True,text=True,timeout=60)
  return dict(file=row['file'],stdout=p.stdout,stderr=p.stderr,returncode=p.returncode,seconds=time.monotonic()-start)
 except subprocess.TimeoutExpired as e:return dict(file=row['file'],timeout=True,stdout=(e.stdout or b'').decode() if isinstance(e.stdout,bytes) else e.stdout or '')
results=[]
with concurrent.futures.ThreadPoolExecutor(6) as pool:
 for n,r in enumerate(pool.map(run,failed),1):
  results.append(r)
  if n%25==0:print('forced fallback',n,flush=True)
Path('/tmp/nxinvestigate/forced_fallback.json').write_text(json.dumps(results,indent=2))
from collections import Counter
print(Counter('accepted' if 'RESULT\tfallback\t0\t' in r['stdout'] else 'timeout' if r.get('timeout') else 'error' if 'ERROR\t' in r['stdout'] else 'rejected' for r in results))

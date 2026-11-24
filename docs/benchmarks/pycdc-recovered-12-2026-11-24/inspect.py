from pathlib import Path
import json,subprocess,concurrent.futures,time,collections
r=Path('/home/deer/projects/nxscriptpp');out=Path('/tmp/nx-recovered-pycdc');out.mkdir(exist_ok=True)
s=(r/'docs/benchmarks/remaining-verification-2026-11-24/run_pycdc.py').read_text();s=s[:s.index('rows=[json.loads')];s=s.replace("Path('/tmp/nx-remaining')","out")
# Execute the existing diagnostic compiler against current production sources.
exec(compile(s,'diagnostic-build','exec'))
old={x['file']:x for x in map(json.loads,(r/'docs/benchmarks/pycdc-relative-imports-2026-11-24/results.jsonl').read_text().splitlines())};new=list(map(json.loads,(r/'docs/benchmarks/uncompyle-exception-joins-2026-11-24/results.jsonl').read_text().splitlines()));rows=[x for x in new if x['outcome']=='accepted' and old[x['file']]['failed']]
def run(row):
 name=row['file'];p=subprocess.run([str(out/'probe'),'/tmp/nx1000-uncompyle-except/in/'+name.replace('.enc','.pyc'),str(out/name),'pycdc-only'],capture_output=True,text=True,timeout=120)
 return dict(file=name,stdout=p.stdout,stderr=p.stderr,returncode=p.returncode)
with concurrent.futures.ThreadPoolExecutor(6) as pool:results=list(pool.map(run,rows))
(out/'results.json').write_text(json.dumps(results,indent=2))
for x in results:print(x['file'],x['stdout'].strip(),flush=True)

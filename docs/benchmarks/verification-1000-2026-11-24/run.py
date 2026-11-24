from pathlib import Path
import concurrent.futures as cf,random,subprocess,json,time,hashlib,collections
root=Path('/home/deer/HPMA_PROJECT/unpacked/script/_unnamed');out=Path('/tmp/nx1000')
files=sorted(root.glob('*.enc'),key=lambda p:(p.stat().st_size,p.name));rng=random.Random(20261124)
chosen=[]
for decile in range(10):
 band=files[len(files)*decile//10:len(files)*(decile+1)//10]
 chosen.extend((p,decile) for p in rng.sample(band,100))
rng.shuffle(chosen)
manifest=[{'file':str(p),'bytes':p.stat().st_size,'size_decile':d+1,'sha256':hashlib.sha256(p.read_bytes()).hexdigest()} for p,d in chosen]
(out/'manifest.json').write_text(json.dumps({'seed':20261124,'population':len(files),'sample':manifest},indent=2))
def run(row):
 start=time.monotonic();result=dict(row)
 try:
  p=subprocess.run([str(out/'probe'),row['file']],capture_output=True,text=True,errors='replace',timeout=120)
  result.update(returncode=p.returncode,stdout=p.stdout,stderr=p.stderr[-4000:])
 except subprocess.TimeoutExpired as e:
  result.update(timeout=True,stdout=(e.stdout or b'').decode(errors='replace') if isinstance(e.stdout,bytes) else e.stdout or '',stderr='')
 result['seconds']=time.monotonic()-start
 return result
start=time.monotonic()
with (out/'results.jsonl').open('w') as log,cf.ThreadPoolExecutor(max_workers=6) as pool:
 pending=[pool.submit(run,row) for row in manifest]
 for n,future in enumerate(cf.as_completed(pending),1):
  row=future.result();log.write(json.dumps(row)+'\n');log.flush()
  if n%25==0:print(json.dumps({'done':n,'elapsed':round(time.monotonic()-start,1),'last':row['file']}),flush=True)
print('COMPLETE',time.monotonic()-start,flush=True)

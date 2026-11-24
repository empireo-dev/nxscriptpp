from pathlib import Path
import subprocess,json,concurrent.futures as cf,time,hashlib
root=Path('/home/deer/projects/nxscriptpp'); old=root/'docs/benchmarks/verification-1000-2026-11-24'; out=Path('/tmp/nx1000-current');out.mkdir(exist_ok=True)
build=root/'build';objs=build/'CMakeFiles/nxscriptpp.dir'
command=['c++','-std=c++23','-O2','-I',str(root),'-isystem',str(build/'_deps/python273_source-src/Include'),'-isystem',str(build/'third_party/python273/config'),str(old/'probe.cpp'),str(root/'worker/tools/verify.cpp')]
command += [str(objs/('worker/'+name+'.o')) for name in ['worker.cpp','tools/python_tools.cpp','tools/marshal.cpp','tools/opcode.cpp','tools/pycdc.cpp','tools/rotor.cpp']]
command += [str(objs/'third_party/rotor/rotor_core.c.o'),str(build/'third_party/python273/libpython273.a'),str(build/'third_party/pycdc/libpycdc_embed.a'),str(build/'_deps/zlib_source-build/libz.a'),'-lm','-ldl','-pthread','-o',str(out/'probe')]
subprocess.run(command,check=True)
manifest=json.loads((old/'manifest.json').read_text());rows=manifest['sample']
for row in rows:
 assert hashlib.sha256(Path(row['file']).read_bytes()).hexdigest()==row['sha256'],row['file']
(out/'manifest.json').write_text(json.dumps(manifest,indent=2))
def run(row):
 start=time.monotonic(); result=dict(row)
 try:
  p=subprocess.run([str(out/'probe'),row['file']],capture_output=True,text=True,errors='replace',timeout=120)
  result.update(returncode=p.returncode,stdout=p.stdout,stderr=p.stderr[-4000:])
 except subprocess.TimeoutExpired as e:
  result.update(timeout=True,stdout=(e.stdout or b'').decode(errors='replace') if isinstance(e.stdout,bytes) else e.stdout or '',stderr='')
 result['seconds']=time.monotonic()-start
 return result
start=time.monotonic()
with (out/'results.jsonl').open('w') as log,cf.ThreadPoolExecutor(max_workers=6) as pool:
 for n,future in enumerate(cf.as_completed([pool.submit(run,row) for row in rows]),1):
  log.write(json.dumps(future.result())+'\n'); log.flush()
  if n%50==0:print(n,round(time.monotonic()-start,1),flush=True)
print('COMPLETE',time.monotonic()-start,flush=True)
s=(old/'summarize.py').read_text().replace("Path('/tmp/nx1000')", "Path('/tmp/nx1000-current')")
exec(compile(s,'summarize.py','exec'))

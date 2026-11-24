from pathlib import Path
import sys,json,subprocess,concurrent.futures,time
sys.path.insert(0,'/home/deer/projects/nxscript/src')
from nxscript.opcodes import deobfuscate
from nxscript.bytecode import MarshalCode
rows=json.loads(Path('/tmp/nx1000/manifest.json').read_text())['sample']
root=Path('/tmp/nxinvestigate')
def check(row):
 p=subprocess.run([str(root/'probe'),row['file'],'decode-only'],capture_output=True,text=True,timeout=30)
 name=Path(row['file']).name
 native=(root/(name+'.stock.pyc')).read_bytes()[8:]
 original=(root/(name+'.obfuscated.pyc')).read_bytes()[8:]
 reference=deobfuscate(original)
 if native!=reference:return {'file':name,'match':False}
 return {'file':name,'match':True,'code_objects':len(MarshalCode(native).codes),'bytes':len(native)}
start=time.monotonic();results=[]
with concurrent.futures.ThreadPoolExecutor(max_workers=6) as pool:
 for n,result in enumerate(pool.map(check,rows),1):
  results.append(result)
  if n%100==0:print(n,'checked',flush=True)
(root/'decoder_comparison.json').write_text(json.dumps(results,indent=2))
print('TOTAL',len(results),'matches',sum(r['match'] for r in results),'code objects',sum(r.get('code_objects',0) for r in results),'seconds',time.monotonic()-start)

from pathlib import Path
import json,ast
ns={};exec(Path('/tmp/nx_remaining_graph.py').read_text().split('rows=json.loads')[0],ns)
p=Path('/tmp/nx-remaining');read=ns['read'];compare=ns['compare']
def fold(code):
 targets={t for _,_,t in code if t is not None};result=list(code)
 for i,(op,arg,target) in enumerate(code):
  if op!=103 or i+1>=len(code) or code[i+1][0]!=107 or code[i+1][1] not in ('6','7'):continue
  n=int(arg);start=i-n
  if start<0 or any(j in targets for j in range(start+1,i+2)):continue
  if any(code[j][0]!=100 or not code[j][1].startswith(('int:','str:','unicode:')) for j in range(start,i)):continue
  values=[code[j][1].split(':',1)[1] for j in range(start,i)]
  # This diagnostic covers the two observed integer/string-only membership lists.
  value='tuple:('+', '.join(values)+(',' if n==1 else '')+')'
  for j in range(start,i):result[j]=(9,'0',None)
  result[i]=(100,value,None)
 return result
for key in ['b3beb00c','f962b5f7']:
 good=True
 for line in (p/(key+'.enc.ordinary.pairs')).read_text().splitlines():
  idx,name,*_=line.split('\t');a=fold(read(p/(key+'.enc.ordinary.'+idx+'.left')));b=fold(read(p/(key+'.enc.ordinary.'+idx+'.right')))
  same,why=compare(a,b);print(key,name,same,why['reason']);good &=same
 print('ALL',good)

from pathlib import Path
import json,collections
p=Path('/tmp/nx-remaining');names=json.loads((p/'opnames.json').read_text())
def read(path):
 result=[]
 for l in path.read_text().splitlines():
  op,arg=l.split('\t',1);op=int(op);result.append((op,arg,int(arg[7:]) if arg.startswith('TARGET:') else None))
 return result
def compare(a,b):
 def resolve(code,i):
  seen=set()
  while i<len(code) and code[i][0] in (9,113):
   if i in seen:raise ValueError('jump cycle')
   seen.add(i);i=code[i][2] if code[i][0]==113 else i+1
  return i
 def successors(code,i):
  op,arg,t=code[i];n=i+1
  if op in (83,130):return []
  if op in (114,115):return [t,n] if op==114 else [n,t]
  if op in (111,112,93):return [n,t]
  if op in (120,121,122,143):return [n,t] # Include structural handler/end roots.
  if op==119:return [t]
  if op==80:
   loops=[x for x in range(i) if code[x][0]==120 and code[x][2]>i]
   if not loops:raise ValueError('unbound break')
   return [code[loops[-1]][2]]
  return [n]
 pending=[(0,0)];forward={};reverse={};visited=[]
 while pending:
  x,y=pending.pop();x=resolve(a,x);y=resolve(b,y)
  if x in forward or y in reverse:
   if forward.get(x)!=y or reverse.get(y)!=x:return False,dict(reason='nonbijective',at=[x,y],visited=visited)
   continue
  forward[x]=y;reverse[y]=x;visited.append((x,y))
  if x==len(a) or y==len(b):
   if x!=len(a) or y!=len(b):return False,dict(reason='terminal mismatch',at=[x,y],visited=visited)
   continue
  ao,aa,at=a[x];bo,ba,bt=b[y]
  if (114 if ao==115 else ao)!=(114 if bo==115 else bo) or (at is None and aa!=ba):return False,dict(reason='operation mismatch',at=[x,y],left=[names[ao],aa],right=[names[bo],ba],visited=visited)
  sa=successors(a,x);sb=successors(b,y)
  if len(sa)!=len(sb):return False,dict(reason='edge roles',at=[x,y],visited=visited)
  pending.extend(zip(sa,sb))
 return True,dict(reason='matched_with_structural_entries',nodes=len(visited),visited=visited)
rows=json.loads((p/'diff.json').read_text());results=[]
for row in rows:
 pairs=[]
 for pair in row['pairs']:
  prefix=Path(row['prefix']+'.'+pair['id']);a=read(Path(str(prefix)+'.left'));b=read(Path(str(prefix)+'.right'))
  try:same,detail=compare(a,b)
  except ValueError as e:same=False;detail=dict(reason=str(e))
  detail.pop('visited',None)
  pairs.append(dict(name=pair['name'],line=pair['line'],id=pair['id'],matched=same,**detail))
 results.append(dict(file=row['file'],prefix=row['prefix'],pairs=pairs))
(p/'graph_analysis.json').write_text(json.dumps(results,indent=2))
for row in results:
 if 'ordinary' not in row['prefix']:continue
 print(row['file'], 'ALL_MATCH' if all(x['matched'] for x in row['pairs']) else 'FAIL', [(x['name'],x.get('reason'),x.get('at'),x.get('left'),x.get('right')) for x in row['pairs'] if not x['matched']][:4])

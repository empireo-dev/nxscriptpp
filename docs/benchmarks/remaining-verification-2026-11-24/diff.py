from pathlib import Path
import json,difflib,collections
out=Path('/tmp/nx-remaining');names=json.loads((out/'opnames.json').read_text());allrows=[]
for meta in sorted(out.glob('*.pairs')):
 prefix=meta.with_suffix('');records=[]
 for line in meta.read_text().splitlines():
  parts=line.split('\t');idx=parts[0]
  a=(Path(str(prefix)+'.'+idx+'.left')).read_text().splitlines();b=(Path(str(prefix)+'.'+idx+'.right')).read_text().splitlines()
  if a==b:continue
  def key(s):
   op,_,arg=s.partition('\t');return (names[int(op)], 'JUMP' if arg.startswith('TARGET:') else arg)
  ka=list(map(key,a));kb=list(map(key,b));changes=[]
  for tag,i,j,k,l in difflib.SequenceMatcher(None,ka,kb,autojunk=False).get_opcodes():
   if tag!='equal':changes.append(dict(tag=tag,left_range=[i,j],right_range=[k,l],left=ka[max(0,i-2):min(len(a),j+2)],right=kb[max(0,k-2):min(len(b),l+2)]))
  records.append(dict(id=idx,name=parts[1],line=int(parts[2]),left_length=len(a),right_length=len(b),changes=changes))
 allrows.append(dict(file=meta.name.split('.')[0],route=meta.name.split('.')[2] if len(meta.name.split('.'))>3 else '',prefix=str(prefix),pairs=records))
(out/'diff.json').write_text(json.dumps(allrows,indent=2))
for row in allrows:
 print('\nFILE',row['prefix'])
 for pair in row['pairs']:
  # Parents whose only difference is nested code don't obscure the leaf cause.
  print(' PAIR',pair['id'],pair['name'],pair['line'],'sizes',pair['left_length'],pair['right_length'])
  for change in pair['changes'][:4]:print('  ',change['tag'],change['left_range'],change['right_range'],str(change['left'])[:650],' => ',str(change['right'])[:650])

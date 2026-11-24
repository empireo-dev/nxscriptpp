import sys,marshal,types,opcode,struct,json
prefix=sys.argv[1]
a=marshal.loads(open(prefix+'.stock.pyc','rb').read()[8:]);b=compile(open(prefix+'.fallback.py','rb').read(),a.co_filename,'exec',0,True)
issues=[]
def describe(x):
 if isinstance(x,types.CodeType):return ('CODE',x.co_name)
 return (type(x).__name__,repr(x))
def tokens(c):
 data=c.co_code;i=0;ops=[];bounds={}
 while i<len(data):
  start=i;prefix=0
  while True:
   op=ord(data[i]);i+=1;v=None
   if op>=90:v=prefix|struct.unpack_from('<H',data,i)[0];i+=2
   if op!=145:break
   prefix=v<<16
  bounds[start]=len(ops);ops.append((op,v,i))
 bounds[len(data)]=len(ops);result=[]
 for op,v,end in ops:
  if op in opcode.hasconst:v=describe(c.co_consts[v])
  elif op in opcode.hasname:v=c.co_names[v]
  elif op in opcode.haslocal:v=c.co_varnames[v]
  elif op in opcode.hasfree:v=(c.co_cellvars+c.co_freevars)[v]
  elif op in opcode.hasjabs:v=('target',bounds[v])
  elif op in opcode.hasjrel:v=('target',bounds[v+end])
  result.append((opcode.opname[op],v))
 return result
def compare(a,b,path):
 for member in ('co_flags','co_varnames','co_freevars','co_cellvars'):
  if getattr(a,member)!=getattr(b,member):issues.append((path,member,repr(getattr(a,member))[:200],repr(getattr(b,member))[:200]))
 ta=tokens(a);tb=tokens(b)
 for i,(x,y) in enumerate(zip(ta,tb)):
  if x!=y:
   issues.append((path,'instruction',i,repr(ta[max(0,i-1):i+2])[:650],repr(tb[max(0,i-1):i+2])[:650]));break
 else:
  if len(ta)!=len(tb):issues.append((path,'length',len(ta),len(tb)))
 ac=[x for x in a.co_consts if isinstance(x,types.CodeType)];bc=[x for x in b.co_consts if isinstance(x,types.CodeType)]
 for x,y in zip(ac,bc):compare(x,y,path+'.'+x.co_name)
compare(a,b,'module')
print(json.dumps(issues))

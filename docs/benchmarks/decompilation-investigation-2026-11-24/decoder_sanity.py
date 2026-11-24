import marshal,opcode,types,glob,struct
count=0;instructions=0
for file in glob.glob('/tmp/nxinvestigate/*.stock.pyc'):
 pending=[marshal.loads(open(file,'rb').read()[8:])]
 while pending:
  c=pending.pop();count+=1;pending.extend(x for x in c.co_consts if isinstance(x,types.CodeType))
  data=c.co_code;offset=0;bounds=set();jumps=[]
  while offset<len(data):
   bounds.add(offset);extended=0
   while True:
    op=ord(data[offset]);offset+=1;assert op in opcode.opmap.values(),(file,c.co_name,op)
    arg=None
    if op>=90:arg=extended|struct.unpack_from('<H',data,offset)[0];offset+=2
    if op!=145:break
    extended=arg<<16
   instructions+=1
   if op in opcode.hasconst:assert arg<len(c.co_consts)
   if op in opcode.hasname:assert arg<len(c.co_names)
   if op in opcode.haslocal:assert arg<len(c.co_varnames)
   if op in opcode.hasfree:assert arg<len(c.co_cellvars)+len(c.co_freevars)
   if op in opcode.hascompare:assert arg<11
   if op in opcode.hasjabs:jumps.append(arg)
   if op in opcode.hasjrel:jumps.append(offset+arg)
  bounds.add(len(data));assert all(x in bounds for x in jumps),(file,c.co_name,jumps)
print('PASS',len(glob.glob('/tmp/nxinvestigate/*.stock.pyc')),'files',count,'code objects',instructions,'instructions')

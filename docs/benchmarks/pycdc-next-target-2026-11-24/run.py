from pathlib import Path
import json,subprocess,concurrent.futures,time
root=Path('/home/deer/projects/nxscriptpp');out=Path('/tmp/nx-import-target');out.mkdir(exist_ok=True);build=root/'build'
s=(root/'worker/tools/verify.cpp').read_text().replace('#include <Python.h>','#include <Python.h>\n#include <fstream>\nextern std::string diagnostic_prefix;')
a=s.index('struct Successors {')
s=s[:a]+'''void diagnostic_dump(PyCodeObject* original, PyCodeObject* rebuilt, const Program& left, const Program& right) {
    static unsigned counter=0; const auto id=counter++;
    std::ofstream meta(diagnostic_prefix+".pairs",std::ios::app);
    meta << id << "\\t" << PyString_AS_STRING(original->co_name) << "\\t" << original->co_firstlineno << "\\t" << PyString_AS_STRING(rebuilt->co_name) << "\\t" << rebuilt->co_firstlineno << "\\n";
    const Program* codes[]={&left,&right};
    for(unsigned side=0;side<2;++side){
        const auto& program=*codes[side];auto view=normalize(program,false);
        std::ofstream f(diagnostic_prefix+"."+std::to_string(id)+(side?".right":".left"));
        if(!view.acyclic_transfers){f<<"CYCLIC\\n";continue;}
        std::vector<std::size_t> ranks(program.instructions.size()+1,absent);
        for(std::size_t i=0;i<view.nodes.size();++i)ranks[view.nodes[i]]=i;
        ranks.back()=view.nodes.size();
        for(auto index:view.nodes){
            const auto& op=program.instructions[index];
            f << (unconditional(op.opcode)?113:op.opcode) << "\\t";
            if(op.value){
                if(PyCode_Check(op.value))f<<"CODE:"<<PyString_AS_STRING(reinterpret_cast<PyCodeObject*>(op.value)->co_name);
                else {auto* value=PyObject_Repr(op.value);if(value){f<<Py_TYPE(op.value)->tp_name<<":"<<PyString_AS_STRING(value);Py_DECREF(value);}else PyErr_Clear();}
            }else if(op.target!=absent)f<<"TARGET:"<<ranks[view.resolve[op.target]];
            else f<<op.argument;
            f<<"\\n";
        }
    }
}

''' +s[a:]
s=s.replace('    result = local(*ca, *cb);','    diagnostic_dump(left,right,*ca,*cb);\n    result = local(*ca, *cb);')
# Record each nested failure to distinguish parent propagation from its cause.
s=s.replace('const auto finish = [&](Result result) { _comparisons[pair] = result; return result; };','''const auto finish = [&](Result result) {
        if(!result) { std::ofstream f(diagnostic_prefix+".failures",std::ios::app);f<<PyString_AS_STRING(left->co_name)<<"\\t"<<left->co_firstlineno<<"\\t"<<int(result.status)<<"\\t"<<result.reason<<"\\n"; }
        _comparisons[pair] = result; return result;
    };''')
(out/'verify.cpp').write_text(s)
objects=build/'CMakeFiles/nxscriptpp.dir/worker/tools'
cmd=['c++','-std=c++23','-O2','-I',str(root),'-iquote',str(root/'worker/tools'),'-isystem',str(build/'_deps/python273_source-src/Include'),'-isystem',str(build/'third_party/python273/config'),'/tmp/nx_remaining_probe.cpp',str(objects/'verify.cpp.o')]
cmd += [str(objects/(name+'.cpp.o')) for name in ['python_tools','literal_compaction','marshal','pycdc']]
cmd += ['/tmp/ASTree-imports.o',str(build/'third_party/python273/libpython273.a'),str(build/'third_party/pycdc/libpycdc_embed.a'),str(build/'_deps/zlib_source-build/libz.a'),'-lm','-ldl','-pthread','-o',str(out/'probe')]
subprocess.run(cmd,check=True)
rows=[json.loads(x) for x in (root/'docs/benchmarks/verification-1000-allfix-2026-11-24/results.jsonl').read_text().splitlines()];sites=json.loads(Path('/tmp/nx-remaining/relative-import-sites.json').read_text());rows=[r for r in rows if r['file'].replace('.enc','.pyc') in sites]
def run(row):
 name=row['file'];start=time.monotonic()
 p=subprocess.run([str(out/'probe'),'/tmp/nx1000-allfix/in/'+name.replace('.enc','.pyc'),str(out/name),'pycdc-only'],capture_output=True,text=True,timeout=120)
 return dict(file=name,stdout=p.stdout,stderr=p.stderr,returncode=p.returncode,seconds=time.monotonic()-start)
with concurrent.futures.ThreadPoolExecutor(6) as pool:results=list(pool.map(run,rows))
(out/'pycdc-import-results.json').write_text(json.dumps(results,indent=2));print('COMPLETE',len(results));print('\n'.join(r['file']+' '+r['stdout'].strip().replace('\n','; ') for r in results))

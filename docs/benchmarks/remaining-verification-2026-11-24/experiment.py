from pathlib import Path
import subprocess,json,concurrent.futures
root=Path('/home/deer/projects/nxscriptpp');out=Path('/tmp/nx-remaining');build=root/'build'
s=(root/'worker/tools/verify.cpp').read_text();pos=s.index('// Only compiler-style immutable constants')
s=s[:pos]+'''// INVESTIGATION ONLY: conservative dead spans and immediate membership lists.
void experimental_rules(Program& code) {
    const auto size=code.instructions.size();
    std::vector<bool> targeted(size+1,false),live(size+1,false);
    std::vector<std::size_t> pending{0};
    for(const auto& op:code.instructions){
        if(op.target!=absent)targeted[op.target]=true;
        // Conservatively retain ALL structural unwind/handler destinations.
        if(op.opcode==120||op.opcode==121||op.opcode==122||op.opcode==143||op.opcode==119)pending.push_back(op.target);
    }
    while(!pending.empty()){
        auto i=pending.back();pending.pop_back();if(i==size||live[i])continue;live[i]=true;
        const auto& op=code.instructions[i];
        if(op.target!=absent)pending.push_back(op.target);
        if(!unconditional(op.opcode)&&op.opcode!=83&&op.opcode!=130&&op.opcode!=80&&op.opcode!=119)pending.push_back(i+1);
    }
    for(std::size_t i=0;i<size;++i){
        auto& op=code.instructions[i];
        if(!live[i]){op=Instruction{9,0};continue;}
        if(op.opcode==103&&i+1<size&&!targeted[i+1]&&code.instructions[i+1].opcode==107&&
           (code.instructions[i+1].argument==6||code.instructions[i+1].argument==7))op.opcode=102;
        if(op.opcode==107&&(op.argument==7||op.argument==9)&&i+1<size&&!targeted[i+1]&&
           (code.instructions[i+1].opcode==114||code.instructions[i+1].opcode==115)){
            --op.argument;code.instructions[i+1].opcode=code.instructions[i+1].opcode==114?115:114;
        }
    }
}

''' +s[pos:]
a=s.index('    const auto normalized_view =');b=s.index('    const auto* ca =',a)
s=s[:a]+'''    const auto normalized_view = [this](const Program& source, std::optional<Program>& storage) -> const Program* {
        storage=source;
        if(std::any_of(source.instructions.begin(),source.instructions.end(),[](const auto& op){return op.opcode==134;}) && !normalize_closures(*storage))return nullptr;
        experimental_rules(*storage);
        return normalize_tuples(*storage)?&*storage:nullptr;
    };
''' +s[b:]
s=s.replace('#include <Python.h>','#include <Python.h>\n#include <fstream>\nextern std::string diagnostic_prefix;')
original=(out/'verify.cpp').read_text();start=original.index('void diagnostic_dump(');end=original.index('struct Successors',start)
pos=s.index('struct Successors');s=s[:pos]+original[start:end]+s[pos:]
s=s.replace('    result = local(*ca, *cb);','    diagnostic_dump(left,right,*ca,*cb);\n    result = local(*ca, *cb);')
(out/'verify-experiment.cpp').write_text(s)
objects=build/'CMakeFiles/nxscriptpp.dir/worker/tools'
cmd=['c++','-std=c++23','-O2','-I',str(root),'-iquote',str(root/'worker/tools'),'-isystem',str(build/'_deps/python273_source-src/Include'),'-isystem',str(build/'third_party/python273/config'),'/tmp/nx_remaining_probe.cpp',str(out/'verify-experiment.cpp')]
cmd += [str(objects/(name+'.cpp.o')) for name in ['python_tools','literal_compaction','marshal','pycdc']]
cmd += [str(build/'third_party/python273/libpython273.a'),str(build/'third_party/pycdc/libpycdc_embed.a'),str(build/'_deps/zlib_source-build/libz.a'),'-lm','-ldl','-pthread','-o',str(out/'experimental-probe')]
subprocess.run(cmd,check=True)
# Compare the already generated candidates, not rerun costly decompilation.
source=Path('/tmp/nx_remaining_probe.cpp').read_text();a=source.index('  if(argc>3) {');b=source.index('  Py_DECREF(function);',a)
source=source[:a]+'''  for(int arg=2;arg<argc;++arg) {
    diagnostic_prefix=std::string(argv[arg])+".experiment";
    try {
    std::ifstream f(argv[arg],std::ios::binary);std::string source{std::istreambuf_iterator<char>(f),{}};
    std::vector<std::uint8_t> bytes(source.begin(),source.end());
    const auto result=python.verify(payload,bytes);
    std::cout<<argv[arg]<<" "<<int(result.status)<<" "<<int(result.stage)<<" "<<result.reason<<std::endl;
    }catch(const std::exception& e){std::cout<<argv[arg]<<" ERROR "<<e.what()<<std::endl;}
  }
''' +source[b:];(out/'compare-experiment.cpp').write_text(source)
cmd[cmd.index('/tmp/nx_remaining_probe.cpp')]=str(out/'compare-experiment.cpp');cmd[-1]=str(out/'compare-experiment');subprocess.run(cmd,check=True)
rows=[json.loads(x) for x in (root/'docs/benchmarks/verification-1000-allfix-2026-11-24/results.jsonl').read_text().splitlines() if json.loads(x)['failed']]
def run(row):
 candidates=list(out.glob(row['file']+'.*.py'))
 p=subprocess.run([str(out/'compare-experiment'),'/tmp/nx1000-allfix/in/'+row['file'].replace('.enc','.pyc')]+list(map(str,candidates)),capture_output=True,text=True,timeout=30)
 return dict(file=row['file'],stdout=p.stdout,stderr=p.stderr,returncode=p.returncode)
with concurrent.futures.ThreadPoolExecutor(6) as pool:result=list(pool.map(run,rows))
(out/'experimental-results.json').write_text(json.dumps(result,indent=2))
for row in result:
 successes=[x for x in row['stdout'].splitlines() if '.py 0 ' in x];print(row['file'],'ACCEPT' if successes else 'REJECT',successes)

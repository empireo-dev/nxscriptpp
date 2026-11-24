from pathlib import Path
import subprocess,json,hashlib,time,threading,os,signal,collections,shutil
root=Path('/home/deer/projects/nxscriptpp');out=Path('/tmp/nx1000-pycdc-branches-final');out.mkdir(exist_ok=True)
old=root/'docs/benchmarks/verification-1000-2026-11-24'
manifest=json.loads((old/'manifest.json').read_text())
for row in manifest['sample']:
 assert hashlib.sha256(Path(row['file']).read_bytes()).hexdigest()==row['sha256'],row['file']
(out/'manifest.json').write_text(json.dumps(manifest,indent=2))
(out/'input-list.txt').write_text(''.join(row['file']+'\n' for row in manifest['sample']))
build=root/'build'; objs=build/'CMakeFiles/nxscriptpp.dir'
# Diagnostic copies only: record the real results without changing control flow.
s=(root/'worker/tools/python_tools.cpp').read_text()
s=s.replace('#include "python_tools.h"','#include "python_tools.h"\n#include <cstdio>\nextern unsigned long long audit_job_id;')
s=s.replace('    return verify_code_objects(left.get(), right.get());','''    const auto result = verify_code_objects(left.get(), right.get());
    std::fprintf(stderr,"AUDIT VERIFY %llu %d %d\\n", audit_job_id, int(result.status), int(result.stage));
    return result;''')
(out/'python_tools.cpp').write_text(s)
s=(root/'worker/worker_main.cpp').read_text()
s=s.replace('#include "worker_main.h"','#include "worker_main.h"\nextern unsigned long long audit_job_id;')
s=s.replace('        const auto started = std::chrono::steady_clock::now();','''        audit_job_id = message.id;
        std::fprintf(stderr, "AUDIT BEGIN %llu %lu\\n", audit_job_id, static_cast<unsigned long>(
#ifdef _WIN32
        _getpid()
#else
        getpid()
#endif
        ));
        const auto started = std::chrono::steady_clock::now();''')
s=s.replace('            execute_job(worker, job, message.id, [&](DecompileStage stage) {','''            execute_job(worker, job, message.id, [&](DecompileStage stage) {
                std::fprintf(stderr,"AUDIT STAGE %llu %d\\n",audit_job_id,int(stage));''')
s=s.replace('        ipc::write_frame(output, ipc::encode_result_frame(result));','''        std::fprintf(stderr,"AUDIT END %llu %d\\n",audit_job_id,int(result.failure.has_value()));
        ipc::write_frame(output, ipc::encode_result_frame(result));''')
(out/'worker_main.cpp').write_text(s)
command=['c++','-std=c++23','-O2','-I',str(root),'-iquote',str(root/'worker'),'-iquote',str(root/'worker/tools'),'-isystem',str(build/'_deps/python273_source-src/Include'),'-isystem',str(build/'third_party/python273/config')]
# Reuse the exact compile include flags CMake selected for master/Boost.
commands=json.loads((build/'compile_commands.json').read_text())
import shlex
mastercmd=next(c['command'] for c in commands if c['file']==str(root/'master.cpp'))
parts=shlex.split(mastercmd)
i=0
while i<len(parts):
 if parts[i].startswith('-I') or parts[i].startswith('-D'):
  command.append(parts[i])
 elif parts[i]=='-isystem':command+=parts[i:i+2];i+=1
 i+=1
command+=[str(Path(__file__).with_name('probe.cpp')),str(out/'python_tools.cpp'),str(out/'worker_main.cpp')]
command += [str(objs/(name+'.o')) for name in ['master.cpp','ipc/protocol.cpp','worker/worker.cpp','worker/job_io.cpp','worker/tools/verify.cpp','worker/tools/literal_compaction.cpp','worker/tools/marshal.cpp','worker/tools/opcode.cpp','worker/tools/pycdc.cpp','worker/tools/rotor.cpp','third_party/rotor/rotor_core.c']]
command += [str(build/'_deps/boost-build/libs/process/libboost_process.a'),str(build/'_deps/boost-build/libs/date_time/libboost_date_time.a'),str(build/'_deps/boost-build/libs/container/libboost_container.a'),str(build/'_deps/boost-build/libs/context/libboost_context.a'),str(build/'third_party/python273/libpython273.a'),str(build/'third_party/pycdc/libpycdc_embed.a'),str(build/'_deps/zlib_source-build/libz.a'),'-lm','-ldl','-pthread','-o',str(out/'probe')]
subprocess.run(command,check=True)
with (out/'prepared.tsv').open('w') as log:
 subprocess.run([str(out/'probe'),'prepare',str(out/'input-list.txt'),str(out/'in')],stdout=log,check=True)
print('PREPARED 1000 same hashed inputs',flush=True)
active={};timeouts=[];finished=0;lock=threading.Lock();start=time.monotonic()
p=subprocess.Popen([str(out/'probe'),str(out/'in'),str(out/'out')],stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True,errors='replace',bufsize=1)
def stderr_reader():
 global finished
 with (out/'stderr.txt').open('w') as log:
  for line in p.stderr:
   log.write(line);log.flush();v=line.split()
   if v[:2]==['AUDIT','BEGIN']:
    with lock:active[int(v[2])]=(int(v[3]),time.monotonic())
   elif v[:2]==['AUDIT','END']:
    with lock:active.pop(int(v[2]),None);finished+=1
    if finished%100==0:print('completed attempts',finished,'elapsed',round(time.monotonic()-start,1),flush=True)
def stdout_reader():
 with (out/'stdout.txt').open('w') as log:
  for line in p.stdout:log.write(line);log.flush()
t1=threading.Thread(target=stderr_reader);t2=threading.Thread(target=stdout_reader);t1.start();t2.start()
while p.poll() is None:
 time.sleep(.25)
 with lock:
  for job,(pid,began) in list(active.items()):
   if time.monotonic()-began>120:
    try:os.kill(pid,signal.SIGKILL);timeouts.append({'job':job,'pid':pid})
    except ProcessLookupError:pass
    del active[job]
 if time.monotonic()-start>600:
  p.kill();raise RuntimeError('batch exceeded 600 seconds')
t1.join();t2.join()
(out/'run.json').write_text(json.dumps({'returncode':p.returncode,'elapsed_seconds':time.monotonic()-start,'timeout_attempts':timeouts},indent=2))
print('COMPLETE',p.returncode,round(time.monotonic()-start,2),'timeout attempts',timeouts,flush=True)

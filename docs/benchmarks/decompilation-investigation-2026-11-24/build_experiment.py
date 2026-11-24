from pathlib import Path
import subprocess
here=Path('/tmp/nx1000')
root=here.parents[2] if here.name.startswith('verification-1000') else Path('/home/deer/projects/nxscriptpp')
out=Path('/tmp/nx1000');out.mkdir(exist_ok=True)
build=root/'build';objs=build/'CMakeFiles/nxscriptpp.dir'
command=['c++','-std=c++23','-O2','-I',str(root),'-I',str(root/'worker/tools'),'-isystem',str(build/'_deps/python273_source-src/Include'),'-isystem',str(build/'third_party/python273/config'),str(here/'probe.cpp'),str(here/'verify.cpp')]
command += [str(objs/('worker/'+name+'.o')) for name in ['worker.cpp','tools/marshal.cpp','tools/opcode.cpp','tools/pycdc.cpp','tools/rotor.cpp']]
command += ['/tmp/nxinvestigate/python_tools.o','/tmp/nxinvestigate/bytecode.o','/tmp/nxinvestigate/ASTree.o']
command += [str(objs/'third_party/rotor/rotor_core.c.o'),str(build/'third_party/python273/libpython273.a'),str(build/'third_party/pycdc/libpycdc_embed.a'),str(build/'_deps/zlib_source-build/libz.a'),'-lm','-ldl','-pthread','-o','/tmp/nxinvestigate/experiment-probe']
subprocess.run(command,check=True)

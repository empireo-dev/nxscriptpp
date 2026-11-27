#!/usr/bin/env python3
"""Linux developer check: viewport scrollback, resizes, timings and Ctrl+C.

Build ui_preview first; requires the optional pyte==0.8.2 Python package.
Captures are saved under the ignored build directory. No game data is used.
"""
from pathlib import Path
import sys,os,pty,fcntl,termios,struct,subprocess,time,select,signal,re,json
try:
 import pyte
except ImportError:
 raise SystemExit('This optional Linux UI check needs pyte==0.8.2 (pip install pyte==0.8.2).')
root=Path(__file__).resolve().parents[1]
def run(interrupt=False):
 master,slave=pty.openpty();width,height=120,36
 fcntl.ioctl(slave,termios.TIOCSWINSZ,struct.pack('HHHH',height,width,0,0))
 env=dict(os.environ,TERM='xterm-256color',LC_ALL='C.UTF-8');env.pop('NO_COLOR',None)
 process=subprocess.Popen([str(root/'out/bin/tests/ui_preview')],stdin=subprocess.DEVNULL,stdout=slave,stderr=slave,env=env);os.close(slave)
 screen=pyte.HistoryScreen(width,height,history=10000);stream=pyte.Stream(screen)
 data=bytearray();pending=bytearray();frames=0;resizes=0;start=time.monotonic();sample_changes=[];previous_sample=None;sent=False
 while time.monotonic()-start<20:
  if interrupt and not sent and time.monotonic()-start>0.4:process.send_signal(signal.SIGINT);sent=True
  if select.select([master],[],[],0.05)[0]:
   try:chunk=os.read(master,65536)
   except OSError:break
   if not chunk:break
   data.extend(chunk);pending.extend(chunk)
   while b'\x1b[J' in pending:
    stop=pending.index(b'\x1b[J')+3;frame=bytes(pending[:stop]);del pending[:stop]
    if b'\x1b[?1049l' in frame:raise RuntimeError('unexpected live-screen leave')
    stream.feed(frame.decode('utf-8'));frames+=1

    if len(screen.history.top):
     (root/'out/build/ui-scroll-failure.log').write_bytes(data)
     print('SCROLL',frames,width,height,screen.cursor,time.monotonic()-start,flush=True)
     process.kill();process.wait();raise RuntimeError('live frames scrolled the terminal')
    text='\n'.join(screen.display)
    match=re.search(r'Avg\s+([^\n]*?)\s+ETA\s+([^\n]*?)\s+Elapsed',text)
    if match:
     sample=match.groups()
     if sample!=previous_sample:
      if previous_sample is not None:sample_changes.append(time.monotonic()-start)
      previous_sample=sample
    elapsed=time.monotonic()-start
    if not interrupt and resizes==0 and elapsed>0.9:
     width,height=80,24;fcntl.ioctl(master,termios.TIOCSWINSZ,struct.pack('HHHH',height,width,0,0));screen.resize(height,width);resizes+=1
    elif not interrupt and resizes==1 and elapsed>1.7:
     width,height=120,36;fcntl.ioctl(master,termios.TIOCSWINSZ,struct.pack('HHHH',height,width,0,0));screen.resize(height,width);resizes+=1
  elif process.poll() is not None:break
 else:
  process.kill();process.wait();raise RuntimeError('dashboard did not exit')
 os.close(master);rc=process.wait(timeout=2);raw=bytes(data)
 assert b'\x1b[?1049h' in raw and b'\x1b[?1049l' in raw and b'\x1b[?25h' in raw,'terminal was not restored'
 if interrupt:
  assert rc==-signal.SIGINT;return {'interrupt_restores_terminal':True}
 assert rc==0 and frames>20 and resizes==2
 # No live frames enter main-screen history; the only ordinary-screen output is
 # the final report following the alternate-screen leave.
 final=raw.split(b'\x1b[?1049l')[-1].decode('utf-8')
 plain=re.sub(r'\x1b\[[0-9;]*m','',final).replace('\r','')
 assert '96/96' in plain and plain.count('Original:')==6
 assert sum(line.count('Folder')==2 for line in plain.splitlines())==1
 assert all(b-a>0.85 for a,b in zip(sample_changes,sample_changes[1:])),sample_changes
 (root/'out/build/ui-ftxui-final.txt').write_text(plain)
 (root/'out/build/ui-ftxui-pty.log').write_bytes(raw)
 return {'live_frames':frames,'live_scrollback_rows':len(screen.history.top),'resizes':resizes,'timing_changes_seconds':sample_changes,'final_errors':6}
report=run();report.update(run(True));
plain=subprocess.run([str(root/'out/bin/tests/ui_preview')],capture_output=True,text=True,timeout=20)
assert plain.returncode==0 and '\x1b' not in plain.stdout and '96/96' in plain.stdout and plain.stdout.count('Original:')==6
report['plain_report']=True
print(json.dumps(report))

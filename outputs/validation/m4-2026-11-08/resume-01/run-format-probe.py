import json, subprocess, sys, time
from pathlib import Path
out=Path(__file__).resolve().parent
label=sys.argv[1]
command=sys.argv[2:]
started=time.monotonic()
with (out/(label+'.log')).open('w') as log:
 p=subprocess.Popen(command,stdout=log,stderr=subprocess.STDOUT)
 (out/(label+'-pid.json')).write_text(json.dumps({'pid':p.pid,'command':command}))
 timed_out=False
 try:code=p.wait(timeout=20)
 except subprocess.TimeoutExpired:
  timed_out=True;p.terminate()
  try:p.wait(timeout=5)
  except subprocess.TimeoutExpired:p.kill();p.wait()
  code=124
r={'command':command,'exitCode':code,'timedOut':timed_out,'seconds':time.monotonic()-started,'ownedProcessStopped':p.poll() is not None}
(out/(label+'.json')).write_text(json.dumps(r,indent=2)+'\n')
print(json.dumps(r));sys.exit(code)

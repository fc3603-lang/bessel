import json,runpy,subprocess,sys,time
original=subprocess.run
log=open(__file__.replace(".py",".jsonl"),"w",buffering=1)
def traced(*args,**kwargs):
 command=args[0] if args else kwargs.get("args")
 start=time.monotonic();log.write(json.dumps({"stage":"start","command":command,"time":time.time()},default=str)+"\n")
 kwargs.setdefault("timeout",8)
 try:
  result=original(*args,**kwargs)
  log.write(json.dumps({"stage":"end","exitCode":result.returncode,"seconds":time.monotonic()-start})+"\n")
  return result
 except BaseException as error:
  log.write(json.dumps({"stage":"exception","error":str(error),"seconds":time.monotonic()-start})+"\n");raise
subprocess.run=traced
sys.argv=["tests/integration/test_render.py","build/desktop-macos-tsan/bin/bessel_render","."]
runpy.run_path(sys.argv[0],run_name="__main__")

import ctypes,hashlib,json,os,shutil,stat,subprocess,tempfile,zipfile
from pathlib import Path
root=Path.cwd();out=root/"outputs/validation/m4-2026-11-09/host-breadth-05"
assert not (out/"update-installation-receipt.json").exists(), "refuse receipt overwrite"
assert subprocess.run(["/usr/bin/pgrep","-x","Logic Pro"],capture_output=True).returncode==1, "Logic must be stopped"
matrix=json.loads((out/"full-matrix/verification.json").read_text())
assert matrix["exitCode"]==0 and len(matrix["completedPresets"])==4 and not matrix["sourceDrift"]
assert "TEMPORARY HOST DIAGNOSTIC" not in (root/"adapters/juce/BesselProcessor.cpp").read_text()
verified=json.loads((out/"full-matrix/source-manifest.json").read_text())
def build_input(name):
 return name.startswith(("include/","src/","adapters/","tests/","tools/","cmake/","third_party/")) or name in ("CMakeLists.txt","CMakePresets.json")
for name,digest in verified.items():
 if build_input(name):assert hashlib.sha256((root/name).read_bytes()).hexdigest()==digest,name
probes=json.loads((out/"au-format-matrix.json").read_text())
assert len(probes)==4 and all(p["exitCode"]==0 and p["probe"]["exitCode"]==0 and not p["probe"]["timedOut"] and p["probe"]["ownedProcessStopped"] for p in probes)

original=json.loads((root/"outputs/validation/m4-2026-11-09/logic-fixes/sandbox-safe-03/update-installation-receipt.json").read_text())
cache=(root/"build/desktop-macos-release/CMakeCache.txt").read_text().splitlines()
stage_dir=Path(next(x.split("=",1)[1] for x in cache if x.startswith("BESSEL_DESKTOP_STAGE_DIR:PATH=")))
stage=json.loads((stage_dir/"stage-report.json").read_text())["bundles"]["AU"]
source=Path(stage["path"]);target=Path(original["target"])
receipt={"target":str(target),"source":str(source),"scope":"reviewed pre-initialize negotiated-layout synchronization; retain cache epoch, sandbox-safe metadata and text fixes; replace only exact prior own receipt-matching package after Logic quit; preserve rollback","updated":False,"commands":[]}
def files(base):
 result={}
 for p in sorted(base.rglob("*")):
  if p.is_symlink():raise RuntimeError("unexpected symlink")
  if p.is_file():result[str(p.relative_to(base))]=hashlib.sha256(p.read_bytes()).hexdigest()
 return result
def run(argv):
 r=subprocess.run(argv,capture_output=True,text=True,timeout=30)
 receipt["commands"].append({"argv":argv,"exitCode":r.returncode,"stdout":r.stdout,"stderr":r.stderr});r.check_returncode();return r.stdout
try:
 previous=files(target)
 if previous!=original["installedFiles"]:raise RuntimeError("refuse update: installed AU no longer matches our own first installation")
 expected=files(source)
 assert expected["Contents/MacOS/BESSEL Development"]==stage["stagedExecutableSha256"]
 run(["/usr/bin/codesign","--verify","--deep","--strict",str(source)])
 with tempfile.TemporaryDirectory(prefix=".bessel-update-",dir=target.parent) as scratch:
  prepared=Path(scratch)/target.name
  for p in [source,*sorted(source.rglob("*"))]:
   d=prepared/p.relative_to(source)
   if p.is_dir():d.mkdir(parents=True,exist_ok=True)
   elif p.is_file():d.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(p,d);d.chmod(stat.S_IMODE(p.stat().st_mode))
  assert files(prepared)==expected
  run(["/usr/bin/codesign","--verify","--deep","--strict",str(prepared)])
  if files(target)!=previous:raise RuntimeError("installed AU changed during preparation")
  libc=ctypes.CDLL("/usr/lib/libSystem.B.dylib",use_errno=True);rename=libc.renamex_np
  rename.argtypes=[ctypes.c_char_p,ctypes.c_char_p,ctypes.c_uint];rename.restype=ctypes.c_int
  if rename(os.fsencode(prepared),os.fsencode(target),0x00000002):
   e=ctypes.get_errno();raise OSError(e,os.strerror(e))
  receipt["updated"]=True
  try:
   assert files(target)==expected and files(prepared)==previous
   run(["/usr/bin/codesign","--verify","--deep","--strict",str(target)])
   backup=Path(tempfile.mkdtemp(prefix="bessel-au-rollback-"))/target.name
   prepared.rename(backup)
   receipt["rollbackPath"]=str(backup)
  except BaseException:
   if prepared.exists() and files(prepared)==previous and files(target)==expected:
    if rename(os.fsencode(prepared),os.fsencode(target),0x00000002)==0:receipt["updated"]=False;receipt["rolledBack"]=True
   raise
 receipt.update(previousFiles=previous,installedFiles=files(target),stageIdentity=stage)
 with zipfile.ZipFile(out/"previous-installed-AU.zip","w",zipfile.ZIP_DEFLATED) as archive:
  for p in sorted(backup.rglob("*")):
   if p.is_file():archive.write(p,str(Path(target.name)/p.relative_to(backup)))
 code=run(["/usr/bin/auval","-v","aufx","Bssl","Hnkl","-strict"])
 (out/"auval-updated-strict.log").write_text(code)
 assert "AU VALIDATION SUCCEEDED." in code
 receipt["exitCode"]=0
except Exception as error:receipt.update(exitCode=1,error=str(error))
finally:(out/"update-installation-receipt.json").write_text(json.dumps(receipt,indent=2)+"\n")
print(json.dumps({k:receipt.get(k) for k in ["updated","rolledBack","rollbackPath","exitCode","error"]}))
raise SystemExit(receipt["exitCode"])

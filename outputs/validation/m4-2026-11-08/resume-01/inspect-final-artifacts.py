import hashlib,json,subprocess
from pathlib import Path
root=Path.cwd()
result={"scope":"actual local staged bundle identity, architecture, signature and format exports","presets":{}}
for preset in ["desktop-macos-debug","desktop-macos-release","desktop-macos-asan","desktop-macos-tsan"]:
 report=json.loads((root/"outputs/validation/m4-2026-11-08/desktop-final-03"/(preset+"-stage-report.json")).read_text())
 products={}
 for kind,entry in report["bundles"].items():
  bundle=Path(entry["path"]);binary=bundle/"Contents/MacOS/BESSEL Development"
  commands=[]
  for argv in [["/usr/bin/lipo","-archs",str(binary)],["/usr/bin/codesign","--verify","--deep","--strict",str(bundle)],["/usr/bin/nm","-gU",str(binary)]]:
   run=subprocess.run(argv,capture_output=True,text=True,check=True)
   commands.append({"argv":argv,"exitCode":run.returncode,"stdout":run.stdout if argv[0]!="/usr/bin/nm" else "\n".join(x for x in run.stdout.splitlines() if any(s in x for s in ["AUFactory","JuceAUFactory","GetPluginFactory","bundleEntry","bundleExit","__ZN4juce6StringC"])) ,"stderr":run.stderr})
  assert commands[0]["stdout"].strip()=="arm64"
  if kind=="AU":assert "_BESSEL_DevelopmentAUFactory" in commands[2]["stdout"]
  if kind=="VST3":
   assert "_GetPluginFactory" in commands[2]["stdout"] and "_bundleEntry" in commands[2]["stdout"]
   assert "__ZN4juce6StringC" not in commands[2]["stdout"]
  h=hashlib.sha256(binary.read_bytes()).hexdigest();assert h==entry["stagedExecutableSha256"]
  products[kind]={"path":str(bundle),"sha256":h,"bundleId":entry["bundleId"],"commands":commands}
 result["presets"][preset]=products
(root/"outputs/validation/m4-2026-11-08/resume-01/final-artifact-identity.json").write_text(json.dumps(result,indent=2)+"\n")
print("Verified 12 staged bundles: arm64, strict signatures, hashes, AU/VST3 exports; no exported JUCE String constructors in VST3.")

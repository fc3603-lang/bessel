from pathlib import Path
import json,hashlib
root=Path.cwd();out=root/"outputs/validation/m4-2026-11-08/delivery-01"
binding=json.loads((out/"verification-binding.json").read_text())
for name,digest in binding["evidenceHashes"].items():
 assert hashlib.sha256((root/name).read_bytes()).hexdigest()==digest,name
source=json.loads((out/"source-manifest.json").read_text())
for name,digest in source.items():
 assert hashlib.sha256((root/name).read_bytes()).hexdigest()==digest,name
for folder in ["core-final-02","desktop-final-03"]:
 result=json.loads((out.parent/folder/"verification.json").read_text())
 assert result["exitCode"]==0 and not result["sourceDrift"],folder
au=json.loads((out.parent/"resume-01/au-format-matrix.json").read_text())
assert len(au)==4 and all(row["exitCode"]==0 for row in au)
result={"result":"PASS","evidenceFilesVerified":len(binding["evidenceHashes"]),"sourceFilesVerified":len(source),"corePresets":4,"desktopPresets":4,"auExplicitProbes":4,"desktopCurrentBuildInputDrift":binding["desktopCurrentBuildInputDrift"],"coreCurrentRelevantInputDrift":binding["coreCurrentRelevantInputDrift"],"notValidated":["actual Logic/Cubase","physical device","final locked-Mac GUI observation"]}
(out/"final-readback.json").write_text(json.dumps(result,indent=2)+"\n")
print(json.dumps(result))

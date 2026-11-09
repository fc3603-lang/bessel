import json,subprocess,sys
from pathlib import Path
root=Path.cwd()
results=[]
for preset in ["desktop-macos-debug","desktop-macos-release","desktop-macos-asan","desktop-macos-tsan"]:
 report=json.loads((root/"outputs/validation/m4-2026-11-09/logic-fixes/full-matrix"/(preset+"-stage-report.json")).read_text())
 command=[sys.executable,"outputs/validation/m4-2026-11-09/logic-fixes/run-probe.py","au-fixes-"+preset,str(root/"build"/preset/"bin/bessel_au_format_probe"),report["bundles"]["AU"]["path"]]
 r=subprocess.run(command,cwd=root)
 results.append({"preset":preset,"exitCode":r.returncode,"bundle":report["bundles"]["AU"]})
 if r.returncode:break
(root/"outputs/validation/m4-2026-11-09/logic-fixes/au-format-matrix.json").write_text(json.dumps(results,indent=2)+"\n")
sys.exit(int(len(results)!=4 or any(r["exitCode"] for r in results)))

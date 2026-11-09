import hashlib,json,subprocess,sys
from pathlib import Path
root=Path.cwd();out=root/'outputs/validation/m4-2026-11-09/logic-fixes/sandbox-safe-03'
matrix=json.loads((out/'full-matrix/verification.json').read_text())
assert matrix['exitCode']==0 and not matrix['sourceDrift']
rows=[]
for preset in matrix['completedPresets']:
 stage=json.loads((out/'full-matrix'/f'{preset}-stage-report.json').read_text())['bundles']['AU']
 bundle=Path(stage['path']);exe=root/'build'/preset/'bin/bessel_au_format_probe'
 assert hashlib.sha256((bundle/'Contents/MacOS/BESSEL Development').read_bytes()).hexdigest()==stage['stagedExecutableSha256']
 plist=json.loads(subprocess.check_output(['/usr/bin/plutil','-convert','json','-o','-',str(bundle/'Contents/Info.plist')]))
 assert plist['AudioComponents'][0]['sandboxSafe'] is True
 label='sandbox-safe-native-'+preset
 r=subprocess.run([sys.executable,str(root/'outputs/validation/m4-2026-11-09/logic-fixes/run-probe.py'),label,str(exe),str(bundle)])
 rows.append({'preset':preset,'exitCode':r.returncode,'bundle':stage,'probeSha256':hashlib.sha256(exe.read_bytes()).hexdigest(),'sandboxSafe':True,'log':str(out.parent/(label+'.log'))})
 (out/'au-format-matrix.json').write_text(json.dumps(rows,indent=2)+'\n')
 if r.returncode:sys.exit(r.returncode)

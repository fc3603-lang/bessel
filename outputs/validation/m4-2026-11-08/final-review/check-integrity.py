import pathlib,hashlib,json,difflib,shlex
root=pathlib.Path.cwd();out=root/'outputs/validation/m4-2026-11-08/final-review'
def sha(p): return hashlib.sha256(p.read_bytes()).hexdigest()
manifest=json.loads((root/'.superpowers/m4/final-review-source.json').read_text())
current={p:sha(root/p) for p in manifest}
parts=[]
for p in manifest:
 old=root/'.superpowers/m4/baseline-source'/p
 a=old.read_text().splitlines(keepends=True) if old.exists() else []
 b=(root/p).read_text().splitlines(keepends=True)
 parts.extend(difflib.unified_diff(a,b,fromfile='m3/'+p,tofile='m4/'+p))
patch=''.join(parts)
helper=json.loads((root/'.superpowers/m4/helpers-reviewed-file-hashes.json').read_text())
results=json.loads((root/'outputs/validation/m4-2026-11-08/resume-01/results.json').read_text())
logs={r['log']:sha(root/'outputs/validation/m4-2026-11-08/resume-01'/r['log'])==r['logSha256'] for r in results['records']}
build=root/'build/m4-processor/adapters/juce'
link=shlex.split((build/'CMakeFiles/bessel_juce_processor_tests.dir/link.txt').read_text())
inputs={str((build/p).resolve().relative_to(root)):sha(build/p) for p in link if p.endswith(('.a','.o')) and '/tests/' not in p}
evidence={'sourceDrift':[p for p in manifest if current[p]!=manifest[p]],'currentSource':current,'baselinePatchMatches':patch==(root/'.superpowers/m4/final-review.patch').read_text(),'helperDrift':[p for p,h in helper.items() if sha(root/p)!=h],'resumeLogHashChecks':logs,'linkedProductionAndJuceInputs':inputs,'probeSource':sha(out/'lifecycle-probe.cpp'),'probeExecutable':sha(out/'lifecycle-probe'),'probeResults':sha(out/'probe-results.json')}
(out/'integrity.json').write_text(json.dumps(evidence,indent=2))
print(json.dumps({k:v for k,v in evidence.items() if k in ['sourceDrift','baselinePatchMatches','helperDrift']}))
print('resume logs verified',sum(logs.values()),'/',len(logs),'linked objects/libraries hashed',len(inputs))

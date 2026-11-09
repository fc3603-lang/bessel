import pathlib,shlex,subprocess,json,hashlib
root=pathlib.Path.cwd()
out=root/'outputs/validation/m4-2026-11-08/review-fix-replay'
build=root/'build/desktop-macos-debug/adapters/juce'
flags={}
for l in (build/'CMakeFiles/bessel_juce_processor_tests.dir/flags.make').read_text().splitlines():
 if ' = ' in l:
  a,b=l.split(' = ',1);flags[a]=shlex.split(b)
compile=['/usr/bin/c++',*flags['CXX_DEFINES'],*flags['CXX_INCLUDES'],*flags['CXX_FLAGS'],'-c',str(out/'lifecycle-probe.cpp'),'-o',str(out/'lifecycle-probe.o')]
link=shlex.split((build/'CMakeFiles/bessel_juce_processor_tests.dir/link.txt').read_text())
link=[a for a in link if not ('/tests/' in a and a.endswith('.o'))]
link.insert(1,str(out/'lifecycle-probe.o'))
link[link.index('-o')+1]=str(out/'lifecycle-probe')
results=[]
for name,argv in [('compile',compile),('link',link),('probe',[str(out/'lifecycle-probe')])]:
 r=subprocess.run(argv,cwd=build,text=True,capture_output=True,timeout=60)
 (out/(name+'.log')).write_text(r.stdout+r.stderr)
 results.append({'name':name,'argv':argv,'cwd':str(build),'exit':r.returncode,'output':r.stdout+r.stderr})
 print(name,r.returncode,r.stdout+r.stderr)
 if r.returncode and name!='probe':break
(out/'probe-results.json').write_text(json.dumps(results,indent=2))

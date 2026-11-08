from pathlib import Path
import hashlib,json,shlex,struct,subprocess
root=Path(__file__).resolve().parents[3]
work=Path(__file__).resolve().parent/'audio'
work.mkdir(exist_ok=True)
binary=root/'build/core-release/bin/bessel_render'
fixtures=root/'tests/fixtures/rigs'
checks=[]
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def cli(*args):
    command=[str(binary),*map(str,args)]
    print(shlex.join(command),flush=True)
    subprocess.run(command,cwd=root,check=True)
def read(p):
    data=p.read_bytes(); pos=12; samples=None; spec=None
    assert data[:4]==b'RIFF' and data[8:12]==b'WAVE'
    while pos<len(data):
        tag,size=struct.unpack_from('<4sI',data,pos);pos+=8
        if tag==b'fmt ':spec=struct.unpack_from('<HHIIHH',data,pos)
        if tag==b'data':samples=struct.unpack_from('<'+'f'*(size//4),data,pos)
        pos+=size+(size%2)
    assert spec and samples is not None and spec[0]==3 and spec[1]==1 and spec[2]==48000
    return list(samples)
def render(name,input,expected,tests=False):
    output=work/f'{name}.wav';report=work/f'{name}.json'
    args=['render','--rig',fixtures/f'{name}.rig','--input',input,'--output',output,'--report',report,'--block-size','31']
    if tests:args+=['--enable-test-modules']
    cli(*args)
    actual=read(output);info=json.loads(report.read_bytes())
    assert len(actual)==len(expected) and info['outputFrames']==len(expected)
    error=max((abs(a-b) for a,b in zip(actual,expected)),default=0)
    assert error<=1e-6,(name,error)
    checks.append({'rig':name,'maxAbsError':error,'nonzeroFrames':[i for i,v in enumerate(actual) if v], 'inputSha256':sha(input),'outputSha256':sha(output),'reportSha256':sha(report),'metadata':info})
reference=work/'reference.wav'
values=[0,1,-1,.25]
payload=struct.pack('<4f',*values)
reference.write_bytes(b'RIFF'+struct.pack('<I',36+len(payload))+b'WAVEfmt '+struct.pack('<IHHIIHH',16,3,1,48000,192000,4,32)+b'data'+struct.pack('<I',len(payload))+payload)
render('identity',reference,values)
cli('compare','--actual',work/'identity.wav','--reference',reference,'--max-error','0')
render('order-gain-square',reference,[4*x*x for x in values],True)
render('order-square-gain',reference,[2*x*x for x in values],True)
impulse=work/'impulse.wav'
cli('generate','--signal','impulse','--sample-rate','48000','--channels','1','--frames','512','--output',impulse)
assert read(impulse)==[1]+[0]*511
render('latency',impulse,[float(i==17) for i in range(512)])
render('delay',impulse,[float(i==240) for i in range(512)])
summary={'result':'PASS','reference':'independent Python struct/math; no core-generated golden','binarySha256':sha(binary),'checks':checks}
(Path(__file__).resolve().parent/'reference-results.json').write_text(json.dumps(summary,indent=2)+'\n')
print('PASS: independent sample, order and impulse-position checks; 5 rendered WAV/JSON pairs',flush=True)

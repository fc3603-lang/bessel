import hashlib,json,math,struct
from pathlib import Path
root=Path.cwd();session=root/'outputs/validation/m4-2026-11-09/logic-session-01'
rows=[]
for p in sorted(session.glob('logic-*.wav')):
 if p.stat().st_size>4_000_000:
  rows.append({'file':p.name,'analysis':'not parsed: oversized historical range-error file','bytes':p.stat().st_size});continue
 raw=p.read_bytes();assert raw[:4]==b'RIFF' and raw[8:12]==b'WAVE',p.name
 at=12;fmt=None;data=None
 while at+8<=len(raw):
  key=raw[at:at+4];size=struct.unpack_from('<I',raw,at+4)[0];chunk=raw[at+8:at+8+size]
  assert len(chunk)==size,p.name
  if key==b'fmt ':fmt=struct.unpack_from('<HHIIHH',chunk)
  if key==b'data':data=chunk
  at+=8+size+(size&1)
 assert fmt and data is not None and fmt[0]==3 and fmt[5]==32,p.name
 samples=[v[0] for v in struct.iter_unpack('<f',data)];channels=fmt[1]
 assert len(samples)%channels==0 and all(map(math.isfinite,samples)),p.name
 details=[]
 for c in range(channels):
  values=samples[c::channels];nonzero=[i for i,v in enumerate(values) if v!=0]
  details.append({'channel':c,'firstSample':values[0],'lastSample':values[-1],'min':min(values),'max':max(values),'nonzeroFrames':len(nonzero),'firstNonzeroFrame':nonzero[0] if nonzero else None,'lastNonzeroFrame':nonzero[-1] if nonzero else None})
 rows.append({'file':p.name,'sha256':hashlib.sha256(raw).hexdigest(),'sampleRate':fmt[2],'channels':channels,'frames':len(samples)//channels,'allFinite':True,'channelDetails':details})
out=session/'wave-analysis-20261109.json';assert not out.exists();out.write_text(json.dumps({'scope':'structural diagnosis only; does not replace reference comparisons','files':rows},indent=2)+'\n')
print(json.dumps({'filesRecorded':len(rows),'output':str(out),'parsedFiles':sum('allFinite' in r for r in rows)}))

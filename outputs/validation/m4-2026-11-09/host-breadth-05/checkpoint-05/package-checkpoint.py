"""Package local checkpoint from read-back files; no network or installation."""
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import zipfile

root = Path.cwd()
out = Path(__file__).resolve().parent


def sha(data):
    return hashlib.sha256(data).hexdigest()


def archive(name, entries, scope):
    destination = out / name
    assert not destination.exists(), f"refuse replacing existing archive: {destination}"
    identities = {}
    with zipfile.ZipFile(destination, "x", zipfile.ZIP_DEFLATED, compresslevel=6) as z:
        for path, member in sorted(entries, key=lambda x:x[1]):
            assert member not in identities, member
            before = path.read_bytes()
            z.write(path, member)
            identities[member] = sha(before)
    with zipfile.ZipFile(destination) as z:
        assert z.testzip() is None
        assert set(z.namelist()) == identities.keys()
        for member, digest in identities.items():
            assert sha(z.read(member)) == digest, member
    return {"file":name, "bytes":destination.stat().st_size,
            "sha256":sha(destination.read_bytes()), "members":len(identities),
            "scope":scope, "memberHashes":identities}


source = json.loads((out / "source-manifest.json").read_text())
for name, digest in source.items():
    assert sha((root / name).read_bytes()) == digest, name
artifacts = [archive("BESSEL-source-host05.zip", [(root/n,"bessel-main/"+n) for n in source],
                     "current source/docs; no build outputs or JUCE dependency tree; rebuild with locked acquisition instructions")]

entries = []
for directory in (root / "outputs/validation", root / ".superpowers"):
    for path in directory.rglob("*"):
        if path.is_file() and path.suffix != ".zip" and "__pycache__" not in path.parts and out not in path.parents:
            entries.append((path, "bessel-main/" + str(path.relative_to(root))))
# Include this checkpoint's receipts, but never recursively include its archives.
for path in out.iterdir():
    if path.is_file() and path.suffix != ".zip" and path.name != "archive-manifest.json":
        entries.append((path, "bessel-main/" + str(path.relative_to(root))))
artifacts.append(archive("BESSEL-validation-history-host05.zip", entries,
                         "all local validation and implementation/review records except older ZIP archives, caches and this archive; saved on-disk Logic projects, current aux is an unfinished preparation"))

receipt = json.loads((out.parent / "update-installation-receipt.json").read_text())
target = Path(receipt["target"])
installed = {str(p.relative_to(target)):sha(p.read_bytes()) for p in target.rglob("*") if p.is_file()}
assert installed == receipt["installedFiles"]
artifacts.append(archive("BESSEL-installed-AU-host05.zip",
                         [(target/n,target.name+"/"+n) for n in installed],
                         "exact installed internal development AU, not a released/notarized product; no automatic install"))
manifest = {"recordedAt":datetime.now(timezone.utc).isoformat(), "localOnly":True,
            "githubSynced":False, "fullM4":"PENDING",
            "notFullConversationExport":True,
            "aux":"unfinished preparation; user sidechain action pending",
            "artifacts":artifacts}
(out / "archive-manifest.json").write_text(json.dumps(manifest,indent=2)+"\n")
print(json.dumps([{k:v for k,v in a.items() if k!='memberHashes'} for a in artifacts]))

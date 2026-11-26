#!/usr/bin/env python3
"""Check explicitly staged NAM and Eigen trees against the lock, without network."""
import argparse
import hashlib
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]


def verify(source, expected):
    if not source.is_dir():
        raise ValueError(f"dependency source does not exist: {source}")
    found = {}
    for path in sorted(source.rglob('*')):
        if path.name == '.DS_Store':
            continue
        if path.is_symlink():
            raise ValueError(f"unexpected dependency symlink: {path}")
        if path.is_file():
            found[str(path.relative_to(source))] = hashlib.sha256(path.read_bytes()).hexdigest()
    differences = sorted(n for n in found.keys() | expected.keys()
                         if found.get(n) != expected.get(n))
    if differences:
        raise ValueError(f"dependency content mismatch: {differences[:8]}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--nam', type=Path, required=True)
    parser.add_argument('--eigen', type=Path, required=True)
    args = parser.parse_args()
    lock = json.loads((ROOT / 'third_party/nam.lock.json').read_text())
    try:
        verify(args.nam, lock['nam']['files'])
        verify(args.eigen, lock['eigen']['files'])
    except (ValueError, OSError) as error:
        print(str(error), file=sys.stderr)
        return 1
    print(f"NAM {lock['nam']['commit']}; Eigen {lock['eigen']['commit']}; source identity PASS")
    return 0


if __name__ == '__main__':
    raise SystemExit(main())

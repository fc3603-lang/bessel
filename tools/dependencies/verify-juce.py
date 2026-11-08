#!/usr/bin/env python3
"""Validate an explicitly supplied JUCE source against the project lock; no network."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[2]


def verify(source, lock):
    if not source.is_dir():
        raise ValueError('JUCE source directory does not exist')
    cmake = source / 'CMakeLists.txt'
    if not cmake.is_file() or cmake.stat().st_size > 1024 * 1024:
        raise ValueError('JUCE source CMakeLists mismatch')
    version = re.search(r'project\(JUCE\s+VERSION\s+([0-9.]+)\s', cmake.read_text())
    if not version or version.group(1) != lock['version']:
        raise ValueError('JUCE source version mismatch')
    files = {}
    for path in sorted(source.rglob('*')):
        if path.name == '.DS_Store':
            continue
        if path.is_symlink():
            value = 'symlink:' + os.readlink(path)
        elif path.is_file():
            value = hashlib.sha256(path.read_bytes()).hexdigest()
        else:
            continue
        files[str(path.relative_to(source))] = value
    fingerprint = hashlib.sha256(json.dumps(files, sort_keys=True, separators=(',', ':')).encode()).hexdigest()
    if len(files) != lock['sourceFileCount'] or fingerprint != lock['sourceTreeSha256']:
        raise ValueError('JUCE source tree fingerprint mismatch; use the exact locked archive')
    return {'name': lock['name'], 'version': version.group(1), 'commit': lock['commit'],
            'sourceTreeSha256': fingerprint, 'sourceFileCount': len(files)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('--lock', type=Path, default=ROOT / 'third_party/juce.lock.json')
    args = parser.parse_args()
    try:
        lock = json.loads(args.lock.read_text())
        if lock['schemaVersion'] != 1 or lock['name'] != 'JUCE':
            raise ValueError('unsupported dependency lock')
        print(json.dumps(verify(args.source.resolve(), lock), sort_keys=True))
        return 0
    except (OSError, ValueError, KeyError) as error:
        print(f'JUCE verification failed: {error}', file=sys.stderr)
        return 1


if __name__ == '__main__':
    raise SystemExit(main())

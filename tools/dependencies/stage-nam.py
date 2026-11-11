#!/usr/bin/env python3
"""Stage explicit upstream archives after exact source-tree verification; no network."""
import argparse
import importlib.util
import json
from pathlib import Path
import tarfile
import tempfile

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('verify_nam', Path(__file__).with_name('verify-nam.py'))
verifier = importlib.util.module_from_spec(spec)
spec.loader.exec_module(verifier)


def stage(archive, destination, expected):
    if destination.exists():
        verifier.verify(destination, expected)
        return
    with tempfile.TemporaryDirectory(prefix='.nam-stage-', dir=destination.parent) as work:
        work = Path(work)
        with tarfile.open(archive, 'r:gz') as source:
            source.extractall(work, filter='data')
        roots = list(work.iterdir())
        if len(roots) != 1 or not roots[0].is_dir():
            raise ValueError('archive must have one top-level source directory')
        verifier.verify(roots[0], expected)
        roots[0].rename(destination)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--nam-archive', type=Path, required=True)
    parser.add_argument('--eigen-archive', type=Path, required=True)
    parser.add_argument('--destination', type=Path, required=True)
    args = parser.parse_args()
    lock = json.loads((ROOT / 'third_party/nam.lock.json').read_text())
    args.destination.mkdir(parents=True, exist_ok=True)
    stage(args.nam_archive, args.destination / ('NAM-' + lock['nam']['commit']), lock['nam']['files'])
    stage(args.eigen_archive, args.destination / ('eigen-' + lock['eigen']['commit']), lock['eigen']['files'])
    print('PASS exact NAM/Eigen source trees staged; no network or system installation')


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""Run a command without a shell and retain its exit code, output and provenance."""

import argparse
from datetime import datetime
import hashlib
import json
from pathlib import Path
import platform
import subprocess
import sys
from zoneinfo import ZoneInfo

ROOT = Path(__file__).resolve().parents[2]
EXCLUDED = {"build", "outputs", ".git", ".superpowers", "node_modules", "dist", "__pycache__"}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def command_output(command):
    try:
        result = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, check=False)
        return {"exitCode": result.returncode, "stdout": result.stdout.strip(), "stderr": result.stderr.strip()}
    except OSError as error:
        return {"exitCode": 127, "stdout": "", "stderr": str(error)}


def snapshot(output):
    manifest = {
        str(path.relative_to(ROOT)): digest(path)
        for path in sorted(ROOT.rglob("*"))
        if path.is_file() and not EXCLUDED.intersection(path.relative_to(ROOT).parts)
        and path.name != ".DS_Store"
    }
    environment = {
        "recordedAt": datetime.now(ZoneInfo("Asia/Shanghai")).isoformat(),
        "platform": platform.platform(), "machine": platform.machine(),
        "python": sys.version, "workingDirectory": str(ROOT),
        "git": command_output(["git", "status", "--short", "--branch"]),
        "compiler": command_output(["clang++", "--version"]),
        "cmake": command_output(["cmake", "--version"]),
        "cpu": command_output(["sysctl", "-n", "machdep.cpu.brand_string"]),
        "dependencies": json.loads((ROOT / "third_party/manifest.json").read_text()),
    }
    (output / "environment.json").write_text(json.dumps(environment, indent=2, ensure_ascii=False) + "\n")
    (output / "source-manifest.json").write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n")
    baseline_file = output / "baseline.json"
    if baseline_file.exists():
        baseline = json.loads(baseline_file.read_text())["files"]
        summary = {
            "git": None,
            "added": sorted(manifest.keys() - baseline.keys()),
            "changed": sorted(name for name in manifest.keys() & baseline.keys() if manifest[name] != baseline[name]),
            "removed": sorted(baseline.keys() - manifest.keys()),
            "unchangedCount": sum(manifest[name] == baseline[name] for name in manifest.keys() & baseline.keys()),
        }
        (output / "change-summary.json").write_text(json.dumps(summary, indent=2, ensure_ascii=False) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--label", default="command")
    parser.add_argument("--expect-exit", type=int, default=0)
    parser.add_argument("--snapshot", action="store_true")
    parser.add_argument("command", nargs=argparse.REMAINDER)
    args = parser.parse_args()
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    if args.snapshot:
        snapshot(output)
    command = args.command[1:] if args.command[:1] == ["--"] else args.command
    if not command:
        if args.snapshot:
            print(f"snapshot: {output}")
            return 0
        parser.error("provide --snapshot or a command after --")
    if not args.label or any(c not in "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_" for c in args.label):
        parser.error("label must use letters, digits, '-' or '_'")
    started = datetime.now(ZoneInfo("Asia/Shanghai"))
    try:
        result = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, check=False)
        code, stdout, stderr = result.returncode, result.stdout, result.stderr
    except OSError as error:
        code, stdout, stderr = 127, "", str(error) + "\n"
    ended = datetime.now(ZoneInfo("Asia/Shanghai"))
    log = output / f"{args.label}-{started.strftime('%Y%m%dT%H%M%S%f')}.log"
    log.write_text("STDOUT\n" + stdout + "\nSTDERR\n" + stderr)
    record = {
        "label": args.label, "command": command, "cwd": str(ROOT),
        "startedAt": started.isoformat(), "durationSeconds": (ended - started).total_seconds(),
        "exitCode": code, "expectedExitCode": args.expect_exit,
        "matchedExpectedExit": code == args.expect_exit, "log": log.name, "logSha256": digest(log),
    }
    journal = output / "commands.jsonl"
    with journal.open("a") as stream:
        stream.write(json.dumps(record, ensure_ascii=False) + "\n")
    records = [json.loads(line) for line in journal.read_text().splitlines()]
    (output / "results.json").write_text(json.dumps({"commands": len(records), "allExpected": all(r["matchedExpectedExit"] for r in records), "records": records}, indent=2, ensure_ascii=False) + "\n")
    print(f"{args.label}: exit={code}, expected={args.expect_exit}, log={log}")
    if code != args.expect_exit:
        print("\n".join((stdout + stderr).splitlines()[-60:]), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

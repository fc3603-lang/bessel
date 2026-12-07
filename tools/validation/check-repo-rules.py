#!/usr/bin/env python3
"""Repository rules that used to live only as prose in AGENTS.md / docs/development-rules.md.

Each rule is a plain text check over the source tree. Run with no arguments to check the
tree (exit 1 on a violation), or with --self-test to prove every rule still fires on a
seeded violation and stays quiet on a clean example. CTest runs both (repo_rules).

Frozen fixtures: tests/fixtures/frozen.sha256 lists every file under tests/fixtures/v*/ and
tests/fixtures/parameter-definitions/.
A new fixture directory is added with --record-new (it only appends unlisted files; it never
rewrites a listed hash, so an old fixture cannot be regenerated silently).
"""

import argparse
import hashlib
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CXX = {".cpp", ".hpp", ".h", ".mm", ".cc"}
ROOT_INSTRUCTIONS_LIMIT = 6656  # bytes; AGENTS.md keeps only what these checks cannot catch.


def sources(root, *dirs):
    for d in dirs:
        base = root / d
        if base.exists():
            yield from (p for p in sorted(base.rglob("*")) if p.suffix in CXX and p.is_file())


def code_lines(path):
    """Lines with // comments removed (string contents kept)."""
    for number, line in enumerate(path.read_text(errors="replace").splitlines(), 1):
        if is_comment(line):
            continue
        yield number, line


COMMENT = re.compile(r"^\s*(//|/\*|\*(\s|/|$))")


def is_comment(line):
    return bool(COMMENT.match(line))


FUNCTION_START = re.compile(r"^[A-Za-z].*?\b(\w+)::(~?\w+)\s*\(")


def enclosing_function(lines, index):
    """Name (Class::function) of the out-of-line definition that contains line `index` (0-based)."""
    for i in range(index, -1, -1):
        m = FUNCTION_START.match(lines[i])
        if m:
            return f"{m.group(1)}::{m.group(2)}"
    return None


def rel(root, path):
    return path.relative_to(root).as_posix()


# --------------------------------------------------------------------------- rules
def rule_core_without_juce(root):
    """Default core (include/, src/, tools/) never depends on JUCE."""
    pattern = re.compile(r'#\s*include\s*[<"]juce|\bjuce::')
    for path in sources(root, "include", "src", "tools"):
        for n, line in code_lines(path):
            if pattern.search(line):
                yield f"{rel(root, path)}:{n}: JUCE in the core"


def rule_objcxx_symbols_hidden(root):
    """JUCE's Objective-C++ symbols are hidden like C++ ones, so a JUCE host cannot interpose its own runtime."""
    path = root / "adapters/juce/CMakeLists.txt"
    if path.exists() and not re.search(r"OBJCXX_VISIBILITY_PRESET\s+hidden", path.read_text()):
        yield "adapters/juce/CMakeLists.txt: plug-in targets must set OBJCXX_VISIBILITY_PRESET hidden"


def rule_flat_menus(root):
    """Menus are flat: no nested submenus (selection from nested submenus is unconfirmed in Logic)."""
    for path in sources(root, "adapters"):
        for n, line in code_lines(path):
            if re.search(r"addSubMenu|setSubMenu|\bsubMenu\s*=", line):
                yield f"{rel(root, path)}:{n}: nested submenu (use a flat menu with section headers)"


ENGINE_PROCESS = re.compile(r"\bengine\w*(\.get\(\))?\s*\)?\s*(->|\.)\s*process\s*\(")
ENGINE_ENTRIES = {"BesselProcessor::render", "BesselProcessor::prepareToPlay"}
RENDER_CALL = re.compile(r"\brender\s*\(")
RENDER_CALLERS = {"BesselProcessor::processBlock", "BesselProcessor::readEditorState"}


def rule_single_engine_entry(root):
    """The adapter runs the engine only from render (processBlock / idle apply) and the prepare pre-roll."""
    for path in sources(root, "adapters"):
        lines = path.read_text(errors="replace").splitlines()
        for i, line in enumerate(lines):
            if line.lstrip().startswith("//") or not ENGINE_PROCESS.search(line):
                continue
            where = enclosing_function(lines, i)
            if where not in ENGINE_ENTRIES:
                yield f"{rel(root, path)}:{i + 1}: engine run from {where or 'unknown scope'} (only {sorted(ENGINE_ENTRIES)})"
    # render() runs the engine: only processBlock and the idle apply in readEditorState call it.
    path = root / "adapters/juce/BesselProcessor.cpp"
    if path.exists():
        lines = path.read_text(errors="replace").splitlines()
        for i, line in enumerate(lines):
            if is_comment(line) or "BesselProcessor::render(" in line or not RENDER_CALL.search(line):
                continue
            where = enclosing_function(lines, i)
            if where not in RENDER_CALLERS:
                yield f"{rel(root, path)}:{i + 1}: render (the engine) called from {where} (only {sorted(RENDER_CALLERS)})"


PITCH_DEFINITION = re.compile(r"std::optional<PitchReading>\s+detectPitch\s*\(")
PITCH_READERS = {"BesselProcessor::readTuner"}


def rule_pitch_analysis_off_audio_thread(root):
    """detectPitch allocates: only the tuner's reader-thread function calls it (modules use RealtimePitchTracker)."""
    for path in sources(root, "include", "src", "adapters"):
        name = rel(root, path)
        lines = path.read_text(errors="replace").splitlines()
        for i, line in enumerate(lines):
            if is_comment(line) or not re.search(r"\bdetectPitch\b", line) or PITCH_DEFINITION.search(line):
                continue
            where = enclosing_function(lines, i)
            if where not in PITCH_READERS:
                yield f"{name}:{i + 1}: detectPitch called from {where or 'unknown scope'}"


MIDI_LITERAL = re.compile(r'"[^"\n]*(midi:\*|:cc:)[^"\n]*"')
MIDI_ID_OWNER = {"src/control/control_runtime.cpp"}


def rule_midi_source_ids(root):
    """MIDI CC source IDs come from midiCcSourceId / midiCcKey, never hand-written strings."""
    for path in sources(root, "include", "src", "adapters"):
        name = rel(root, path)
        if name in MIDI_ID_OWNER:
            continue
        for n, line in code_lines(path):
            if MIDI_LITERAL.search(line):
                yield f"{name}:{n}: hand-written MIDI source ID (use midiCcSourceId)"


RETIRED_TYPES = {"three_band": {"include/bessel/domain/control_document.hpp", "src/persistence/parameter_migration.cpp"}}


def rule_retired_types(root):
    """eq.three_band exists only as a migration source."""
    for token, allowed in RETIRED_TYPES.items():
        for path in sources(root, "include", "src", "adapters", "tools"):
            name = rel(root, path)
            if name in allowed:
                continue
            for n, line in code_lines(path):
                if token in line:
                    yield f"{name}:{n}: retired type {token} referenced outside migration"


WRAPPED = re.compile(r"^(\s*)std::(?:unique_ptr<(?:\w+::)*(?:Processor|Effect)>|array<std::unique_ptr<(?:\w+::)*(?:Processor|Effect)>\s*,[^>]*>)\s+\w+\s*(?:\{\s*\}|=\s*nullptr)?\s*;")
CLASS_START = re.compile(r"^(\s*)(class|struct)\s+\w+[^;]*$")
DERIVED = re.compile(r":\s*(public|protected|private)\b")


def rule_wrappers_forward_tempo(root):
    """A class that owns another Processor must forward Processor::setTempo to it."""
    for path in sources(root, "src", "include"):
        lines = path.read_text(errors="replace").splitlines()
        for i, line in enumerate(lines):
            m = WRAPPED.match(line)
            if not m:
                continue
            depth = len(m.group(1))
            forwarded = False
            found_class = False
            for j in range(i, -1, -1):  # walk outwards through enclosing classes
                c = CLASS_START.match(lines[j])
                if not c or len(c.group(1)) >= depth:
                    continue
                depth = len(c.group(1))
                if not DERIVED.search(" ".join(lines[j:j + 2])):
                    continue  # a plain holder (ModuleDefinition, a nested struct): look further out
                found_class = True
                indent = c.group(1)
                end = next((k for k in range(j + 1, len(lines)) if lines[k].startswith(indent + "};")), len(lines))
                if any("setTempo" in l and not is_comment(l) and "->setTempo" in "".join(lines[k] for k in range(n, min(n + 3, end)))
                       for n, l in enumerate(lines[j:end], j)):
                    forwarded = True
                    break
                depth = len(indent)
            if found_class and not forwarded:
                yield f"{rel(root, path)}:{i + 1}: owns a Processor but does not forward setTempo to it"


FROZEN = "tests/fixtures/frozen.sha256"


def fixture_files(root):
    base = root / "tests/fixtures"
    frozen_dirs = [p for p in base.glob("v[0-9]*") if p.is_dir()] + [base / "parameter-definitions"]
    for d in sorted(p for p in frozen_dirs if p.is_dir()):
        yield from (p for p in sorted(d.rglob("*")) if p.is_file() and not p.name.startswith("."))


def parse_frozen(text):
    listed = {}
    for line in text.splitlines():
        if line.strip():
            digest, name = line.split(None, 1)
            listed[name.strip()] = digest
    return listed


def committed_frozen(root):
    """The manifest as committed (HEAD), or None outside git / before it was first committed."""
    try:
        top = subprocess.run(["git", "-C", str(root), "rev-parse", "--show-toplevel"], capture_output=True, text=True)
        if top.returncode != 0 or Path(top.stdout.strip()).resolve() != root.resolve():
            return None  # not this repository's own root (e.g. a self-test tree)
        out = subprocess.run(["git", "-C", str(root), "show", f"HEAD:{FROZEN}"], capture_output=True, text=True)
    except OSError:
        return None
    return parse_frozen(out.stdout) if out.returncode == 0 else None


def read_frozen(root):
    listed = {}
    path = root / FROZEN
    if path.exists():
        for line in path.read_text().splitlines():
            if line.strip():
                digest, name = line.split(None, 1)
                listed[name.strip()] = digest
    return listed


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def rule_frozen_fixtures(root):
    """Old-schema fixtures and pinned parameter definitions are never regenerated: they match frozen.sha256."""
    listed = read_frozen(root)
    present = {rel(root, p): p for p in fixture_files(root)}
    for name, digest in listed.items():
        if name not in present:
            yield f"{name}: frozen fixture removed"
        elif sha256(present[name]) != digest:
            yield f"{name}: frozen fixture changed (old fixtures must not be regenerated)"
    for name in present:
        if name not in listed:
            yield f"{name}: fixture not in {FROZEN} (review it, then --record-new)"
    # Editing the manifest to re-freeze a changed fixture is the same as regenerating it.
    for name, digest in (committed_frozen(root) or {}).items():
        if listed.get(name) != digest:
            yield f"{name}: committed entry in {FROZEN} was removed or changed"


INSTRUCTION_DOCS = ["AGENTS.md", "docs/development-rules.md", "docs/validation/acceptance-matrix.md",
                    "docs/validation/automation-boundaries.md"]
INSTRUCTION_GLOBS = [".agents/**/*.md", "docs/validation/*-entrypoints.md", "tests/host/*.md"]
PATH_PREFIXES = ("include/", "src/", "adapters/", "tests/", "tools/", "docs/", "cmake/", ".agents/", "third_party/")
BACKTICK = re.compile(r"`([^`\n]+)`")
TEST_NAME = re.compile(r"^[a-z][a-z0-9]*(?:_[a-z0-9]+){3,}$")


def instruction_docs(root):
    seen = set()
    for name in INSTRUCTION_DOCS:
        if (root / name).exists():
            seen.add(root / name)
    for pattern in INSTRUCTION_GLOBS:
        seen.update(p for p in root.glob(pattern) if p.is_file())
    return sorted(seen)


def searchable_text(root):
    chunks = []
    for path in sources(root, "tests", "src", "include", "adapters", "tools"):
        chunks.append(path.read_text(errors="replace"))
    for path in (root / "tests").rglob("*.py") if (root / "tests").exists() else []:
        chunks.append(path.read_text(errors="replace"))
    for name in ("CMakeLists.txt", "adapters/juce/CMakeLists.txt"):
        if (root / name).exists():
            chunks.append((root / name).read_text(errors="replace"))
    return "\n".join(chunks)


def rule_doc_references(root):
    """Paths and test names cited in agent-facing docs exist, so a rule can say 'guarded by X' and be believed."""
    corpus = None
    for doc in instruction_docs(root):
        for n, line in enumerate(doc.read_text(errors="replace").splitlines(), 1):
            for token in BACKTICK.findall(line):
                token = token.strip()
                if token.startswith(PATH_PREFIXES) and " " not in token:
                    path = token.split(":")[0].rstrip("/")
                    if any(ch in path for ch in "*<>{}…") or path.endswith(".") or not path.isascii():  # placeholders
                        continue
                    if not (root / path).exists():
                        yield f"{rel(root, doc)}:{n}: cites missing path {path}"
                elif TEST_NAME.match(token):
                    corpus = corpus if corpus is not None else searchable_text(root)
                    if token not in corpus:
                        yield f"{rel(root, doc)}:{n}: cites unknown test or identifier {token}"


def rule_root_instructions_size(root):
    """AGENTS.md stays short: what a check can catch belongs in the check."""
    path = root / "AGENTS.md"
    if path.exists() and path.stat().st_size > ROOT_INSTRUCTIONS_LIMIT:
        yield f"AGENTS.md: {path.stat().st_size} bytes > {ROOT_INSTRUCTIONS_LIMIT}"


RULES = [rule_core_without_juce, rule_objcxx_symbols_hidden, rule_flat_menus, rule_single_engine_entry, rule_pitch_analysis_off_audio_thread,
         rule_midi_source_ids, rule_retired_types, rule_wrappers_forward_tempo, rule_frozen_fixtures,
         rule_doc_references, rule_root_instructions_size]


def check(root):
    failures = []
    for rule in RULES:
        failures += [f"[{rule.__name__[5:]}] {message}" for message in rule(root)]
    return failures


# --------------------------------------------------------------------------- self-test
CLEAN_PROCESSOR = (
    "void BesselProcessor::processBlock(Buffer &b, Midi &m) {\n    render(b, false);\n}\n"
    "void BesselProcessor::render(Buffer &b, bool idle) {\n    x.engine->process(b);\n}\n"
    "EditorState BesselProcessor::readEditorState() const {\n    const_cast<BesselProcessor *>(this)->render(x.idleBuffer, true);\n}\n"
    "std::optional<int> BesselProcessor::readTuner() const {\n    return detectPitch(recent, rate);\n}\n"
    "void BesselProcessor::menu() {\n    menu.addSectionHeader(\"Add\");\n}\n")
CLEAN = {
    "src/engine/x.cpp": "#include <vector>\nvoid f() {}\n",
    "adapters/juce/BesselProcessor.cpp": None,  # CLEAN_PROCESSOR
    "adapters/juce/CMakeLists.txt": "set_target_properties(t PROPERTIES OBJCXX_VISIBILITY_PRESET hidden)\n",
    "src/engine/pitch.cpp": "std::optional<PitchReading> detectPitch(std::span<const float> s, double r) {}\n",
    "src/control/control_runtime.cpp": 'std::string id() { return "midi:*:" + c + ":cc:" + n; }\n',
    "src/persistence/parameter_migration.cpp": '{"eq.three_band", 1},\n',
    "src/engine/bypass.cpp": (
        "class Bypass final : public Processor {\n  public:\n"
        "    void setTempo(double b) noexcept override { inner_->setTempo(b); }\n\n  private:\n"
        "    std::unique_ptr<Processor> inner_;\n};\n"),
    "tests/fixtures/v1-state/a.preset": "frozen bytes",
    "tests/unit/t.cpp": "BESSEL_TEST(some_guarded_rule_case, \"g\") {}\n",
    "docs/development-rules.md": "See `tests/unit/t.cpp` and `some_guarded_rule_case`.\n",
    "AGENTS.md": "short\n",
}
SEEDED = {  # rule: [(file, text), ...]; each seed alone must make that rule (and only it) fail
    "core_without_juce": [("src/engine/x.cpp", "#include <juce_core/juce_core.h>\n"),
                          ("src/engine/y.cpp", "auto s = juce::String();\n")],
    "objcxx_symbols_hidden": [("adapters/juce/CMakeLists.txt", "juce_add_plugin(x)\n")],
    "flat_menus": [("adapters/juce/BesselEditor.cpp", "void BesselEditor::m() {\n    menu.addSubMenu(\"Replace\", sub);\n}\n"),
                   ("adapters/juce/Other.cpp", "void Other::m() {\n    item.setSubMenu(sub);\n}\n")],
    "single_engine_entry": [("adapters/juce/StandaloneBridge.cpp", "void StandaloneBridge::tick() {\n    engine_->process(block);\n}\n"),
                            ("adapters/juce/Pump.cpp", "void Pump::tick() {\n    x.engine.get()->process(block);\n}\n"),
                            ("adapters/juce/BesselProcessor.cpp", CLEAN_PROCESSOR + "void BesselProcessor::timerCallback() {\n    render(x.idleBuffer, true);\n}\n")],
    "pitch_analysis_off_audio_thread": [("src/modules/effects/harm.cpp", "void Harm::render() {\n    auto p = detectPitch(in, rate);\n}\n"),
                                        ("src/engine/pitch.cpp", "std::optional<PitchReading> detectPitch(std::span<const float> s, double r) {}\n"
                                         "void RealtimePitchTracker::analyse() noexcept {\n    auto p = detectPitch (ring_, rate_);\n}\n")],
    "midi_source_ids": [("adapters/juce/Map.cpp", 'auto id = std::string("midi:*:1:cc:7");\n')],
    "retired_types": [("adapters/juce/Menu.cpp", 'add("eq.three_band");\n')],
    "wrappers_forward_tempo": [("src/modules/cab/w.cpp", "class Wrap final : public Effect {\n  private:\n    std::unique_ptr<Processor> controls_;\n};\n"),
                               ("src/modules/cab/v.cpp", "class Wrap final\n    : public Effect {\n    // setTempo: later\n  private:\n    std::unique_ptr<Processor> inner_{};\n};\n")],
    "frozen_fixtures": [("tests/fixtures/v1-state/a.preset", "regenerated bytes"),
                        ("tests/fixtures/v1-state/new.preset", "unlisted bytes")],
    "doc_references": [("docs/development-rules.md", "Guarded by `missing_guarded_rule_case`.\n"),
                       ("docs/development-rules.md", "See `tests/unit/gone.cpp`.\n")],
    "root_instructions_size": [("AGENTS.md", "x" * (ROOT_INSTRUCTIONS_LIMIT + 1))],
}


def build(root, files):
    for name, text in files.items():
        text = CLEAN_PROCESSOR if text is None else text
        p = root / name
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text)
    digest = sha256(root / "tests/fixtures/v1-state/a.preset")
    (root / FROZEN).write_text(f"{digest}  tests/fixtures/v1-state/a.preset\n")


def self_test():
    ok = True
    with tempfile.TemporaryDirectory() as tmp:
        clean = Path(tmp) / "clean"
        build(clean, CLEAN)
        failures = check(clean)
        if failures:
            ok = False
            print("self-test: clean tree reported violations:", *failures, sep="\n  ")
        for rule in RULES:
            key = rule.__name__[5:]
            for n, (name, text) in enumerate(SEEDED[key]):
                seeded = Path(tmp) / f"{key}-{n}"
                build(seeded, CLEAN)
                (seeded / name).parent.mkdir(parents=True, exist_ok=True)
                (seeded / name).write_text(text)
                found = check(seeded)
                hits = [f for f in found if f.startswith(f"[{key}]")]
                others = [f for f in found if not f.startswith(f"[{key}]")]
                if not hits or others:
                    ok = False
                    print(f"self-test: {key} seed {n}: hits={hits} other rules={others}")
                else:
                    print(f"self-test: {key} seed {n}: fires ({hits[0]})")
    print("self-test:", "passed" if ok else "FAILED")
    return ok


def record_new(root):
    listed = read_frozen(root)
    added = [rel(root, p) for p in fixture_files(root) if rel(root, p) not in listed]
    path = root / FROZEN
    if path.exists() and path.read_text() and not path.read_text().endswith("\n"):
        with path.open("a") as f:
            f.write("\n")
    with path.open("a") as f:
        for name in added:
            f.write(f"{sha256(root / name)}  {name}\n")
    print(f"recorded {len(added)} new fixture file(s)")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--root", type=Path, default=ROOT)
    parser.add_argument("--self-test", action="store_true")
    parser.add_argument("--record-new", action="store_true", help="append unlisted fixture files to frozen.sha256")
    args = parser.parse_args()
    if args.record_new:
        record_new(args.root.resolve())
        return 0
    if args.self_test and not self_test():
        return 1
    failures = check(args.root.resolve())
    for f in failures:
        print(f)
    print(f"repo rules: {len(RULES)} checked, {len(failures)} violation(s)")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())

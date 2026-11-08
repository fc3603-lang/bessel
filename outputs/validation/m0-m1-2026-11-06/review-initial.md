# Independent M0/M1 review — 2026-11-06

Status: **two reproducible P2 CLI findings remain at the reviewed snapshot**. No important defect found in the M1 graph/audio implementation after source review. This is a code/spec review plus focused independent repro, not an independent rerun of the complete validation suite.

## Findings

### P2 — A normal report rename failure overwrites the old audio despite command failure

Location: `tools/render/main.cpp:274–275` (also `Staged::commit`, line 145).

The audio destination is replaced before committing the report. An existing report with the macOS user immutable (`uchg`) flag is accepted by the regular-file check, and its sibling staging file can be written. Audio commit succeeds; report commit fails with `Operation not permitted`. The CLI returns 1, the report remains old, but the old audio is already lost. This requires no concurrent actor, injected crash, or filesystem race. It is an ordinary, stable destination permission/property failure.

Independent repro: `python3 /tmp/bessel-m0-m1-review-repro.py`, log `.superpowers/m0-m1/review-repro.log`. It creates only owned temporary paths, writes `old audio` / `old report`, applies `os.chflags(report, 2)`, renders a four-frame identity impulse, and always removes the flag in `finally`. Observed: render exit 1, `audio_preserved: False`, `report_preserved: True`. No user files or system settings are modified.

This is narrower than the acknowledged absence of crash-durable cross-file transactions: the existing limitation mentions crash/race, and the failure-protection tests cover staging errors, but deterministic destination commit failure is uncovered. Preserve the old destinations on ordinary commit errors (for example, a prepared backup/rollback strategy with explicit rollback failure handling), or explicitly narrow the public failure guarantee and make partial publication detectable. A regression must actually reach the second rename failure and assert both old destination bytes, rather than only failing during staging.

### P2 — Corrupt text is accepted and produces an invalid JSON report with exit 0

Location: `tools/render/main.cpp:93–97`, reached through the rig ID emitted at line 261. `tools/render/rig_io.cpp` accepts the rig ID without text-encoding validation.

`quote()` escapes JSON punctuation/control bytes but copies every byte >= 32 verbatim. A `.rig` with `rig ` followed by byte `0xff` is accepted and renders successfully; the report contains raw 0xff in `rigId`. It is not valid UTF-8 JSON, so normal report consumers cannot load a supposedly successful render. Filenames used in `inputPath` / `outputPath` can reach the same encoder on filesystems that allow arbitrary non-UTF-8 names.

Independent repro: same script/log. Observed `render` exit 0 and `json.loads(report.read_bytes())` raising `UnicodeDecodeError(... invalid start byte)` at the rig ID. Reject invalid UTF-8 before publication or use a documented valid JSON representation for non-Unicode path bytes. Verify malformed UTF-8 fails without touching old outputs, and valid multibyte IDs/paths still round-trip.

## Review scope and source binding

Read project `AGENTS.md`, `.agents/skills/bessel-development/SKILL.md`, both public headers, development-plan Global Constraints/M0/M1, relevant graph/process/identity/latency sections of the core contracts, current implementation, tests, tools, validation scripts, and worker reports. The complete new-source review package and binding manifest were provided because no Git metadata exists.

- Review package SHA-256: `cbfbf3cc58c69ea2f5308a795b9e402bfd12e9067c8ecb4d706efd176c17fb27`.
- Baseline SHA-256: `67b06b984681a31f75e64e96676c6f5ee090391d151ad227a4aeb4553b215690`.
- Repro binary `build/core-debug/bin/bessel_render` SHA-256: `e9db88b9167f5879d6f58f0e9be9aa3bfec26f484819e67ccf8f44ebb2fd66f4`.
- Checked all 34 manifest entries. Production sources match. Two test-only differences are the controller's announced aggregate-initializer warning cleanup in `tests/unit/process_test.cpp` and `tests/unit/smoke_test.cpp`; no behavior change was observed. Those current hashes are `7f942e69b7175a1732ca61b013cb287d33bd1b9ec159e05fa7a2698268f1abf1` and `0029a8ba99533fee27ce76921a5af207532cb944df2192beac681b0ea9e2f30f` respectively.

The controller reports four clean configuration suites; the worker reports show 25 core cases and 12 CLI cases. Those reports are supporting evidence, not tests performed by this reviewer. No complete suite was repeated. A future source change requires updating source binding and rerunning its affected checks.

## Spec compliance and quality assessment

- **Graph and ports:** stable IDs, duplicate identities, endpoint direction, explicit channel conversion, destination kind checks, audio-source-to-explicit-sidechain semantics, duplicate incoming edges, device endpoint bounds, and output conflicts are checked. Kahn traversal includes sidechain dependencies and rejects combined cycles. Layout metadata does not determine traversal.
- **Sound and history:** noncommuting Gain/Square references prove actual order, with separate expected numerical results. Split/Merge gains and polarity are explicit. Per-instance processor and alignment history are separately owned. Failed compile leaves the existing plan and state intact; nonconcurrent M1 loading is documented.
- **Latency:** cumulative algorithm latency drives merge and final-output alignment. Utility delay reports effect tail separately, so the 240-frame intended delay remains in addition to the 17-frame compensation. No host latency or asynchronous switch claim is made.
- **Process:** oversized calls segment into preallocated buffers; staging all channel inputs before writes supports exact alias permutations. Events split at original call offsets, equal offsets preserve order, descending/out-of-range/nonfinite events are counted, zero frames do not advance history. Missing input is silent. Internal nonfinite samples are sanitized before downstream routing and the CLI treats the counter as render failure.
- **Budgets:** invalid spec and user-controlled ring size checks precede factory invocation; graph buffers and alignment storage are included in the budget before allocation. Descriptor/port validity is checked. Arbitrary injected factories/processors remain trusted extension code, as documented; no generic third-party resource/realtime guarantee is inferred.
- **Realtime boundary within M1:** supplied process call paths contain no file/network calls, mutexes, container growth or object retirement. The C++ allocation/deallocation probe covers a segmented/event/latency call. It does not prove all allocator or system-call paths for future injected modules; M2 concurrency/deadline coverage is out of scope.
- **WAV/parser/CLI:** codec bounds use widened arithmetic and validate RIFF lengths, chunk padding, format/layout, sample limits and truncation. Numeric parsing rejects malformed/nonfinite arguments. Path collision checks include canonical/symlink/hardlink identities. Staging protects pre-commit failures, subject to Finding 1. Text-to-JSON encoding is the uncovered malformed-input case in Finding 2.
- **Test/evidence plumbing:** C++ runner rejects zero selected tests and its numeric comparison rejects nonfinite values. CTest presets use no-tests error; actual CMake targets are independent of JUCE/device initialization. `capture-run.py` retains command exit status and fails mismatches. `verify-core.py` compares start/end core/build/test source manifests and returns failure on drift. No Git history is invented. The manifest filter excludes prototype documents/scripts from core build drift checks; their frozen baseline/regression evidence should remain separately identified.
- **Maintainability:** small standard-library-only API and clear tool/core ownership suit the limited stage. M1 synchronous load is plainly separated from future M2 rather than disguising plan destruction as realtime safe. Tests exercise actual output, not only structural properties. The two CLI edge cases should be addressed before the broad failure-protection/valid-report claims are considered complete.

## Exclusions

No M2 queue/publication/retirement, Scene, real Amp/Cab, host, sound card, speakers, network, subjective sound quality, performance deadline, publishing, or commit work was performed or assessed as delivered. Temporary repro material is under `/tmp`; only this report and repro log were written in the review directory. Product source was not modified.

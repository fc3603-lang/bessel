# M4 Task 1 report — DONE

Scope: realtime Host Slot values and audio-only applied plan identity. This does not claim M4 completion.

## Implementation

- Added POD `HostValueEvent`, `HostValueOutcome`, `PreparedControl::applyHostValue`, trailing optional Host-value span on `RealtimeEngine::process`, `RealtimeOptions::maxHostEvents` (default 256, constructor bound 4096, zero disables), and POD `AudioAppliedSnapshot`/`audioApplied()`.
- Host values apply to the newly active controlled plan after graph commit/migration and before dirty parameter events are taken. Occupied valid mappings use declared normalization, smoothing, and existing Host priority; occupied invalid identities remember the value and increment revision without affecting DSP. Valid unoccupied slots are no-ops. Invalid slot/range/nonfinite/revision-exhausted input is rejected without mutation. Rejected/excess values increment invalidEvents. Empty/legacy plans reject all Host values. Zero/invalid/stopped blocks do not consume them.
- No binding/release, command sequence, transaction ticket/receipt, owned string mutation, new RT scratch allocation, or change to the non-RT control queue was introduced. Dirty effective events remain bounded by parameter count.
- `audioApplied()` reads audio-owned actual active ticket/request/generation/control revision plus plan latency/tail without allocating or locking. Its same-audio-thread-only contract and stop/finish lifetime are documented; non-RT callers must use `readApplied`/`readDawState`.

## Files and frozen source

Owned C++ files only: `include/bessel/engine/engine.hpp`, `include/bessel/engine/realtime_engine.hpp`, `include/bessel/control/control_runtime.hpp`, `src/engine/realtime_engine.cpp`, `src/control/control_runtime.cpp`, and new `tests/unit/host_control_test.cpp`. This report is the only other owned source artifact. Root-owned CMake and allocation operators were not edited. No Git operation or metadata access, device operation, network/install/publish action, or subagent was used.

Source stayed fixed during each build/test phase. All six C++ files were formatted with the prescribed Xcode clang-format before the green build. `owned-source-sha256.json` records final source hashes; `owned-source.patch` records differences against `.superpowers/m4/baseline-source` without Git. `verification-context.json` records platform/compiler/CMake and binary/CMakeCache/root CMake/allocation-operator hashes. The final source hash recheck and formatter check both exited 0. Original RED input hashes were not captured; the exact command/output/exit evidence is retained below. Root final configuration matrix remains separate.

## Test-first evidence

Tests were written before implementation. Only API declarations plus rejecting/empty linkable stubs were added to production for RED. The first RED run had 9 cases/8 expected failures (the exhaustion negative-only case initially passed a rejecting stub). A valid Host-value precondition was added to that case, and unused-result warnings were removed before the second RED build/run: **9 cases, 9 genuine failures**, exit 1, caused by absent value updates, unbound semantics, event counts, and actual applied identity. Implementation was then added. The first GREEN host_control run passed **9 cases, 0 failures**, exit 0, with no source edits afterward.

Covered behavior: sample-by-sample real Utility Gain 64-frame ramp from 1 to 2, discrete Bypass output and recovery, physical/manual/raw-event Host priority and takeover suspension, preserved lastSequence and receipts, unbound versus missing occupied identity memory, invalid range/NaN/infinity/slot, revision exhaustion unchanged, queued same-Rig commit adopting a different mapping in the same block, zero/invalid/stopped blocks, event cap/excess/disabled/constructor bounds, no-plan and legacy rejection, and exact active request/generation/revision/latency 17/tail 23 before and after a pending commit.

The test render helper wraps the entire actual `process` plus `audioApplied` call with the project AllocationProbe (real linked global allocation operators), `realtime::Scope`, and guard snapshot checks. All tested callbacks had zero allocations, deallocations, checked lock/file access, and plan destruction. PreparedControl-only edge tests exercise actual compile/activate/apply/publish/readback, without mocks.

## Verification

Independent Debug build: `build/m4-host-control`, desktop OFF. Full `ctest --test-dir build/m4-host-control --output-on-failure` exited 0: **18/18 tests passed**, including all 17 pre-existing registered tests and the new core_host_control group. This includes control, control_integration, state, transaction, lifecycle/stress, offline tools, and cross-process state restoration. Initial red build warnings were limited to two unused nodiscard results and removed before complete RED; the GREEN build log contains no warnings/errors.

The shell batch that displayed logs after full CTest exited 1 solely because `rg` found no warning/error matches; capture-run records the actual CTest exit as 0. No test failure was hidden.

Exact capture journal (full commands/logs/exit codes/log SHA256 also in `commands.jsonl` and `results.json`):

- `red-configure` — exit 0 (expected 0); command `cmake -S . -B build/m4-host-control -DCMAKE_BUILD_TYPE=Debug -DBESSEL_BUILD_DESKTOP=OFF`; log `red-configure-20261108T073510295330.log`; SHA256 `32fd0ce52756c0b4659d811293ef3613668fae3b07a35f556559c3c9c87fd535`.
- `red-build` — exit 0 (expected 0); command `cmake --build build/m4-host-control -j 4`; log `red-build-20261108T073511081783.log`; SHA256 `dd44da23d93cc4109ee3325e8367c99bb4331ed34849c35846001f5e972c139d`.
- `red-host-control` — exit 1 (expected 1); command `build/m4-host-control/bin/bessel_core_tests --group host_control`; log `red-host-control-20261108T073524885568.log`; SHA256 `82b1499836132018a124710149f8bd93c72029dfd28caf63284f89eb0c76c09a`.
- `red-build-complete` — exit 0 (expected 0); command `cmake --build build/m4-host-control -j 4`; log `red-build-complete-20261108T073541153584.log`; SHA256 `46bac90d7d105098f81d6ccd6347453bd9632ec1e56ec0410f3feeceaa42d913`.
- `red-host-control-complete` — exit 1 (expected 1); command `build/m4-host-control/bin/bessel_core_tests --group host_control`; log `red-host-control-complete-20261108T073542587290.log`; SHA256 `8f560e85bb7b87c965d158a9d9e1572c6a9866ed2ced5a1aca0a05971477f309`.
- `green-build` — exit 0 (expected 0); command `cmake --build build/m4-host-control -j 4`; log `green-build-20261108T073617939833.log`; SHA256 `bab319dd2f45f3d8658b87bb464a6036adf37ba839035e59d525f790559f6df4`.
- `green-host-control` — exit 0 (expected 0); command `build/m4-host-control/bin/bessel_core_tests --group host_control`; log `green-host-control-20261108T073625386646.log`; SHA256 `e9015029c0e2f7de6cc452b0016919f375536701b186bafc7bf23000f791f537`.
- `green-full-ctest` — exit 0 (expected 0); command `ctest --test-dir build/m4-host-control --output-on-failure`; log `green-full-ctest-20261108T073650846860.log`; SHA256 `bf6ea781b14361f2675e2b37d56e849c15d6b431609c26b16f598cd5122c461e`.
- `green-format-check` — exit 0 (expected 0); command `/Applications/Xcode.app/Contents/Developer/Toolchains/XcodeDefault.xctoolchain/usr/bin/clang-format --dry-run --Werror '--style={BasedOnStyle: LLVM, IndentWidth: 4, ColumnLimit: 100, SortIncludes: Never}' include/bessel/engine/engine.hpp include/bessel/engine/realtime_engine.hpp include/bessel/control/control_runtime.hpp src/engine/realtime_engine.cpp src/control/control_runtime.cpp tests/unit/host_control_test.cpp`; log `green-format-check-20261108T073739144172.log`; SHA256 `3cadabec897fd961a14ae0f164fbcc2d872da835fd7c259079ac6fab44594c72`.
- `green-owned-sha-check` — exit 0 (expected 0); command `python3 -c 'import hashlib,json,pathlib; m=json.loads(pathlib.Path("outputs/validation/m4-2026-11-08/host-control/owned-source-sha256.json").read_text()); assert all(hashlib.sha256(pathlib.Path(p).read_bytes()).hexdigest()==h for p,h in m.items()); print("All 6 owned source files match verified hashes")'`; log `green-owned-sha-check-20261108T073739248965.log`; SHA256 `baca12cc01e406a8b23ea59e050089b42b60a9a91fc1c3718aad5f870fb4972a`.

## Source SHA256

- `include/bessel/engine/engine.hpp`: `35f65bb4adaa96271b0a588f4ce72fbfb56eabc37f3e56b253b99dc049a89953`
- `include/bessel/engine/realtime_engine.hpp`: `be02edc3dcebc204b694a3f74c672dc6537bcdbcf6e97448032264329b2dc1a8`
- `include/bessel/control/control_runtime.hpp`: `74bd2b12e0c94b40d7dcbe0a258af78f28a7a54741e9712b5125176a4a9c51bc`
- `src/engine/realtime_engine.cpp`: `b7ac0ccdf0455bd0a727ae452baaa5a8af69ae5e35304e39a9d4093309d60df4`
- `src/control/control_runtime.cpp`: `0e69d08e86d2ee54bfee9c38d0a4b89db48b50d652cb91506322faab606c335d`
- `tests/unit/host_control_test.cpp`: `b5404faae67efba4423d5c3d18200cd7fd5f743a8d22364aab68ac26476e0828`

## Limits / handoff

Task status: DONE; files frozen for parent review/builds. No known implementation issue remains in Task 1. Only Debug was built here; sanitizer/Release/root matrix, JUCE callback integration, formats/DAWs/devices, audio deadline measurements, arbitrary private allocators/system-call interposition, and M4 acceptance remain outside this subtask's evidence. All output was offline with generated constant-one test buffers (128-frame, 48 kHz mono; zero/invalid variants as noted). `audioApplied` is intentionally not a thread-safe non-RT getter and must not be called after finishShutdownAfterAudioStopped.

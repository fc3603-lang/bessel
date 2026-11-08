# M4 Task 1 review

Specification compliance: **PASS** for the six owned source files at the hashes below.

Task quality: **PASS**. No actionable correctness, realtime-safety, or maintainability findings were identified in this task-scoped diff. No P0/P1/P2/P3 findings are raised. This is not approval of all M4 integration.

## Scope and source evidence

Reviewed the task brief, implementation report, exact baseline patch, and current implementations. Independently regenerated the unified patch from `.superpowers/m4/baseline-source` without Git: it matches `owned-source.patch` exactly. All six current owned SHA256 values match `owned-source-sha256.json`. Unchanged code was read only to resolve named risks: control mapping/priority, dirty event bounds, publication, plan lifetime, DSP statistics accumulation, and allocation instrumentation.

- API compatibility: `include/bessel/engine/engine.hpp:51`, `include/bessel/engine/realtime_engine.hpp:22`, `:76`, `:167`, and `include/bessel/control/control_runtime.hpp:19` provide the requested value/snapshot aggregates, outcomes, optional trailing span, and default budget. Existing ordinary three-argument/default calls remain valid. The diff adds no JUCE dependency.
- Block ordering and bounds: `src/engine/realtime_engine.cpp:670` returns before consuming values on zero/invalid/stopped blocks. Existing commands drain at `:690`; commit/migration/activation completes at `:732`; the Host loop at `:742` is bounded by immutable `maxHostEvents` and precedes `takeEvents` at `:747`. Constructor validation at `:107` rejects values over 4096; zero disables consumption while accounting for excess.
- Accounting: `src/engine/realtime_engine.cpp:737`, `:743`, `:750`, and `:773` accumulate no-plan, rejected, excess, and legacy Host errors without overwriting earlier counts. Unbound results are not counted. The focused unchanged read of `src/engine/core.cpp:229` confirms the DSP path increments the passed statistics rather than clearing them.
- Value semantics: `src/control/control_runtime.cpp:422` validates revision, compiled slot limit, finite input, and normalized range before mutation. Unoccupied slots return unbound; occupied stale mappings remember values and advance revision without acquiring a target. Initialization at `:1220` and migration at `:856` preserve the `parameter == none` invariant for invalid identities. Valid mappings use the existing normalization and `ControlSource::host` path. No sequence or receipt mutation was added.
- Priority/scratch: `src/control/control_runtime.cpp:216`, `:240`, `:309`, `:368`, and `:571` preserve Host ownership against stomp/manual/physical/raw parameter paths. Dirty flags coalesce updates by parameter; `takeEvents` at `:586` emits at most one event per catalog entry using storage allocated before callbacks. Controlled submission checks `parameterCount <= parameterCapacity` at `src/engine/realtime_engine.cpp:280`; added Host events need no new event scratch.
- Audio snapshot and lifetime: `src/engine/realtime_engine.cpp:799` reads only audio-owned actual active identity/revision and immutable plan metadata, returning zero without an active plan. It does not copy a shared pointer, allocate, lock, or destroy anything. The callback-only and shutdown lifetime contract is documented at `include/bessel/engine/realtime_engine.hpp:169`. Focused reads of retirement at `src/engine/realtime_engine.cpp:534` and shutdown at `:816` confirm current active plan data is retained until the externally joined shutdown boundary.
- Tests: `tests/unit/host_control_test.cpp:30` wraps actual process plus audioApplied calls with the allocation probe and realtime guard. The nine cases verify real Gain ramp samples/Bypass, Host priority, receipts/sequence preservation, stale/unbound slots, invalid values, exhausted revision, same-Rig remapping, ignored blocks, event limits/legacy plans, and actual identity/latency/tail. The tests exercise production control compilation and DSP rather than mocks.

## Verification performed in this review

Read the actual complete RED, GREEN, and CTest output: nine genuine RED failures, nine GREEN passes, and historical 18/18 CTest passes. Independently checked all ten archived log SHA256 values against `results.json`; all match. The retained test binary and CMake cache still match the worker's recorded hashes. Checked the allocation probe implementation to confirm the instrumentation wraps global allocation/deallocation operators rather than relying solely on declarations.

The current root-owned `CMakeLists.txt` and `tests/support/allocation_probe.cpp` hashes differ from the worker's recorded verification context. This is an evidence boundary, not a Task 1 defect: the archived 18/18 result describes the earlier root context and cannot certify the current integrated build. The parent owns those changes and the subsequent configuration matrix.

The source/patch/log integrity check completed with exit 0. No new functional doubt required an isolated runtime probe. As instructed, no test suite, sanitizer matrix, build, Git operation, device access, network, installation, publication, subagent, or product edit was performed during review. A focused source lookup initially named nonexistent `src/engine/runtime_plan.cpp` (exit 2); a narrow search found `RuntimePlan::process` in `src/engine/core.cpp`, and that function was then read successfully. This lookup was not a failed validation.

## Cannot verify / explicitly declined

- The historical RED source snapshot was not retained, so the reported exact pre-implementation source state cannot be independently reconstructed; the actual nine-failure log and its hash are retained.
- This review does not certify current root CMake/dependency/allocation-probe changes, Release/sanitizer behavior, the JUCE adapter, restored-first-block host behavior, DAW/device compatibility, timing deadlines, or arbitrary private allocator/system-call interception.
- Thread affinity of audioApplied is a documented caller contract, not enforced dynamically by the new getter. Correct use in future adapters requires their own integration review.
- Broad unchanged-code audits, redundant test runs, and whole-M4 approval are explicitly declined as outside this task. No missing item blocks the Task 1 source verdict.

## Frozen owned-source hashes

| File | SHA256 |
| --- | --- |
| include/bessel/engine/engine.hpp | 35f65bb4adaa96271b0a588f4ce72fbfb56eabc37f3e56b253b99dc049a89953 |
| include/bessel/engine/realtime_engine.hpp | be02edc3dcebc204b694a3f74c672dc6537bcdbcf6e97448032264329b2dc1a8 |
| include/bessel/control/control_runtime.hpp | 74bd2b12e0c94b40d7dcbe0a258af78f28a7a54741e9712b5125176a4a9c51bc |
| src/engine/realtime_engine.cpp | b7ac0ccdf0455bd0a727ae452baaa5a8af69ae5e35304e39a9d4093309d60df4 |
| src/control/control_runtime.cpp | 0e69d08e86d2ee54bfee9c38d0a4b89db48b50d652cb91506322faab606c335d |
| tests/unit/host_control_test.cpp | b5404faae67efba4423d5c3d18200cd7fd5f743a8d22364aab68ac26476e0828 |

Final read-file hash map and integrity evidence are stored in `outputs/validation/m4-2026-11-08/review-host-control/`.

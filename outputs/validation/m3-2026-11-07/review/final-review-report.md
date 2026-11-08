# M3 independent whole-change review

Current review verdict: **approved for the implemented M3 scope; both P2 findings independently rechecked as resolved**. No open review finding remains. Root-owned post-fix matrix and final documentation determine overall M3 completion. The initial findings and failing evidence below are retained as history.

Reviewed the actual baseline-to-current build-input diff, the M3 implementation plan, core contracts §3.1/6/7, project AGENTS and bessel-development evidence requirements. The repository has no Git metadata; no Git history, commit identity, worktree, device/DAW, network, installation, publication or subagent action was invented or performed. Production files were read only. The review probes and evidence are confined to `outputs/validation/m3-2026-11-07/review/`.

## P2 — Allow an invalid retained Host Slot address alongside its new valid owner

Location in the initially reviewed source: `src/control/control_runtime.cpp:1161-1164`, with the reachable runtime path at `:481-490`.

The compiler treats every occupied address as a conflicting owner, including `targetValid=false` slots. The runtime correctly treats an invalid slot as retaining identity without owning a parameter, so `bindHost` allows another free slot to bind that parameter. These rules disagree. Delete `g`, apply the same-Rig edit, re-add `g` with another same-Rig edit, then bind free slot 2 to `g/gain`. Original slot 1 remains occupied and invalid; new slot 2 is occupied and valid. The command applies, the snapshot publishes, and DAW encode/decode succeeds, but compiling that saved state for restoration fails with `control.invalid: duplicate Host Slot or occupied target`. Ordinary preset compilation of the saved configuration is affected too. A supported public control operation has produced a state that cannot reopen.

Reconcile compile-time ownership with the runtime: duplicate slot indices must remain invalid, and two actual valid owners must still reject, while retained invalid aliases must not conflict with the one valid resolved owner. Preserve the invalid slot's identity/value and sticky invalidity across reload.

Independent reproducer: `review/invalid-host-rebind-probe.cpp`. It constructs every frame through production compilation, migration, `apply`, `publish`, `snapshot`, `makeDawState`, and the codec; no contradictory runtime frame is fabricated. Exact build/run argv, exits and log digests are in `review/commands.jsonl` / `review/results.json`.

```
new slot bind applied=1
slot=1 occupied=1 targetValid=0 address=g/gain
slot=2 occupied=1 targetValid=1 address=g/gain
DAW encode=1
restoration compile=0
control.invalid: duplicate Host Slot or occupied target
```

The independent build exited 0 without diagnostics; the repro exited 1 as expected for the defect. Logs: `invalid-host-rebind-build-20261108T010642869817.log` and `invalid-host-rebind-20261108T010653391174.log`.

## P2 — Give state tests exclusive ownership of their temporary directories

Location in the initially reviewed source: `tests/integration/state_codec_test.cpp:128-130` and `:224-226`, with unconditional cleanup also at `:156` and `:244`.

The two new filesystem tests choose fixed global temporary directories, recursively remove them before establishing ownership, and remove them again afterward. Preexisting content is deleted; simultaneous test configurations can also erase each other's files. This violates the project's cleanup ownership rule and can make verification destructive or intermittent. Allocate an exclusive unique directory per test and clean only a directory successfully created by that test. Keep the deliberate `atomicSave` foreign-temporary collision inside that owned directory.

Independent probe: `review/temp-ownership-probe.py`. Each selected existing test runs with a distinct review-owned `TMPDIR`, seeded with a sentinel at the fixed path. This isolates the proof from any real global temporary data. Both test processes report **1 case / 0 failures** and exit 0, but both preexisting sentinels disappear; the outer ownership probe exits **1**. `review/temp-ownership-result.json` records exact argv, TMPDIR, test exits, sentinel paths, log hashes and the tested binary hash. The root retained a red evidence copy before fix verification. No broad test group was rerun for this finding.

## Review coverage and remaining assessment

- Read all 27 changed build-input files in the supplied diff, including the complete production control, engine, service and persistence implementations, relevant public types, gain/bypass dispatch, new unit/integration/stress/process tests, CMake wiring, state probe and verification runner. Also read the test dispatch and evidence-capture entry points and unchanged CMake presets. `review/final-reviewed-source.json` records 30 initially read build-input hashes. Reconstructing every diff hunk against the actual `.superpowers/m3/baseline-source` files reproduced the review-start hashes for all 27 changed files; this is not a fabricated commit comparison.
- Engine/service lifetime: accepted graph/control entries own their data; task reservations and preparation guards cover abandonment and allocation failures; queued/active controls remain alive until audio terminal acknowledgement; snapshot copying and retirement collection serialize under the non-RT mutex. Transition maps carry exact-source generation checks and do not dereference a retired previous program during late-command matching.
- Transactions/coherence: all receipt allocation completes before consuming terminal entries; generation and revision are published with the prepared metadata; the three-buffer reader/writer ownership avoids unsynchronized plain-field copying. The whole-macro fanout is validated before target/knob changes. Old-generation queued controls are drained before activation migration; explicit compatibility gates later redirection. These are static findings, not a new exhaustive scheduler proof.
- Control/persistence semantics: same-Rig activation copies the latest audio-owned values, bindings, sources, Stomps and compatible macro positions; replacement and DAW restore remain explicit policies. Host priority and sticky invalidity are otherwise consistent. Schema-1 physical-bound bypass/Stomp overlap is explicitly rejected. Restored physical sources reconnect through their policy; macro readback retains position/hasValue independently of targets. Codec count/byte/string/expansion budgets, UTF-8/enums/version checks, tuple identities, directional ranges, checksums, caller-owned originals and same-directory temp/replace error paths were read.
- Audio paths use preallocated state/events and bounded loops; parameter dispatch and gain ramps are consistent with the declared utility-only scope. The run-time allocation and guard tests are useful for their measured paths and do not prove arbitrary platform callbacks or private allocation paths safe.
- Root's archived pre-fix `before-temp-ownership/verification.json` records exit 0 across Debug/Release/ASan+UBSan/TSan with `sourceDrift=[]`. This reviewer inspected that summary and selected logs but did not rerun the broad matrix. The two independent failures above show why that earlier green run alone does not close the new findings. Any changed sources require root-owned affected verification before acceptance.

## Declined-to-judge / explicit limits

- Actual DAW, audio device, GUI, host automation scheduling, audible quality, seamless switching, DSP history restoration, worst-case callback deadlines/dropouts and peak memory: outside implemented/authorized M3 scope; no corresponding execution was performed.
- Full schema migration, future module/sound/quality versions, unsupported originals and old work-in-progress schema-1 byte compatibility: implementation deliberately rejects unsupported versions; no released migration guarantee was assumed.
- Adversarial whole-API fuzzing, arbitrary custom module behavior and every possible OOM allocation point: static bounds and existing selected tests are not exhaustive proofs. Existing M1/M2 code beyond touched integration paths was not independently re-audited wholesale.
- Crash/fsync durability, Windows rename semantics and concurrent external writers: atomicSave explicitly promises same-directory temp+replace only.
- `lastSequence` alone as an application receipt after restore: it is a saved maximum while accepted-post ordering is engine-local. A fresh engine may accept sequence 1 after restoring a larger saved watermark. The documented generation/revision and collected receipt determine application; clients using the watermark should resume above it. No additional blocker is claimed for this explicit API boundary.
- Final user-facing documentation and the post-fix four-configuration matrix remain root-owned. This report's initial readiness is **not ready to close M3 until both findings are fixed and checked**; otherwise the production implementation is consistent with the reviewed limited M3 contract.

## Scoped fix recheck — temporary directory ownership

The second finding is **resolved**. Independently reran the unchanged original `temp-ownership-probe.py` against the fixed Debug binary. Both selected tests exit 0, both preexisting sentinels remain, and the outer probe now exits 0. Exact command and complete output are recorded in `fixed-temp-ownership-20261108T010922080997.log` and the review command journal. The root-preserved `red-temp-ownership-result.json` retains the original failing evidence; current `temp-ownership-result.json` records the passing result. The probe's behavior was not weakened.

Reviewed the test's exclusive `create_directory` retry, ownership assigned only after successful creation, RAII cleanup on normal/exception paths, duplicate collision checks confined to the owned directory, and added assertion-unwind regression. Worker threads now join before assertions are evaluated in the parent thread. This reviewer ran only the original two selected tests through the sentinel probe; the implementer's new cleanup test and full state group are not claimed as independently rerun.

Reviewed test source SHA-256: `3df567d2edb019be5d30da8c85ecec245a1d7afaea55dc668939bbbc6d1c4cf9`. Tested Debug binary SHA-256: `a17f504c3bc18ef4e78ee15c95ff1c9556ff30b4447a7783b7d98475c30c51f4`. The Host Slot finding and root post-fix verification are still pending at this checkpoint.

## Scoped fix recheck — retained invalid Host Slot aliases

The first finding is **resolved**. Read the current compiler ownership check and both added unit regressions. An occupied slot owns a target only when `targetValid` is true and its address resolves in the current catalog. Duplicate slot indices still reject unconditionally; two valid occupied mappings to the same resolved target still reject. Multiple invalid historical aliases can coexist with one valid owner, retaining their identities and remaining unable to change the target. The added tests cover repeated delete/re-add history with two invalid aliases, a third valid owner, restored old-slot/new-slot value updates, duplicate valid owners, duplicate slot IDs and unresolved addresses normalized to invalid.

Independently rebuilt and replayed the **unchanged original** `invalid-host-rebind-probe.cpp` against current production sources, using a separate `invalid-host-rebind-fixed-probe` output so the original red binary is preserved. Build and repro both exit **0**, with no compiler diagnostics. The same two slots still publish and encode successfully; restoration now reports `restoration compile=1`. Exact commands, source/probe/binary identities and log digests are retained in the review journal and `final-reviewed-source.json`. Logs: `fixed-invalid-host-rebind-build-20261108T071630209852.log` and `fixed-invalid-host-rebind-20261108T071641157781.log`.

Reviewed runtime SHA-256: `13960fec87632889cec422567df0eb9ca1f211a7e5d901f40eabf01db419a47b`. Reviewed control-test SHA-256: `72d514dc1b32e47607a48e05881a7940fe432f2beea4a602e7792811ce200935`. Fixed probe binary SHA-256: `d204d681398470be9fd82373c15b9afcc5040b2e375c9d95231a9ba825d34d0e`. The complete 30-file reviewed manifest has no current drift at this recheck. Only the original isolated probe was independently rerun; the worker's 37-case control run and root's four-configuration regression remain separately owned evidence.

**Final review readiness:** approved within the stated M3 scope, with no further review-requested code changes. The two concrete failures are closed by source inspection and independent unchanged-probe reruns. This signoff does not replace the root's post-fix matrix, final integration regression or explicitly declined host/device/deadline checks.

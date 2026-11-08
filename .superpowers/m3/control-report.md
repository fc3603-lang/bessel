# M3 control runtime task report

Implementation and scoped verification complete; sources frozen for root integration/review. This is the implementer's report, not independent review. No Git, network, device or host operations were performed. Owned source files only: `include/bessel/control/control_runtime.hpp`, `src/control/control_runtime.cpp`, `tests/unit/control_test.cpp`. Report and task validation/build artifacts were also written. Root owns shared headers, engine/DSP integration, full matrix and independent review.

## Public surface

`compileControl(preset, catalog, limits={}, mode=replaceRig, optionalRestore={}, adoptHostBindings=false)` returns `ControlCompileResult{control, diagnostics}`. `makeBuiltinCatalog` supplies utility.gain gain `[-16,16]`, unit `linear`, schema 1, 64-frame smoothing and bypass `[0,1]`, unit `boolean`, discrete/no smoothing. `normalizeParameter`/`denormalizeParameter` are validated linear conversions; discrete physical inputs must be integral, normalized discrete outputs round to a valid endpoint.

`PreparedControl` has NRT `prepareTransition(previous) -> vector<Diagnostic>`, `snapshot() -> optional<ControlFrame>`, immutable `preset()`, `catalog() -> span<const ParameterSpec>`, `loadMode()`, `parameterCount()`; audio `activate(generation, previous)`, `beginBlock()`, `validateCommand`, `apply`, `acceptsPreviousGeneration(command, oldGeneration)`, `takeEvents(offset)`, `applyParameter(input, output)`, `publish`, and audio-only generation/revision/lastSequence getters. Constructor rejects null Impl; destructor enters the existing forbidden-destruction instrumentation. The old program is dereferenced only through activation; redirect compatibility is precomputed and remains valid after old program retirement.

Root checks generation/sequence and owns command payloads until receipts. Runtime validates immutable command addresses/kinds/ranges, then checks dynamic ownership before whole-command application. One accepted fanout/Scene command increments revision once. `takeEvents` returns at most parameterCount events. `applyParameter` routes raw manual changes through ownership, preserves sample offset, uses descriptor smoothing, and clears that target's dirty bit so the event is not replayed next block. beginBlock is intentionally a no-op: dirty state survives until consumed.

## State and ownership

Every Scene and macro leaf is compiled in advance; duplicate expanded continuous owners reject. Base and per-Scene configuration, effective targets, sources/positions, binding anchors/states, stable host slots and temporary Stomps have preallocated audio storage. Physical pickup handles reverse crossing/equality, initial anchor equality, offline/reconnect; hold requires real movement; immediate uses remembered position. Manual waiting edits change the correct configuration/anchor; acquired ownership, including disconnected acquired sources, requires explicit release. Base edits preserve pickup reachability of every dependent Scene. Host occupation rejects manual controls and wins while automation is idle; Scene changes never rebind it. Missing host targets retain the exact address and normalized slot value.

Same-Rig preparation checks rig identity and semantic parameter/binding compatibility without reading mutable audio values. Activation migrates latest audio-applied compatible parameter/configuration/Scene/source/ownership/Stomp/host state. New targets use draft values in the latest Scene and engage their bindings; removed targets reject stale manual commands. Replaced physical mappings cannot accept old-generation source commands. Changed compatible-target bindings require a new compatible preparation; removing any potentially active Scene is conservatively rejected. Replacement starts from saved/default configuration, retaining newest occupied old host mappings by default; explicit adoption uses candidate mappings. DAW restore takes its saved targets/configuration/host values and marks physical devices disconnected so reconnection uses takeover policy.

Three preallocated POD snapshots use atomic writer claims and counted reader pins. Audio tries at most three buffers, never waits and never mutates pinned/published storage. Non-RT readers retry at most eight times, validate publication after pinning, and release pins with RAII even if allocating the serializable frame throws. Saturation can keep the latest published frame stale; it cannot mix generation/revision/document/value fields. snapshot returns null when no publication exists or bounded retries fail. Root must pin the program lifetime around snapshot. Snapshot's document contains latest manual/base/Scene/host configuration; root pairs committed.controls with it for DAW encoding.

## Limits and explicit scope

Defaults: 64 parameters, 8 Scenes, 128 host slots, 128 expanded bindings, 128 sources/macros, 64 Stomps; aggregate metadata estimate budget 4 MiB. Engineering maxima: 512 parameters, 32 Scenes, 256 host slots, 512 expanded bindings/sources/macros/Stomps. Macro leaves and Stomp targets separately fit maxBindings. IDs/command strings are at most 255 bytes, no embedded NUL; graph node/connection/module/asset metadata is bounded and included in the budget estimate. All audio loops operate on these immutable bounded vectors and existing fixed-size host address arrays.

Supported module sound/parameter schema is 1; quality is standard. Catalog-to-actual-DSP descriptor validation belongs to root integration. Commands use normalized physical/macro/host positions; manual/raw events use physical parameter units. Stomps only target discrete bypass and temporary flags are absent from configuration but present in the DAW frame.

Current schema 1 does not store the hidden underlying target/source of a physical-controlled parameter covered by Stomp. At root's explicit ruling, compiler rejects any Scene physical/macro-expanded target overlapping a Stomp bypass action, with a clear diagnostic, rather than restoring it inaccurately. Direct manual/macro configuration edits under Stomp remain representable. Distinct Stomps cannot claim the same target. This is an explicit supported-configuration limit, not real host/device evidence.

## Actual red/green evidence

All paths below are relative to `outputs/validation/m3-2026-11-07/`; all shell commands ran from the repository root. Build directories are task-local `build/m3-control` and sanitizer subdirectories. Initial standalone checks used `c++ -std=c++20 -Wall -Wextra -Wpedantic -pthread -Iinclude -Itests tests/test_main.cpp tests/unit/control_test.cpp src/control/control_runtime.cpp src/engine/realtime_guard.cpp -o build/m3-control/control-tests`. Later CMake executables link the project's actual global allocation/deallocation probes; only those final runs establish no-allocation evidence.

- `build/m3-control/control-tests --group control` against linkable rejecting stubs: exit 1, 12 cases/12 real behavior failures. `control-initial-red/test.log`, `exit-code.txt`. Early test-authoring attempts with an unchecked empty catalog and a zsh read-only variable were corrected before this retained valid red run.
- Same standalone command after first implementation: exit 0, 12/12. `control-initial-green/build.log`, `test.log`, `exit-code.txt`.
- Added edge cases, rebuilt standalone with `-fsanitize=address,undefined -fno-omit-frame-pointer`, ran `build/m3-control/control-tests-asan --group control`: exit 134. `control-edge-red/test.log` contains two numerical failures (discarded preset host map leaked into sound, new target binding not engaged), then ASan use-after-free in old macro metadata after retirement. Each fix was replayed individually in `control-edge-green/retire.log`, `discard-host.log`, `new-binding.log`; exit 0 each.
- `cmake -S . -B build/m3-control -DCMAKE_BUILD_TYPE=Debug`; `cmake --build build/m3-control -j 4`; `build/m3-control/bin/bessel_core_tests --group control`: exit 0, 17/17. `control-edge-green/configure.log`, `build.log`, `test.log`, `exit-code.txt`. Intermediate persistence initializer warnings were reported to their owner and resolved there.
- Added ownership cases: same Debug build/test commands, exit 1, 20 cases/3 failures (first equality pickup, offline acquired manual ownership, new owner migration). `control-ownership-red`. Fixed/replayed same commands, exit 0, 20/20: `control-ownership-green`.
- Added cross-Scene base reachability/initial hold/source redirect cases: same Debug commands, exit 1, 22 cases/2 failures: `control-invariants-red/test.log`. After first fixes, exit 1 with remaining stale physical retarget failure: `control-invariants-red/redirect-test.log`. Fixed/replayed, exit 0, 22/22: `control-invariants-green`.
- Added schema-1 Stomp/physical overlap case: `build/m3-control/bin/bessel_core_tests --case control_stomp_and_physical_bypass_overlap_rejected_before_audio`, exit 1: `control-stomp-overlap-red`. After prepare-time rejection, full `--group control`, exit 0, 24/24: `control-stomp-overlap-green`.

Final frozen-source checks:

```
cmake --build build/m3-control -j 4
build/m3-control/bin/bessel_core_tests --group control
# exit 0, 24 cases, 0 failures; control-stomp-overlap-green/{build,test}.log

cmake -S . -B build/m3-control/asan -DCMAKE_BUILD_TYPE=Debug -DBESSEL_SANITIZER=address
cmake --build build/m3-control/asan -j 3
build/m3-control/asan/bin/bessel_core_tests --group control
# build exit 0, test exit 0, 24 cases, 0 failures; control-asan-green/

cmake -S . -B build/m3-control/tsan -DCMAKE_BUILD_TYPE=Debug -DBESSEL_SANITIZER=thread
cmake --build build/m3-control/tsan -j 3
build/m3-control/tsan/bin/bessel_core_tests --group control
# build exit 0, test exit 0, 24 cases, 0 failures; control-tsan-green/
```

Sanitizer tests cover concurrent reader/audio publication for 10000 actual two-target macro updates with equal-value coherence assertions, allocation failure with successful subsequent snapshots, activation/migration/publication/raw-event allocation guards, plus all listed ownership/transition cases. Final project-linked probes observed zero audio allocations/deallocations for exercised paths. There were no sanitizer diagnostics on final scoped runs. Source SHA-256 identities: `control-source-sha256.txt`.

The full CTest matrix and actual engine/DSP output/cross-process rendering were deliberately not claimed here: root asked to keep this worker scoped while service/integration stubs were being replaced and will run the final frozen shared-tree matrix. The initial standalone probe counters alone do not establish allocation safety. No timing deadline, real DAW automation, physical device or maximum-capacity throughput guarantee is claimed.

## Scoped independent-review corrections (2026-11-08)

Read `.superpowers/m3/control-review-report.md`, verified its three findings
against source, then added actual failing behavior regressions before fixes.
Applied the receiving-code-review workflow; no shared header/persistence files
were edited by this worker. Root appended `HostSlot::targetValid{true}` to the
shared domain and the persistence worker owns its codec representation.

- C1: macro-bound ControlBinding still retains its ignored direct-target address.
  Both optional address strings now undergo the same 255-byte/no-NUL validation
  and metadata accounting before the preset is copied. Empty ignored addresses
  remain valid. Regression rejects the reviewer's 8 MiB ignored node ID with a
  1 MiB budget, rejects an oversized ignored parameter ID, and accepts empty
  ignored fields.
- C2: same-Rig explicit host-map adoption now resets previously host-owned but
  newly unowned targets from the migrated current configuration, then re-engages
  any active physical binding under its takeover policy. Regressions verify
  removing a slot, retargeting its index to another parameter, and resuming an
  immediate physical binding without a stale host-suspended state.
- C3: HostPod now stores targetValid. Compilation combines the saved flag with
  current address presence; explicit bind sets true. Missing/incompatible
  migrations set false, and a false slot is never re-resolved by address alone.
  Snapshot preserves the flag. Regressions cover changed parameter semantics,
  a later compatible edit, complete restoration, host-value updates while
  invalid, explicit release/rebind, deleted target reappearance, and explicit
  adoption of a valid mapping. Invalid slot identity/value remain occupied and
  visible while audio remains on its configured target.

Public contract notes were added in `include/bessel/control/README.md`. Audio
methods remain bounded and use existing preallocated state; no ownership strings
are copied on audio. Source is frozen again after these changes.

Exact local verification, from repository root:

```
cmake --build build/m3-control -j 4
build/m3-control/bin/bessel_core_tests --group control
```

Before implementation: build exit 0, test exit 1, **29 cases / 5 failures**;
`outputs/validation/m3-2026-11-07/control-review-fixes-red/{build,test}.log` and
`exit-code.txt`. C1 was fixed and its individual test replayed with exit 0;
then C2's two individual cases replayed with exit 0; finally C3 was fixed and the
whole control group replayed: build exit 0, test exit 0, **29 cases / 0 failures**.
Logs: `control-review-fixes-green/c1-{build,test}.log`, `c2-build.log`,
`c2-adopt.log`, `c2-physical.log`, `c3-build.log`, `test.log`, and associated
exit-code text files.

The original independent reviewer reproductions were also rebuilt unchanged:

```
c++ -std=c++20 -Wall -Wextra -Wpedantic -pthread -Iinclude \
  outputs/validation/m3-2026-11-07/review-control/repros.cpp \
  src/control/control_runtime.cpp src/engine/realtime_guard.cpp \
  -o build/m3-control-review/repros
build/m3-control-review/repros metadata
build/m3-control-review/repros adopt
build/m3-control-review/repros invalid-host
build/m3-control-review/repros invalid-host-restore
```

Build and all four repro invocations exit **0**. Observed outputs: oversized
ignored metadata is rejected; same-Rig adopted map has zero slots and gain 2 /
Scene source; semantically invalid slot remains at gain 2 after another edit;
restoration keeps saved gain 2. The original failing logs remain unchanged in
`review-control/`. New outputs, commands, exit codes and hashes are in
`control-review-fixes-green/repro-build.log`, `{metadata,adopt,invalid-host,invalid-host-restore}.log`,
`repro-commands-results.json`, and `source-sha256.txt`.

Root explicitly owns the full final matrix. The earlier 24-case ASan/TSan runs
apply to the preceding source version; this correction pass did not rerun them
and does not claim sanitizer verification for the corrected version. The fresh
29-case Debug group includes the real project allocation probes and concurrent
10000-update coherent snapshot test. Persistence codec roundtrip and actual
engine integration of targetValid are assigned to their respective owners.

### Revision exhaustion follow-up

Root identified that a valid restored `controlRevision == UINT64_MAX` could wrap
on the next command/raw edit or same-Rig migration. Added two failure-first
regressions and kept an additional intermediate red proving the migration branch.
`apply` and `applyParameter` now reject before any state/event/output mutation at
that limit; same-Rig activation saturates revision while advancing generation.
The serialized maximum remains accepted, preserving its sound. README documents
the explicit exhausted-control behavior.

Commands were again `cmake --build build/m3-control -j 4` and
`build/m3-control/bin/bessel_core_tests --group control`. Initial run: **exit 1,
31 cases / 2 failures**, logs `control-revision-red/{build,test}.log`. After
command guards: **exit 1, 31 cases / 1 migration failure**, logs
`control-revision-red/guards-build.log`, `migration-test.log`,
`migration-exit-code.txt`. After saturating migration: **build exit 0, test exit
0, 31 cases / 0 failures**, logs `control-revision-green/{build,test}.log`,
`exit-code.txt`. Those two tests assert command/Scene rejection, unchanged
sequence/configuration/effective target and dirty events, untouched raw output,
and generation advancement with saturated revision. Final correction-pass
hashes are in `control-revision-green/source-sha256.txt`; earlier source hashes
are retained for the evidence they originally identify. No full matrix or
sanitizer rerun was added in this scoped follow-up; root owns final verification.

## Macro knob readback completion (2026-11-08)

Root identified the existing platform §11.1 requirement for explicit DAW macro
positions, which cannot be inferred uniquely from expanded parameter outputs.
Root appended `MacroReadback{id, position, hasValue}` and `ControlState::macros`;
this worker changed only the control-owned implementation/tests/README/report.
The persistence worker owns the corresponding codec field.

Implemented a preallocated MacroPod vector in audio state and each of its three
snapshot buffers. Metadata accounting includes all four arrays, numeric
migration indices, and compiled Scene source-to-macro routes. Snapshot publication
copies POD entries into claimed buffers, and non-RT readback emits every known
macro. Direct macro commands retain existing batch-manual semantics and update
position only after every leaf passes ownership validation and the complete
fanout applies. Physical input updates active Scene macro-route readback even
when pickup/host ownership suppresses target changes; Scene engagement initializes
readback from a connected source's remembered position. An unseen source does
not fabricate a known initial macro position.

prepareTransition now retains numeric old macro indices only when the stable ID
and existing semantic leaf/mapping compatibility check match. Activation copies
the latest audio-owned macro state through that table; it does not reference old
metadata after activation. New/incompatible macros remain unset; replacement
resets knob state to unset; DAW restoration restores saved position/hasValue.
Missing saved macro entries default to unset. Unknown/duplicate IDs and
nonfinite/out-of-[0,1] values reject, including invalid positions with hasValue
false. Parameter ownership and fanout behavior are otherwise unchanged.

Added four behavioral cases covering initial/readback/restore, failed fanout
preserving the old knob/value/revision, late same-Rig migration with reordered
macro definitions and old-program retirement, replacement/incompatible reset,
physical Scene engagement/host suspension, and invalid/omitted restored entries.
The existing 10000-update concurrent snapshot test now also compares macro
position and hasValue with the two effective parameter targets; the same-Rig
macro migration test additionally uses the actual project allocation probe
around audio activation/publication and observes zero allocations/deallocations.

Exact commands from repository root:

```
cmake --build build/m3-control -j 4
build/m3-control/bin/bessel_core_tests --group control
```

Before implementation: build exit 0, test **exit 1**, **35 cases / 4 failures**;
`outputs/validation/m3-2026-11-07/control-macro-state-red/{build,test}.log` and
`exit-code.txt`. After implementation, and again after extending the existing
coherence/allocation assertions: build **exit 0**, test **exit 0**, **35 cases /
0 failures**; `control-macro-state-green/{build,test}.log`, `exit-code.txt`.
Final build log contains no warnings or errors. Reviewed the new POD copy,
state resizing, immutable routes, prepared numeric migration, success-only
position update, pinned snapshot copying, bounded restoration validation and
budget additions. Corrected-source identities are in
`control-macro-state-green/source-sha256.txt`.

All control files are frozen after this completion pass. No broad review or
full/sanitizer matrix was run here; root owns integration, codec verification,
final branch review and the final frozen-tree matrix. Earlier sanitizer evidence
remains tied to its recorded earlier source versions and is not presented as a
new result for MacroReadback.

## Coordinator addendum — final-review Host Slot alias correction

The control implementer froze its correction and sent verified results before its
report-writing turn hit the usage limit. The coordinator inspected the source and
retained logs rather than treating that interrupted turn as a completion claim.
The host duplicate-address check now conflicts only for occupied, valid targets
that resolve in the actual catalog. Every duplicate slot index still rejects.
Invalid historical mappings keep their exact identities and values and own no
parameter; multiple such mappings may coexist with one new valid owner.

Two additional control tests exercise repeated deletion/reappearance with two
invalid historical slots plus a third valid owner, snapshot restoration and
independent updates, valid-valid duplicate rejection, duplicate slot-index
rejection, and missing true-flag address normalization. The task-local commands
remain `cmake --build build/m3-control -j 4` and
`build/m3-control/bin/bessel_core_tests --group control`.
`control-host-rebind-red/test.log` records 37 cases / 2 real restoration failures;
`control-host-rebind-green/test.log` records 37 cases / 0 failures and build exit0.
The original independent codec reproducer was also rebuilt by the implementer
against the corrected control archive: `control-host-rebind-green/probe.log`
shows bind applied, old slot invalid, new slot valid, DAW encode success and
restoration compile success, exit0. Independent reviewer recheck and root's new
frozen four-configuration matrix are recorded separately; this addendum does not
substitute for either. No production files outside control were changed for it.

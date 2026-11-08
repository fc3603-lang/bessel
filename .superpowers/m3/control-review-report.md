# M3 control scoped independent review

Verdict: changes requested. The reviewed control runtime substantially implements the scoped ownership, Scene/macro, migration and snapshot contracts, but two supported-API defects and one semantic-compatibility defect remain. No production files were edited. Root engine integration, final matrix, DSP output, DAW/device behavior and persistence implementation were not broadly reviewed.

Reviewed inputs: control-brief.md, control-report.md, all three new files in control-review.patch, shared control/parameter domain headers, core-contracts §3.1/6/7, platform §9/11, project AGENTS.md, bessel-development skill and acceptance rows V04/V05/V06/V09. The patch exactly reconstructs the current header, implementation and unit test; their SHA-256 values match the implementer's frozen-source record. Git was not invoked, as instructed. Evidence manifest: `outputs/validation/m3-2026-11-07/review-control/source-and-environment.json`.

## Findings

### C1 — [P2] Validate retained macro-binding target metadata before accepting the budget

Location: `src/control/control_runtime.cpp:544`, `:553–554`, `:575–578`.

A macro-bound ControlBinding bypasses `leaf(b.target)`, so both target address strings are omitted from string validation and metadata accounting. The entire original ControlDocument, including these ignored strings, is subsequently copied into `preset` and every snapshot document. A valid macro binding containing an 8 MiB `target.address.instanceId` is accepted with `maxMetadataBytes = 1 MiB`; the returned preset retains all 8 MiB. This defeats both the stated 255-byte identifier limit and the aggregate metadata bound, and can force large allocations in preparation and non-RT saving. The same shape uses the standard built-in catalog; it does not depend on unsupported DSP descriptors.

Validate/account every retained field even when not used for execution, or canonicalize the unused target before retaining it. Regression should assert rejection or bounded canonicalized storage for a macro binding with oversized ignored address fields.

Repro: `build/m3-control-review/repros metadata`, exit **1** against the expected rejection. `metadata.log`: `budget=1048576 ignored_address_bytes=8388608 compile_accepted=1`, `retained_address_bytes=8388608`.

### C2 — [P2] Reconcile migrated targets when explicitly adopting a same-Rig host map

Location: `src/control/control_runtime.cpp:421–435`, `:447–459`.

`compileControl(..., sameRigEdit, ..., adoptHostBindings=true)` is accepted, but activation copies the old ParameterPod wholesale, including its host target/source. Adoption keeps the candidate's host map; only replaceRig resets targets to their current configuration. If the candidate has no occupied slot, the final loop merely refreshes the copied target. A same-Rig edit thus produces an empty host map while reporting source `host` and sounding the old host value. With Scene gain 2 and old host gain 8, the result is still gain 8/source host, even though no host owns it. The interface and RigService declaration do not restrict adoption to replacement.

Either reject adoption for sameRigEdit with an explicit diagnostic, if intentionally unsupported, or recompute the affected target and binding ownership from the newly adopted map and latest Scene/base state. Regression should cover removal and retargeting of an occupied slot during adoption.

Repro: `build/m3-control-review/repros adopt`, exit **1**. `adopt.log`: `host_slots=0 gain=8 source=3 expected_gain=2 expected_source=1`.

### C3 — [P2] Preserve the semantic invalidity of a retained host slot

Location: `src/control/control_runtime.cpp:437–441`, `:585`, `:453–455`; representation: `HostPod`/domain `HostSlot`.

On a semantic parameter change the first migration correctly keeps the slot occupied with `parameter = none`, preserving its address/value while leaving the new target at its saved value. The next migration resolves it against the immediately previous catalog, whose semantics already match the new parameter, and silently reactivates the invalid slot. A DAW restore is another route: HostSlot stores only the address/value/occupied flag, so compilation resolves an invalid slot by address and activation overwrites the saved effective target. The old binding's semantic identity/invalidity is lost. This can resume old automation against a changed parameter without explicit adoption.

Both reproductions use a schema-1 custom catalog whose unit changes at the same stable address; compileControl and prepareTransition accept that configuration. The default utility.gain descriptors are fixed, but root confirmed that direct submitControlled with a custom ModuleRegistry can supply a matching changed actual DSP descriptor. The defect therefore cannot be excluded merely by current built-in defaults. This review independently reproduced it at the public control-runtime boundary; it did not exercise the root integration route.

Root's proposed minimal correction is an appended `HostSlot::targetValid{true}`, preserved through snapshots and the codec. This is sufficient for the chosen contract: invalid mappings remain invalid until explicit release/rebind, adoption, or restoration of a valid mapping; an address reappearing does not alone reactivate them. Compilation must honor false even if the address exists, missing/incompatible targets must snapshot false, and migration must retain it. An old semantic fingerprint is a broader alternative only needed if automatic compatible recovery is intended; it is unnecessary for this explicit-invalidity rule. Undo must explicitly restore the original valid mapping. This is a design assessment, not verification of a fix.

Repros, each exit **1**:

- `build/m3-control-review/repros invalid-host`: `after_semantic_change=2 after_unrelated_transition=8 expected=2 retained_slots=1`.
- `build/m3-control-review/repros invalid-host-restore`: `saved_gain=2 restored_gain=8 expected=2`.

## Reviewed boundaries without additional findings

- Audio state is mutable only through the audio methods; prepareTransition reads immutable metadata/vector extents and prepares numeric compatibility maps. Latest old parameter, Scene, source, binding, Stomp and host values are read at activation rather than during preparation. Redirect maps retain numeric compatibility and do not dereference retired old metadata. Caller must keep the previous program alive through activation and the current program alive through snapshot; these are external lifetime preconditions, not provided by a reader pin.
- The triple buffer establishes a valid happens-before chain under the documented single audio writer: writer claims a non-current buffer with an acquire RMW; reader pins use acquire RMW and release decrement; writer publishes completed POD copies with release stores; readers recheck publication after pinning. A pinned buffer cannot be writer-claimed. A delayed reader that observes a stale index either pins a completed buffer and passes the current-publication recheck, or retries. RAII releases the pin if ControlFrame allocation throws. Attempts are bounded and audio skips publication if no buffer is free. This supports coherence, not a maximum freshness guarantee or a claim that all standard-library atomics are lock-free on every future platform.
- Existing equality/reverse crossing, waiting-anchor reset, hold movement, disconnect/reconnect, acquired manual exclusion and explicit suspension paths are consistent with their stated policy. Scene switches reset temporary Stomps and use precompiled mappings. Host occupation suppresses manual/direct macro writes and physical bindings; scenes preserve host identities.
- Macro commands validate every final leaf's dynamic manual eligibility before mutating any leaf. Scene validity is prepared across all scenes; no graph compilation or allocation occurs on scene selection. Existing actual conflict/invalid-command tests exercise rejection without partial fanout.
- The explicit schema-1 Stomp limitation is correctly implemented at compile time: each Stomp bypass target is checked against **all expanded physical-binding leaves across every Scene**, including macro bindings. Duplicate Stomp owners reject. Direct macro/manual configuration edits under Stomp remain permitted and represented by base/Scene configuration. The diagnostic identifies the schema limitation. This ruling is acceptable within the parent's stated supported-configuration restriction.
- Audio loops run over bounded, preallocated containers; apply/applyParameter/activate/takeEvents/publish do not resize them or copy owning strings. The retained metadata hole in C1 affects the asserted whole-object memory bound; it is not evidence of an audio-thread allocation. No deadline or maximum-capacity throughput claim is made.

## Validation and evidence

Read the retained initial/edge/ownership/invariant/Stomp red logs, including actual numerical failures and the old macro-metadata ASan use-after-free. Read the final `control-asan-green/test.log` and `control-tsan-green/test.log` (each 24 cases, 0 failures; recorded exit code 0), the unit test's project-linked allocation probes, and source hashes. Those reported passing groups were **not rerun**. Their evidence is applicable to the reviewed frozen files, while the four independent edge repros above remain failing.

The isolated review build used Apple clang 17.0.0, arm64 Darwin 25.2.0, C++20 with warnings enabled:

```sh
c++ -std=c++20 -Wall -Wextra -Wpedantic -pthread -Iinclude outputs/validation/m3-2026-11-07/review-control/repros.cpp src/control/control_runtime.cpp src/engine/realtime_guard.cpp -o build/m3-control-review/repros
```

Build exit 0, log `review-control/build.log`. Each specific repro is in `review-control/repros.cpp`; exact invocations, outputs and exit codes are retained in `review-control/commands-results.json` plus individual logs. The harness exits 1 when the asserted contract is violated, and 0 if corrected; no production changes were made to induce these failures. This standalone harness does not claim allocation-probe or sanitizer coverage.

Scope not verified here: root engine queueing/generation checks, retirement integration, actual audio rendering, cross-process state codecs, final Debug/Release/sanitizer matrix, host automation, physical devices, deadline performance, or complete maximum-budget allocator measurement. Root owns the final matrix and integration verdict. No network, devices, Git operations or subagents were used.

## Scoped correction recheck — 2026-11-08

**Recheck verdict: clean for C1, C2, C3 and the additional controlRevision exhaustion fix.** This supersedes the initial changes-requested verdict for these findings only. No additional correction is requested in the reviewed fix scope. Root's subsequent macro-value state work is explicitly excluded and requires its later review/validation; this is not a whole-branch approval.

Read `.superpowers/m3/control-fix-review.patch`, appended implementer report, the new five-failure red evidence, revision two-failure red/intermediate migration-only red evidence, and the final 31-case green log. Checked the shared targetValid declaration and its explicit inclusion in the codec's HostSlot fields; full codec correctness remains the persistence reviewer's responsibility. Rechecked the changed production paths against the original failures:

- C1 now validates and budgets both optional retained target-address strings for macro bindings, including 255-byte/no-NUL limits while permitting empty ignored addresses. Original 8 MiB/1 MiB repro rejects before preset copying.
- C2 now detects an orphaned host source or host-suspended binding after same-Rig adoption, restores the latest migrated Scene/base configuration, and re-engages the physical takeover policy. New regression coverage includes slot removal, retargeting, and immediate physical resumption; the original repro reads gain 2/Scene with zero occupied slots.
- C3 now persists targetValid, resolves only previously valid mappings during migration, makes missing/incompatible targets invalid, honors false during compilation/restore, and emits the flag in snapshots. Explicit bind sets true. Retained invalid host values can change without driving a target. Original migration and restoration repros retain gain 2; new regressions cover address reappearance and explicit adoption/rebinding.
- At UINT64_MAX, apply and applyParameter reject before touching state, sequence, dirty bits or output. Same-Rig activation uses a saturating increment while the generation changes; the new rejection behavior is documented. Every command dispatch branch passes through the guard, avoiding partial Scene/macro actions. The two targeted tests verify preserved sound/configuration, untouched raw-event output and saturated migration.

Independent fresh executions (all exit **0**):

```sh
c++ -std=c++20 -Wall -Wextra -Wpedantic -pthread -Iinclude outputs/validation/m3-2026-11-07/review-control/repros.cpp src/control/control_runtime.cpp src/engine/realtime_guard.cpp -o build/m3-control-review/recheck-repros
build/m3-control-review/recheck-repros metadata
build/m3-control-review/recheck-repros adopt
build/m3-control-review/recheck-repros invalid-host
build/m3-control-review/recheck-repros invalid-host-restore
build/m3-control/bin/bessel_core_tests --case control_revision_exhaustion_rejects_commands_without_mutation
build/m3-control/bin/bessel_core_tests --case control_revision_exhaustion_rejects_raw_events_and_saturates_migration
```

The four original repro assertions/source were unchanged. Original failing evidence remains retained. Recheck commands, stdout/stderr and exits are in `review-control/recheck-commands-results.json`, with separate `recheck-*.log` files. Each selected revision test reports 1 case/0 failures. No full group, broad engine inspection, sanitizer run or production edit was performed in this recheck.

Reviewed fix identities:

| File | SHA-256 |
| --- | --- |
| src/control/control_runtime.cpp | abd9334bb8693c9bc77ac4211010603c18aef731ddd24a9a6ab919228db53a74 |
| tests/unit/control_test.cpp | ebb0958ee9705ab3cc60011b9c16548b4f3f4de0a37b993c47591ba54d031d1c |
| include/bessel/control/README.md | 75b936611d90c3beb5726ce56b6a466d1e693c7fc5f9f1cbfbfcb5c4e01d3388 |
| .superpowers/m3/control-fix-review.patch | 170e982e69221980ff16461901c07efcb8f707e8430666b1e2d59360d06b885d |
| review-control/repros.cpp | 717894bf3824505d4e9fe1c98c2df3dfe0641427abd4b73c019bc46e8546f9f0 |

The source/test/README identities match `control-revision-green/source-sha256.txt`. Root had independently appended new macro-state domain fields by the recheck's final manifest capture, so the current domain-header hash differs from that green record; the manifest preserves both identities. Only the HostSlot targetValid field and the four fixes above were assessed. `review-control/recheck-source-manifest.json` records the current header, reviewed fix files and independent binary hash. Later macro implementation, final matrix and branch approval remain root-owned.

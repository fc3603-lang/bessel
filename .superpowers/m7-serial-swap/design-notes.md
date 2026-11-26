# Native graph continuation audit — 2026-11-11

Read-only audit of product sources; only this requested scratch note was written. No build, test, GUI, network or device operation. These are implementation proposals, not new user decisions or validation claims.

## Recommended narrow result

Support dragging an occupied AMP onto occupied CAB (and the reverse) to exchange their visible positions **and their actual serial graph roles**, preserving every instance ID and all other nodes. Retain Gain before both, the optional mono→stereo converter after both, and the fixed Host Slot001→`g.gain`. No empty-slot move/add, arbitrary ports, parallel graph or new DSP in this slice. Both existing asset modules are single `in`/`out`, so this can remain a straight noncrossing chain and does not need to port the entire browser router first.

Offer a keyboard/context-menu equivalent of the same swap command. Include one bounded undo/redo transaction for this edit (not a new general history framework): before/after snapshots must use the same command/application semantics. UI selection follows the moved instance ID. A drag preview is not success; commit/readback must name the source/target order and applied generation.

## Other viable candidates

| Candidate | Value and cost |
|---|---|
| Occupied AMP↔CAB serial swap — recommended | Directly implements an approved interaction and real audio order. No new algorithm or host parameter identity. Must make every native rebuild path order-aware; this is the main risk. |
| Empty-slot Utility Gain insertion on an explicitly chosen existing edge | Real DSP already exists, but needs generic node selection/parameter addressing, unique IDs,32-slot occupancy, geometric wire path selection, and native bank policy beyond current canonical graph. Too broad for the next small UI slice. `copyNode` alone does not connect anything. |
| Application edit/undo facade for current asset add/remove | Honest real topology/audio changes while retaining canonical order; useful history precursor. It is less direct progress toward the approved occupied drag interaction. Later general graph commands still need geometry and per-node state. |

## Existing reusable contracts and exact gaps

- `include/bessel/domain/rig_document.hpp:12–37`: `NodeSpec.instanceId`, presentation-only `layoutSlot`, explicit `Connection` with port names/kind. `layoutSlot` is already serialized by the v1 codec, but generic validation allows negative values and does not enforce the native32-cell occupancy model. Do not turn its visual position into DSP ordering.
- `include/bessel/persistence/state_codec.hpp:38–43`, implementations at `src/persistence/state_codec.cpp:646–779`: `moveNode` only changes `layoutSlot`; `copyNode` creates a fresh ID and copies values/assets without edges or Host Slots; `deleteNode` removes incident edges and control/resource references while preserving orphan Host Slot identity. None is an insert/connect/occupied-swap transaction.
- `tests/unit/graph_test.cpp`, `graph_noncommuting_order_and_layout`: the engine already proves different explicit edge orders produce different samples, while `layoutSlot` and vector order do not. `tests/integration/state_codec_test.cpp`, `state_identity_import_undo`: existing identity helper coverage. `controlled_deleted_target_keeps_invalid_host_identity_and_undo_adopts_valid_mapping` in `tests/integration/control_integration_test.cpp` proves sticky invalid Host target behavior; never globally re-adopt maps to simplify this edit.
- `RigService::beginPreset(preset, profile, revision, sameRigEdit, ..., adopt=false)` at `src/application/rig_service.cpp:120`: validates/compiles on its existing worker and checks the applied generation for same-Rig edits. `readRequest`, `readDraft`, and `RealtimeEngine::readDawState/readApplied` provide receipts and consistent state. Keep current strictly increasing edit revision.
- Desktop `Impl::startEditorJob` at `BesselProcessor.cpp:542`, lifecycle cancellation at306, `preflight` at622, `publish` at639 are reusable for background edit ownership. `BesselProcessor::loadPreset` at1316 is prepared-only, preflights synchronously, clears the native bank binding and picker layout ownership; do **not** call it directly from a drag handler.
- Desktop `EditorState` has only fixed file/Gain metadata, not graph/order/positions or an edit source token. The editor currently positions module IDs at fixed193/439/685 centers. It needs an immutable native order/readback field; drag must capture a source token and instance IDs, not screen coordinates as identity.
- Native fixed-order rebuild sites that must change together: `serialGraph:73`; `inspectSerial:95` (ignores layoutSlot but requires fixed edges); `nativeLayout:148`; picker-owned bus adaptation in `prepareToPlay:752`; asset replacement `requestEditorAssets:1120`; bank recall reconstruction:1273. `captureSound:418` and `nativeCurrent` depend on these predicates. Missing any site silently resets/rejects a swapped chain later.
- `adapters/juce/HostState.hpp:12` fixes128 host values. Preserve parameter count/IDs, occupied flag, sticky targetValid flag, address, and latest host values. Swapping IDs in asset/control records would move ownership to the wrong module; transform graph endpoint roles only.
- Browser `planSwap` in `docs/prototypes/bessel-playground.html:107` swaps the two nodes' slots and applies a bijective ID permutation to edge endpoints. Other nodes do not shift. It validates role compatibility and route geometry, rolling back the whole transaction on failure. This is design/reference behavior, not production audio code.

## Proposed interfaces (names can be settled by implementer)

Pure value helper in `include/bessel/application/serial_chain.hpp` + `src/application/serial_chain.cpp`:

```cpp
enum class SerialAssetOrder { ampThenCab, cabThenAmp };
CodecResult<RigPreset> swapSerialAssets(const RigPreset&);
```

It supports only the explicitly recognized current native chain with both assets present, constructs a copied candidate by swapping the AMP/CAB serial roles, and leaves IDs, Gain, modules/version manifests, assets, controls and unrelated nodes unchanged. It rejects missing assets, ambiguous/multiple/sidechain ports, unsupported graph shapes and malformed presets. No JUCE/desktop `BusLayout` dependency may leak into the core application header. The desktop's richer serial inspection can own layout/bus adaptation, while sharing the pure edge-order helper or checker.

Processor proposal (non-RT, same single owned editor worker):

```cpp
struct NativeEditToken { /* opaque source rig/generation + edit epoch */ };
// EditorState carries applied/configured SerialAssetOrder and NativeEditToken.
bool requestEditorSwapAssets(NativeEditToken expected);
```

Capture the immutable source token at drag start/menu opening, not drop. Request true means accepted work, not applied. Background candidate prep must verify source generation/rig/epoch before publication; host restore or newer explicit load owns the final state. Do not reset current host values from an old captured preset merely to swap order. Preserve the bank position as an edited sound, analogous to normal asset edits; do not let old completion rebind a newer host sound. Undo/redo must enter this same pipeline and remain stale-safe.

## Order/persistence invariants

1. The audible order is read from actual connections, never a slot integer or the `nodes` vector. The UI must display that same order after configured or applied readback.
2. `amp`/`cab` identities, types, resource hashes/paths, manifest identity and Host0 Gain2 remain attached to the same instances; all128 host values and existing mapping semantics remain intact.
3. Replacing a NAM or IR file while both nodes exist preserves the swapped order. Prepare/release/layout adaptation, ordinary save, native bank save/recall, HostState encode/decode/new instance restore must retain it.
4. Explicitly choose and record absent-node policy. A single remaining asset cannot encode relative two-node order through edges alone. A reasonable small rule is adding a newly absent asset after the existing one; do not silently claim to restore a deleted node's former position. If retaining that position/order across removal is required, persist enough presentation metadata and define migration from current all-zero `layoutSlot` legacy native graphs. No new schema is needed merely to preserve the actual two-node connections.
5. Keep native bank restriction narrow: recognize exactly the two valid serial asset permutations, same fixed Gain map and other current control restrictions. Do not loosen `nativeLayout` to arbitrary graphs or adopt foreign Host maps. Old NAM→Cab presets remain valid without migration.
6. Failure, cancellation, stale source token, bad model, changed sample rate, graph budget or layout mismatch retains the previous applied audio/order and returns a concrete diagnostic. No partial visual success or incomplete undo stack entry.

## Three justified layers / task ownership

1. **Value graph command:** application helper + focused tests (e.g. new `tests/unit/serial_chain_test.cpp`). RED real edge role transformation, reject boundaries, ID/resource/control equality, twice-swap roundtrip, codec layout/order persistence. Distinct independently reviewable kernel; no worker/UI dependency.
2. **Processor transaction and persistence:** `BesselProcessor.{hpp,cpp}`, `tests/desktop/editor_assets_test.cpp`, `editor_presets_test.cpp`, `editor_user_reference_test.cpp`. Introduce source-token guarded background edit and order-aware reconstruction at every site above. Validate OFF and prepared paths, latest-host-value wins, bank/HostState roundtrip, picker replacement and lifecycle/host restore races. No UI source changes owned here.
3. **Native occupied interaction:** `BesselEditor.{hpp,cpp}`, `tests/desktop/editor_test.cpp`. Bind the same ID-based command to AMP↔CAB drag and keyboard/context menu, retain source token through drag, preview separately from receipt, display actual order/selection. Use real CUA drag + keyboard after focused tests, then desktop/sanitizer/native formats. Leave empty-slot/pointer wire editing unimplemented and clearly unavailable.

## Audio acceptance

Reuse the authorized actual NAM/IR, existing `bessel_nam_generic_reference` (pristine NAM) and `bessel_cab_reference` (direct convolution), shared WAV I/O only. Extend `editor_user_reference_test.cpp` with both pipelines: source×Gain2→NAM→Cab and source×Gain2→Cab→NAM. Each real result must match its own independent reference at the existing1e-5 threshold; compare the actual first input block too. Keep exact input/sample rate/block/channels/model hashes and both expected outputs.

The existing128-frame silence prefix is correct for fresh prepare and protected offline recall. Do not blindly apply it to a live same-Rig edit: new plan priming/commit must be explicitly matched to the actual swap path, rather than discarding first input blocks to make tests pass. A separate fresh-processor restore from the swapped saved preset provides a clean persistence/order reference. If chosen real material produces nearly equal orders, report that limitation and use a predeclared discriminating offline input; do not adjust the error threshold after observing it.

Required observable checks: swapped actual edge sequence; Gain2 and Host0 identity unchanged; each order's independent reference; save/new process, Host restore, picker replacement and mono/stereo renegotiation do not revert; stale drag/job after newer host restore fails/preserves latest; late host Gain4 remains4; normal bad-resource rejection keeps previous order/audio; no new process-time allocation/lock/file/destruction; actual native drag/menu, undo/redo and busy/pending feedback. No live hardware, DAW, install or seamless-transition claim.

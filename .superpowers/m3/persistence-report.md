# M3 persistence / identity task report

Task scope complete for fresh scoped review. No commits, network, host/device work, or changes to root/other-worker-owned files. Owned changes: `include/bessel/persistence/state_codec.hpp`, `src/persistence/state_codec.cpp`, `tests/integration/state_codec_test.cpp`, `tests/integration/version_test.cpp`, this report. CMake already discovers sources/tests. M1 `.rig` codec remains untouched.

## Public API and policies

`CodecResult<T>` contains optional value and diagnostics. Preset/DAW codecs return binary `std::string` and accept immutable `string_view`; failed decoding never mutates caller's raw bytes. `validatePreset` returns a bounded canonical copy. Schema 1 only: schema 0 is explicitly unsupported, with no claimed legacy migration. Builtins are utility input/output/gain/split/merge/mono_to_stereo/stereo_to_mono/delay/latency, sound version 1, parameter schema 1, quality `standard`. Empty module manifests canonicalize into explicit entries for every graph node; original document is not mutated. Partial/mismatched/duplicate/unknown manifests reject.

`makePresetForSave(appliedPreset, frame)` copies the applied frame's base/Scene configuration and host map, writes base gain configuration to graph gain, and never substitutes physical/host/Stomp effective values. `captureCurrentSound` explicitly copies effective targets into base and current Scene values and graph gain. It does not serialize DSP history or remove existing bindings/host occupancy. `makeDawState` uses committed graph + applied frame, optional recovery draft separately. DAW encoding requires serialized committed controls to match applied.document exactly; it preserves generation, controlRevision, sequence, parameter/source/binding/Stomp state. These helpers require caller to supply graph and frame from one coherent applied snapshot; the data model has no independent graph-generation token with which the codec could prove that provenance. Root runtime owns this guarantee.

Layout moves retain IDs. Copy accepts an explicit new ID or generates fresh entropy + process-serial identity; it reserves IDs from current graph, manifests, assets and every retained control address (including orphan host slots), copies base/Scene/Stomp values and assets, and does not add connections or duplicate continuous/host ownership bindings. Delete removes graph edges/node-specific configuration/assets but retains host slots as orphan addresses. Undo uses the unchanged input snapshot, not an internal mutable undo stack. Default import preserves the entire current host map; explicit adoption uses incoming map. DAW restoration retains saved map as supplied. IDs supplied by callers are collision checked within this document, not a global cross-project identity registry.

## Binary format and bounds

Header is exactly 74 bytes: ASCII `BESSELST` (8), kind `P` or `D` (1), codec version byte `1` (1), lowercase ASCII SHA256 of payload (64). The payload is recursive field order declared in `fields` overloads in state_codec.cpp: RigPreset = schema, graph, modules, controls, assets; DawState = schema, committed preset, applied frame, recoveryDraft. All domain fields are serialized, including mix gains, channel/interface, delays/latency/layout and all frame/state metadata.

Unsigned/signed scalar integers are fixed width little endian; float is bit-preserved finite 32-bit; enums are bounded uint32; bool is canonical byte 0/1. UTF8 strings and vectors use uint32 element/byte lengths; arrays have their declared fixed extent; optional uses bool then value. String UTF8 rejects overlong encoding, surrogate points, invalid continuations and values above U+10FFFF. Encoders reject NaN/infinity; decoders also check numbers independently. No trailing data accepted. Checksum is integrity detection, not authentication.

Complete state <= 4 MiB including header, one string <= 16384 bytes, cumulative vector items <= 16384, cumulative string bytes <= 4 MiB; canonicalization is checked again after adding version manifests. Decoder checks total bytes before parsing, checks vector count against remaining bytes and cumulative item budget before resize, and checks string bounds before assign. Expanded Scene macro target count is cumulatively <= 16384, preventing small stored references from constructing an unbounded expansion. Manifest identity lookup uses ordered maps rather than node x manifest scans. Graph validity/DSP compilation, native parameter catalog ranges and actual ownership semantics remain root/control validation responsibilities.

## Files, assets, atomic replacement

SHA256 is standard-library-only incremental FIPS 180-4; assets stream in 16 KiB chunks outside audio. Missing/unreadable asset and hash/read failures produce node-associated diagnostics. No asset bytes are logged. Codec functions themselves never load assets.

atomicSave uses exclusive `fopen(wbx)` temporary creation beside destination, bounded collision retries, checked write/flush/close, then filesystem rename. Only the successfully exclusively-created temporary is removed on error. Options inject a partial actual write, failure before rename, or an actual failing filesystem rename. Optional deterministic nonce exercises real EEXIST collisions and retry exhaustion; it cannot cause removal of pre-existing files. Tests verify destination bytes remain unchanged after all failures, absence remains absence for a new destination, invalid parent errors, foreign collision preservation, no owned leftover temp files, and simultaneous independent saves.

No fsync/crash durability, metadata preservation or concurrent-writer ordering guarantee. Atomic replacement was exercised on this macOS filesystem; no Windows portability claim. No assets are embedded. No decoder automatically rewrites unsupported originals.

## Failure-first and exact evidence

All commands use project capture-run.py serially; each listed directory retains commands.jsonl (exact argv, child exit code, expected code, log digest), results.json and timestamped stdout/stderr logs. These journals, rather than inferred commit IDs, are authoritative. No Git mutation performed. Root owns final source/environment baseline binding and full matrix.

Initial linkable failure stubs were built before implementation. In `outputs/validation/m3-2026-11-07/state-red`:

- configure: `cmake -S . -B build/m3-state -DCMAKE_BUILD_TYPE=Debug` -> 0.
- build: `cmake --build build/m3-state -j 2` -> 0.
- state: `build/m3-state/bin/bessel_core_tests --group state` -> 1, 4 real behavior case failures (codec, save, identity, SHA).
- version: `build/m3-state/bin/bessel_core_tests --group version` -> 1, canonical version-copy behavior failed.
- edge-build -> 0, edge-state -> 1: active Scene capture and duplicate DAW readback failures, before fixes.
- bounds-build -> 0, bounds-state (`bessel_state_tests --case state_canonicalization_and_macro_fanout_budget`) -> 1: manifest canonicalization escaped cumulative item bound, before fix.
- fanout-build -> 0, fanout-state (`--case state_macro_fanout_budget`) -> 1: reference multiplication exceeded expanded bound, before fix.
- collision-build -> 0, collision-state (`--case state_atomic_preserves_foreign_colliding_temporary_file`) -> 1: nonce seam not yet implemented, before real exclusive collision test fix.
- identity-build -> 0, identity-state (`--case state_copy_reserves_orphan_identities_and_generates_distinct_ids`) -> 1: copying reused an orphan target ID, before fix.

Isolated build commands (exact argv in journals) compile project harness + these two test sources + production state_codec.cpp using `clang++ -std=c++20 -Wall -Wextra -Wpedantic -Iinclude -Itests ... -o build/m3-state/bin/bessel_state_tests`. This temporarily avoided shared control_runtime.cpp under concurrent editing.

Final verified commands, `outputs/validation/m3-2026-11-07/state-final`:

- warning-free-build: `cmake --build build/m3-state -j 2` -> **0**, clean stderr, log `warning-free-build-20261107T193528717052.log`.
- verified-state: `build/m3-state/bin/bessel_core_tests --group state` -> **0**, **12 cases, 0 failures**, log `verified-state-20261107T193559958071.log`.
- verified-version: `build/m3-state/bin/bessel_core_tests --group version` -> **0**, **1 case, 0 failures**, log `verified-version-20261107T193600578003.log`.

Coverage includes Unicode/quotes deterministic full roundtrip, all NodeSpec fields, DAW state/recovery roundtrip, corruption/truncation/oversize, re-checksummed hostile length/UTF8/schema/trailing payload, enum/NaN/duplicate rejection, sound/schema/quality versions, save vs effective Stomp distinction, active Scene capture, ID move/copy/delete/input snapshot undo/import, SHA256 empty/abc/long standard/million-a vectors, missing/wrong asset hash, actual atomic readback and collision handling.

Intermediate failures retained, not hidden: first state-green state run failed because import initially appended incoming slots before current slots; policy changed to preserve current map. state-green edge-build child exit2 while concurrent control_runtime.cpp had missing namespace closure; subsequent state-final/version-final from the stale old executable are explicitly NOT green evidence. An initial writer uint8 shift warning was fixed via uint64 shift accumulator. Missing initializer warnings were fixed with `temporaryNonce{}` plus explicit `{failure,std::nullopt}` in tests. Final warning-free build confirms fixes.

One full CTest was already launched before root requested scoped verification only: `ctest --test-dir build/m3-state --output-on-failure` -> **8**, 15/16 CTest groups passed, core_control_integration failed its two root-owned in-progress accepted-request cases (`controlled_service_acceptance_is_pending_and_owns_unresolved_document`, `controlled_scene_atomicity_bounded_receipts_and_actual_audio`). Log `state-final/ctest-20261107T193437583155.log`. Root confirmed implementation was in progress and owns final full matrix. No further full runs performed.

## Remaining validation / limitations

No cross-process restore/render helper implemented in this scope; root owns real cross-process rendering and runtime failure-keeps-active-sound integration. No Release/sanitizer matrix performed by this worker; root owns it. No DAW/plugin/device validation, actual effect algorithms, DSP history capture, filesystem crash durability, permission mutation, asset licensing validation, or migration of unsupported versions. Schema 0/future raw bytes remain untouched and rejected. No claims of complete M3 or fully passing shared suite at this intermediate integration point.

## Scoped review corrections — 2026-11-08

Read `.superpowers/m3/state-review-report.md` and both recorded production-control reproducers. Confirmed both P2 findings against actual compiler semantics before changing implementation. Only persistence-owned source/tests/report changed; no control/engine edits, no subagents, no full matrix run in this follow-up.

- DAW binding uniqueness now uses `std::tuple<bindingId, instanceId, parameterId>`; legal `/` characters no longer alias distinct identities. Each component is separately checked for empty/NUL IDs. Invalid components report `invalid applied binding identity`; a true repeated tuple reports `duplicate applied binding identity`.
- BindingTarget endpoints are directional. Direct and macro reverse endpoints are accepted; endpoints and exponent must remain finite, exponent positive. Native parameter ranges remain the production control compiler's responsibility.
- Coordinated root-owned domain change: `HostSlot.targetValid{true}` appended to the unreleased schema 1. Codec HostSlot order is now slot, address, normalizedValue, occupied, targetValid. Explicit false is retained by validation, Rig/DAW encode/decode, immutable copy and default/explicit-adopt import. DAW committed/applied comparison includes the flag. This internal pre-release format is intentionally not compatible with earlier WIP state bytes; no on-disk migration/released compatibility claim.

Regression source: `tests/integration/state_control_roundtrip_test.cpp` compiles real presets with production `compileControl`/`makeBuiltinCatalog`, then activates/publishes/snapshots them. The slash case round-trips the two actual tuples `(a,x/y,gain)` and `(a/x,y,gain)`. Another case rejects real duplicate tuples and all three empty/NUL components. Both direct and macro reverse cases first apply physical 0.25 to directional range [2,0], observe 1.5, then round-trip Rig + DAW, compile the decoded saved DAW for production restoration, and observe 1.5 again. These are applied control target checks, not audio-render or device claims. The orphan-validity codec regression uses an explicitly invalid host mapping in a caller-provided frame and checks all copy/import/codec paths independently of the concurrently edited control worker.

Evidence directory: `outputs/validation/m3-2026-11-07/state-review-fixes` (kept in the existing task evidence directory despite November 8 execution). `commands.jsonl`/`results.json` retain exact argv, child codes and log hashes. Every invocation uses `python3 tools/validation/capture-run.py --output outputs/validation/m3-2026-11-07/state-review-fixes --label LABEL [--expect-exit 1] -- COMMAND`.

Actual failure-first sequence:

- `cmake --build build/m3-state -j 2` first exited **2** (`red-build-20261108T003634164380.log`): test harness incorrectly assumed ControlFrame equality exists. This was a test compilation error, not product evidence. Replaced with explicit comparisons of generation/revision/sequence, binding tuples/state/anchors, and parameter addresses/values/sources.
- Same build -> **0**, `red-build-linked-20261108T003700018555.log`.
- `build/m3-state/bin/bessel_core_tests --case state_binding_identity_tuple_roundtrips_production_frame` -> **1**, expected product failure at DAW encode, `red-binding-tuple-20261108T003712544164.log`.
- `... --case state_binding_identity_exact_duplicates_and_invalid_components_reject` -> **1**, expected duplicate diagnostic mismatch, `red-binding-invalid-20261108T003713035159.log`.
- `... --case state_reverse_direct_binding_production_frame_roundtrip` -> **1**, expected preset encode failure, `red-reverse-direct-20261108T003713098275.log`.
- `... --case state_reverse_macro_binding_production_frame_roundtrip` -> **1**, expected preset encode failure, `red-reverse-macro-20261108T003713159974.log`.
- Implemented tuple fix alone, build -> **0** and both binding cases -> **0** (`binding-fix-build`, `green-binding-tuple`, `green-binding-invalid`).
- Implemented directional endpoint fix, build -> **0** and both reverse cases -> **0** (`reverse-fix-build`, `green-reverse-direct`, `green-reverse-macro`).
- After root added HostSlot.targetValid, same build -> **0**, then `... --case state_orphan_host_target_validity_survives_persistence_and_identity` -> **1**, expected false decoded as true, `red-host-validity-20261108T003919527327.log`. Appended the bool to the codec after observing this failure.

Latest scoped verification after all three changes:

- `cmake --build build/m3-state -j 2` -> **0**, no compiler stderr: `final-build-20261108T003932526101.log`.
- `build/m3-state/bin/bessel_core_tests --group state` -> **0**, **17 cases, 0 failures**: `final-state-20261108T003947267211.log`.
- `build/m3-state/bin/bessel_core_tests --group version` -> **0**, **1 case, 0 failures**: `final-version-20261108T003947888669.log`.

The state group reruns actual atomic write/failure/readback and SHA/asset tests as well as the new regressions. Existing format, provenance, runtime coherence, crash durability and external host/device limitations still apply. Root owns fresh scoped reviewer recheck and final cross-process/audio/sanitizer matrix.

## DAW macro readback field — 2026-11-08

Root appended `MacroReadback{id,position,hasValue}` and `ControlState.macros` to the shared unreleased schema 1. Persistence now serializes MacroReadback in that field order and appends the macros vector after ControlState.stomps. DAW validation checks nonempty/NUL-free/UTF8 unique IDs and finite normalized position [0,1], including entries with `hasValue=false`. As explicitly confirmed by root, definition matching and exact semantic restoration remain compileControl responsibilities; the codec accepts structurally valid unknown IDs so it does not duplicate the control compiler's domain validation. No WIP-byte backwards-compatibility claim.

New tests preserve both populated and unset macro entries (including their actual position), prove ordinary Rig save is unchanged when runtime MacroReadback changes, reject duplicate/empty/NUL/invalid UTF8 IDs and negative/above-one/infinite/NaN positions for either hasValue state, and reject an out-of-range decode payload after its checksum has been recomputed. The existing production reverse-macro roundtrip now asserts published physical position .25/hasValue=true, compares those fields after DAW decoding, and performs real production control restoration. Runtime macro data remains absent from ordinary Rig save; macro definitions remain configuration.

All exact commands/log hashes are in `outputs/validation/m3-2026-11-07/state-macro-readback/commands.jsonl` and `results.json`.

Failure first:

- Isolated standard-library C++20 production codec/project harness build -> **0**, `red-build-20261108T005251352262.log`.
- `build/m3-state/bin/bessel_state_tests --case state_daw_macro_readback_roundtrip_and_rig_exclusion` -> **1**, macro vector lost by codec: `red-roundtrip-20261108T005706584541.log`.
- `... --case state_daw_macro_readback_invalid_identity_and_position_reject` -> **1**, duplicate runtime macro IDs accepted while field omitted: `red-validation-20261108T005707115670.log`.
- Implemented field serialization + scoped DAW validation after those failures. Isolated build -> **0**, state group -> **0** (**16 cases**) and version -> **0** (**1 case**); isolated source set deliberately excludes the production-control-linked roundtrip file while control worker was editing.

After control worker explicitly froze its source/header, copied all 15 exact source/header/test inputs to `/Users/fc/Documents/bessel audio/bessel-main/build/m3-state/frozen-macro-codec/`. `state-macro-readback/frozen-sources.json` lists every absolute source path, frozen path and SHA256. `frozen-sources-verified.json` confirms all frozen copies still match after execution. Principal frozen inputs:

- `src/persistence/state_codec.cpp`: `85e560b35115be16e6238b2fd4bd84b32467580c00c1bb47f783a9790b28c1af`
- `src/control/control_runtime.cpp`: `fb8836aa4b2835472f051f960b3208b1083a04c52db9f3dab77e1941979c147b`
- `include/bessel/domain/control_document.hpp`: `6dcb8eaf1268fbe4ffa66e6abcf327e53cb1270668bc86248de2963009273bbe`
- `tests/integration/state_codec_test.cpp`: `6c89640d55f2e9828ecec1458ca1e3fa0de4edd5210b39eaea50458328791f22`
- `tests/integration/state_control_roundtrip_test.cpp`: `d8cffb17be7c4aea408b0636feaf186ead80460ee02665ff7f6d1e5bcda421cd`

Compiled only the frozen copies: `clang++ -std=c++20 -Wall -Wextra -Wpedantic -Ibuild/m3-state/frozen-macro-codec/include -Ibuild/m3-state/frozen-macro-codec/tests` plus frozen test_main, state_codec_test, state_control_roundtrip_test, version_test, production state_codec.cpp, control_runtime.cpp and realtime_guard.cpp, output `build/m3-state/bin/bessel_state_macro_frozen_tests` (full exact argv in journal). Build -> **0**, no compiler stderr, `frozen-production-build-20261108T005931203767.log`.

Final frozen scoped commands:

- `build/m3-state/bin/bessel_state_macro_frozen_tests --group state` -> **0**, **20 cases, 0 failures**, `frozen-state-20261108T005955388506.log`.
- `... --group version` -> **0**, **1 case, 0 failures**, `frozen-version-20261108T005956064034.log`.
- `... --case state_reverse_macro_binding_production_frame_roundtrip` -> **0**, `frozen-reverse-macro-20261108T005956126279.log`.

Production/test sources frozen for root integration formatting and final matrix. These frozen-copy results remain bound to their recorded hashes; any subsequent formatting/integration validation is root-owned. No full CMake/CTest matrix, external host/device, network or unrelated production source changes in this follow-up. All earlier limits continue to apply.

## Final review P2: test temporary-directory ownership — 2026-11-08

Reviewed original independent repro `outputs/validation/m3-2026-11-07/review/temp-ownership-probe.py` and root-preserved `red-temp-ownership-result.json`. The two original cases both exited 0 but deleted pre-existing foreign sentinel files below their fixed global temp directories, causing the external probe to exit 1. This is a test isolation/ownership defect; earlier passing state tests did not prove that pre-existing directories were safe.

Changed only `tests/integration/state_codec_test.cpp` and this report (plus validation artifacts). Replaced both fixed global temp paths and their pre-ownership `remove_all` calls with file-local `OwnedTemporaryDirectory`. It uses steady-clock + atomic counter candidates, bounded 128-attempt retries, and exclusive `create_directory`. A path becomes cleanup-owned only after successful exclusive creation. Existing paths are never deleted or claimed. The noncopyable RAII helper cleans only its confirmed-created directory, including during a failing CHECK's stack unwinding; cleanup errors do not replace the assertion exception.

Original real writes, failure injection/readback, asset hashes, foreign atomic-temp collision and retry-exhaustion assertions remain inside owned directories. Parallel save results are now checked in the joined main thread using jthread so an assertion failure unwinds the directory owner rather than terminating from an uncaught worker-thread CHECK. Added `state_owned_temporary_directory_cleans_up_after_assertion_exception`, which intentionally catches a failing harness assertion after an owned-file write and verifies the directory is removed.

Formatted changed test using `/Library/Developer/CommandLineTools/usr/bin/clang-format -i --style='{BasedOnStyle: LLVM, IndentWidth: 4, ColumnLimit: 100, SortIncludes: Never}' tests/integration/state_codec_test.cpp` before freezing. No production code, other tests, shared domain, devices, network or broad matrix changes.

Exact commands, child exit codes and log hashes: `outputs/validation/m3-2026-11-07/state-temp-ownership-fix/commands.jsonl` and `results.json`.

- `cmake --build build/core-debug --target bessel_core_tests -j 2` -> **0**, clean stderr: `debug-test-build-20261108T010743512859.log`.
- `build/core-debug/bin/bessel_core_tests --group state` -> **0**, **21 cases, 0 failures**, including both original atomic tests: `debug-state-20261108T010811195327.log`.
- `build/core-debug/bin/bessel_core_tests --case state_owned_temporary_directory_cleans_up_after_assertion_exception` -> **0**, **1 case, 0 failures**: `debug-owned-unwind-20261108T010811861542.log`.

Frozen absolute paths and SHA256 are recorded in `state-temp-ownership-fix/frozen-sha256.json`:

- `/Users/fc/Documents/bessel audio/bessel-main/tests/integration/state_codec_test.cpp`: `3df567d2edb019be5d30da8c85ecec245a1d7afaea55dc668939bbbc6d1c4cf9`.
- `/Users/fc/Documents/bessel audio/bessel-main/build/core-debug/bin/bessel_core_tests`: `a17f504c3bc18ef4e78ee15c95ff1c9556ff30b4447a7783b7d98475c30c51f4`.

Root explicitly assigned replay of the unchanged original ownership probe to the reviewer to avoid duplicate runs; worker did not overwrite the reviewer evidence or claim sentinel preservation as independently reverified. Updated debug binary is ready for that replay. Root owns final multi-configuration matrix rerun after this test change. Source remains frozen; no further edits planned.

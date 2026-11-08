# M3 persistence scoped review

Verdict: **request changes — two P2 correctness findings**. Reviewed the binding persistence brief, supplied full new-file diff, production persistence header/source, associated state/version tests, frozen shared domain types, project instructions and relevant save/identity contracts. The four production/test files exactly match `persistence-review.patch`; hashes and comparison results are retained in `outputs/validation/m3-2026-11-07/review-state/source-review.json`. No production edits, Git/network/device actions or subagents. Review resumed November 8; evidence intentionally remains in the assigned November 7 directory.

## Findings

### P2 — Compare DAW binding identity as a tuple, not slash-joined text

Location: `src/persistence/state_codec.cpp:472-475`.

`semantic(DawState&)` checks uniqueness using `bindingId + "/" + instanceId + "/" + parameterId`. Slash is legal in the individual IDs. Thus distinct bindings `(a, x/y, gain)` and `(a/x, y, gain)` both produce `a/x/y/gain`. A valid preset containing these two bindings encodes successfully, compiles with the production control compiler and publishes a coherent frame, but saving that frame as DAW state fails with `state.invalid: empty, null or duplicate ID`. The same validation is used for decoding. This prevents project save/restore for supported identity values.

Use a structured tuple key, validating individual components separately. Regression coverage should publish these two bindings, round-trip DAW state and also prove that an actual duplicate tuple still rejects.

Reproducer: `outputs/validation/m3-2026-11-07/review-state/repro.cpp`. It uses production `compileControl`, `activate`, `publish`, `snapshot`, `makeDawState`, and `encodeDawState`; it does not fabricate a contradictory runtime frame.

Observed output (`binding-repro-20261107T194127348332.log`, child exit **1**, expected for the defect):

```text
valid preset encode=1
production control compile=1
binding tuple=(a,x/y,gain)
binding tuple=(a/x,y,gain)
DAW encode=0
state.invalid: empty, null or duplicate ID
```

### P2 — Persist reversed binding ranges supported by the control runtime

Location: `src/persistence/state_codec.cpp:383-386`.

The persistence validator requires `BindingTarget.minimum <= maximum`, while the production control compiler validates both endpoints against the parameter range and implements a directional mapping `minimum + (maximum - minimum) * position^exponent`. Its reachability check likewise supports either endpoint order. A valid reverse pedal mapping from gain 2 to 0 compiles and applies position 0.25 to gain 1.5, but both ordinary preset saving and DAW saving reject it as `invalid binding target`. This also applies to macro targets because they share this validator. Runtime and persistence disagree about the domain they support.

Allow both finite endpoint orders in persistence, retaining positive-curve and other existing validity checks; the control compiler remains responsible for native endpoint ranges. Add direct and macro reversed-range round-trip coverage.

Reproducer: `outputs/validation/m3-2026-11-07/review-state/reverse-repro.cpp`. Observed output (`reverse-repro-20261108T003141435890.log`, child exit **1**, expected for the defect):

```text
production control compile=1
physical applied=1
reverse mapped gain=1.5 expected=1.5
preset encode=0 DAW encode=0
state.invalid: invalid binding target
```

## Scope and compliance assessment

The remaining scoped review found no additional concrete blocker:

- Parsing bounds: total bytes are checked before payload parsing, strings before assignment, vectors against the cumulative count and remaining bytes before resize. Nested vectors share the cumulative item counter. Canonical manifests are checked again with the writer, and Scene macro references have an explicit cumulative expansion budget. Manifest lookup uses an ordered map. This is a static review of the actual code plus inspection of the recorded hostile-input cases, not a new fuzzing or allocation-profiling claim.
- Format: all shared fields have serialization entries; UTF-8 checks reject malformed/overlong/surrogate/out-of-range code points; floats require finiteness; known enums and canonical bools are checked; payload checksums and trailing data are checked. Unknown schema, codec, sound, parameter schema, module and quality identities reject. Empty manifests canonicalize into copies. Unsupported originals remain caller-owned; schema 0 migration is explicitly not claimed.
- Save semantics: ordinary save takes applied base/Scene configuration and updates graph gain from base values, rather than copying temporary effective values. Explicit capture changes a copy. DAW includes the applied frame and separate optional recovery draft, and checks committed/applied control-document equality. Coherence of the supplied graph and frame remains the root runtime's responsibility, as documented; the types provide no graph-generation token for an independent persistence check.
- Identity: layout moves preserve IDs; copies reserve graph/module/asset/control/orphan addresses and do not duplicate host occupancy; deletion retains host addresses for invalid/orphan readback; default import preserves the current host map and explicit adoption uses incoming slots. Undo is the immutable input snapshot.
- Assets and file replacement: SHA256 streams asset data outside the codec/audio path, failures identify nodes without asset contents. Atomic save creates an exclusive same-directory temporary, only cleans its owned file, checks write/flush/close, and replaces at the final rename. Recorded tests cover partial writes, pre-rename and actual rename failures, absent originals, invalid paths and foreign temporary collisions. No crash durability or Windows guarantee is asserted.

Production control code was read/linked only to establish whether the two persistence findings concern valid applied data. No broad control/engine review was performed. Root integration, cross-process render/restore, Release/sanitizers, host/device validation, and final M3 acceptance remain root-owned.

## Actual checks and evidence

Exact argv, timestamps, exit codes and log hashes are in `outputs/validation/m3-2026-11-07/review-state/commands.jsonl` and `results.json`.

- First binding repro build exited **1** because the review command omitted `src/engine/realtime_guard.cpp`; this is a harness linkage error, not a product finding. The failure remains recorded.
- Corrected binding repro build exited **0**, with no compiler diagnostics. Command: `clang++ -std=c++20 -Wall -Wextra -Wpedantic -Iinclude outputs/validation/m3-2026-11-07/review-state/repro.cpp src/persistence/state_codec.cpp src/control/control_runtime.cpp src/engine/realtime_guard.cpp -o build/m3-state-review/repro`.
- `build/m3-state-review/repro` exited **1**, reproducing the slash-identity save defect above.
- Reverse repro build exited **0**, with no compiler diagnostics, using the same compiler/sources and substituting `reverse-repro.cpp` / `build/m3-state-review/reverse-repro`.
- `build/m3-state-review/reverse-repro` exited **1**, reproducing the reversed-range save defect above.
- Read-only patch comparison confirmed all four reviewed files match the supplied full diff. Source SHA256 values are retained in `source-review.json`.

Reported state/version green groups were inspected, not rerun. Their prior green status does not cover the two new repro cases. No fix verification or overall passing conclusion is claimed by this review.

## Fix recheck — 2026-11-08

**Current scoped verdict: approved; both original P2 findings are resolved.** This supersedes the initial request-changes verdict for the reviewed persistence scope. No additional finding in the requested fix recheck. This is not overall M3 or root integration acceptance.

Reviewed `persistence-fix-review.patch`, the appended implementer report, actual changed source/domain types, and the added regression code. Reconstructing the original reviewed files and applying the supplied fix hunks exactly reproduced all three current changed source/test files. Final reviewed hashes and patch comparisons are in `outputs/validation/m3-2026-11-07/review-state/final-source-review.json`; the original review hashes remain intact in `source-review.json`.

- Binding identity uses an ordered tuple of all three strings. Each component is independently rejected when empty or containing NUL; serialization still checks UTF-8. Exact duplicate tuples reject without conflating distinct slash-containing components. The production-frame regression round-trips both formerly colliding tuples, and a separate case checks exact duplicates plus empty/NUL values in each component.
- Direct and macro BindingTarget validation permits either endpoint order, retaining finite endpoints, finite positive exponent and nonempty addresses. Native endpoint ranges remain control-compiler validation. Both new reverse regressions apply physical position 0.25 to [2,0], verify target 1.5, round-trip Rig and DAW, restore the decoded DAW using production `compileControl`, and verify target 1.5 again.
- The coordinated `HostSlot.targetValid{true}` field is serialized after `occupied`. The ordinary bool codec retains strict 0/1 decoding. False survives preset validation, Rig and DAW round-trip, copying and default/explicit import. The committed/applied comparison serializes the whole ControlDocument, so it includes this flag and rejects a mismatch. The added regression explicitly verifies these behaviors. Runtime sticky-invalidation behavior remains owned by the control worker/root; no broader runtime verdict is implied. The appended report clearly records that this coordinated unreleased schema-1 layout changes earlier WIP bytes and makes no released compatibility or migration claim.

Independent reruns were limited to the **two unchanged original reproducers**, freshly compiled against current production sources in `build/m3-state-review`. The repro programs already return 0 on successful save; no result logic was changed.

| Check | Child exit | Evidence log under `review-state` |
| --- | --- | --- |
| Rebuild original binding repro | 0, no compiler diagnostics | `fixed-binding-repro-build-20261108T004739572870.log` |
| Original binding repro | 0 | `fixed-binding-repro-20261108T004742687366.log` |
| Rebuild original reverse repro | 0, no compiler diagnostics | `fixed-reverse-repro-build-20261108T004743203700.log` |
| Original reverse repro | 0 | `fixed-reverse-repro-20261108T004746404484.log` |

The binding repro now reports preset encode=1, production control compile=1, both distinct tuples, DAW encode=1. The reverse repro reports control compile=1, physical applied=1, gain=1.5, preset encode=1 and DAW encode=1. Exact commands and hashes are appended to the existing review journal; its original harness linkage failure remains recorded, so the aggregate historical `allExpected` is intentionally still false.

Separately inspected the implementer's saved red/green logs and verified their recorded digests for the tuple, identity-component, direct reverse, macro reverse and host-validity cases. Read the final saved state/version logs: **17 state cases / 0 failures** and **1 version case / 0 failures**. These groups were not rerun by this reviewer. No production edits, broad searches, new full-group execution or root integration testing were performed in the recheck.

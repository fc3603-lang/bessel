# Prepared control runtime contract

`compileControl` and `prepareTransition` run off the audio thread. The caller
keeps the previous program alive through `activate` and pins the current program
lifetime around `snapshot`. Audio-only entry points are `activate`, `beginBlock`,
`apply`, `applyParameter`, `takeEvents`, `publish` and runtime counter getters.
Snapshot copying is non-realtime; publication uses three preallocated buffers
with atomic reader/writer ownership and bounded attempts.

Every retained control identifier, including the unused direct target of a
macro binding, is validated and accounted against the metadata budget. Optional
unused identifiers may be empty, but still have the 255-byte/no-NUL limit.

Host occupancy takes priority over Scene/physical/manual control. `HostSlot`
contains both `occupied` and `targetValid`: an occupied invalid slot retains its
address and normalized value, but never controls a parameter. Missing targets
and semantic incompatibility set targetValid false. This is sticky across later
same-Rig edits, ordinary replacement and DAW restore, even if the address exists
again. Explicit release/rebind or adoption of an explicitly valid mapping can
make it valid again. Host values may continue updating an invalid occupied slot
without changing audio.

Ordinary replacement preserves occupied existing host slots. Explicit adoption
uses the candidate host map. During same-Rig adoption, a copied host-produced
target whose ownership was removed is recomputed from the latest migrated
Scene/base configuration; its physical binding re-enters the declared takeover
policy. A host-suspended binding must not remain suspended after ownership ends.

Schema 1 cannot encode a hidden physical-controlled target beneath a temporary
Stomp overlay. Compilation therefore rejects Scene physical/macro bindings that
share a target with a Stomp action. Stomps are temporary discrete bypass actions;
configuration saves exclude temporary activation while DAW snapshots include it.

Validation evidence and limitations are in `docs/validation/2026-11-08-m3-results.md`; the earlier working report `.superpowers/m3/control-report.md` is local-only (not tracked).

At controlRevision UINT64_MAX, apply/applyParameter reject before mutating state
or output events. Same-Rig activation saturates revision at UINT64_MAX while
changing the generation; it never wraps to zero. Restoring such a frame preserves
its valid sound, with further controls explicitly rejected as exhausted.

Macro readback stores the normalized knob position separately from expanded
parameter values. All known macros appear in snapshots, with hasValue=false
until observed/set. A direct macro command updates this position only after its
whole fanout succeeds. Active Scene source-to-macro routes record physical input
positions even while pickup/host ownership keeps target values unchanged; Scene
engagement uses a connected source's remembered position. Compatible same-Rig
migration carries the latest audio-applied macro position by ID and mapping;
replacement starts unset. DAW restoration preserves position/hasValue, defaults
omitted entries to unset, and rejects unknown/duplicate IDs or invalid positions.

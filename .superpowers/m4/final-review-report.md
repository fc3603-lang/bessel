# Final independent review — implemented M4 thin-adapter subset

Reviewed 2026-11-08, against the design, implementation plan, Task 3 processor brief, execution rulings, project AGENTS, and bessel-development acceptance matrix (principally V04/V06/V07/V08/V09/V10). Used the requesting-code-review/code-reviewer.md template. This report judges the internal macOS arm64 Utility thin-adapter implementation, not full M4 host acceptance.

## Strengths

- The boundary remains thin: actual JUCE processors use the existing core graph, control, service, and native state codecs. Core-only builds remain independent of JUCE; dependency acquisition is explicit and the source tree is pinned and verified.
- Fixed Host Slot IDs, packed atomic host values, bounded callback scans, audio-applied request identity, preallocated bus/Standalone scratch, and externally joined shutdown ownership are appropriate foundations. Ordinary parameter and buffer paths have actual audio and allocation tests rather than mock success alone.
- Restore validation precedes audible mutation, initial pre-roll runs before host callback ownership, active latency changes reject explicitly, and the helper codec takes occupied slot values from a coherent core frame. Prior Task 1/helper reviews remain applicable to their unchanged hashes.
- Standalone construction and Apply settings do not instantiate/open a device. Backend failure cleanup, separate simulated state-machine evidence, real bridge callback tests, and explicit unverified device/host boundaries are well separated.

## Issues

### Critical (Must Fix)

No P0 catastrophic/security finding. Two P1 correctness findings block approval of the implemented subset:

1. **[P1] Accepted DAW restoration is discarded by reprepare before its first callback.**
   - **Location:** `adapters/juce/BesselProcessor.cpp:231`–`233`, also `:289`–`291`; restore assignment is at `:408`.
   - **Trigger:** Start the default processor; set a valid saved state with Gain 0.5; before processing the restoration, call `prepareToPlay` again, either directly or after `releaseResources`.
   - **Cause:** `setStateInformation` retains the accepted restored state in `configured`, but the next lifecycle boundary unconditionally replaces it with `saved()`. While that restore is still queued, `saved()` contains the old applied sound plus a recovery draft. Shutdown then destroys the accepted restore request. Pre-roll restores the old applied state; the parameter cache already has the restored value and no dirty version to repair it.
   - **Impact/evidence:** Both variants return no error and emit **0.25 instead of the saved 0.125** for a 0.25 input, while Host Slot 001 reads 0.515625. The processor permanently resumes the wrong sound, violating editorless restoration/first-output expectations. This is a supported stopped/joined lifecycle sequence, not concurrent misuse.
   - **Required correction:** Preserve explicit accepted DAW restoration intent across release/reprepare until it applies or is explicitly superseded. Continue keeping ordinary unapplied preset/recovery drafts separate. Add first-audible-block regressions for both lifecycle orders, including the pending restoration/parameter relationship.

2. **[P1] A later ordinary preset can strand the restore mute gate forever.**
   - **Location:** `adapters/juce/BesselProcessor.cpp:195`–`203`, `:355`–`365`, and `:431`.
   - **Trigger:** Call valid running `setStateInformation`, then accepted `loadPreset(..., replaceRig, true)` before the restored request has applied/settled.
   - **Cause:** Only `publish(..., restoring=true)` updates `gate`. The ordinary preset supersedes the restore's core request, but leaves the gate keyed to the now-unreachable restore request ID. The callback clears the gate only when `audioApplied().requestId` equals that obsolete ID.
   - **Impact/evidence:** The replacement preset becomes the actual applied core Rig (`review-replacement`), yet output remains **0 through 16 full 128-frame blocks**, rather than 0.25. Subsequent ordinary processing cannot recover; audio stays muted despite accepted load and no diagnostic.
   - **Required correction:** Define gate ownership across every accepted request transition, including supersession/failure, so it cannot wait for an obsolete request. Preserve restore-first-output protection and ordinary-preset old-sound behavior. Regress the exact restore→preset sequence and short-block settling variant.

### Important (Should Fix)

3. **[P2] Default routing cannot change after the first prepared session.**
   - **Location:** `adapters/juce/BesselProcessor.cpp:240`–`241`, with lifecycle capture at `:289`–`290`; exposed by `adapters/juce/StandaloneBridge.cpp:19`–`31`.
   - **Trigger:** Prepare the default Standalone bridge stereo→stereo, stop it, then select mono→mono and prepare again. The actual app exposes this sequence as Disable audio → change Channels → Apply settings → Enable audio.
   - **Cause:** Releasing the untouched built-in Rig saves it as `DawState`. On the next prepare the built-in layout update only runs for non-Daw configurations, even though `custom` is still false. The old stereo endpoints are checked against the newly selected mono layout and rejected.
   - **Impact/evidence:** Initial stereo preparation succeeds; the supported mono preparation fails with **“Rig requests unavailable main/aux input port”**. The user must recreate the processor/app to change a supported default routing mode. This repro invokes the actual bridge and processor without opening a device.
   - **Required correction:** Retain the distinction between an internally generated default Rig and a user-supplied explicit Rig across lifecycle snapshots. Adapt the default graph to an accepted new layout while preserving relevant current controls; keep explicit custom-interface rejection. Regress transitions between supported default layouts on the same processor.

4. **[P2] Adopting preset Host values leaves the host-visible parameter cache stale.**
   - **Location:** `adapters/juce/BesselProcessor.cpp:195`–`200`, `:429`–`433`; `adapters/juce/HostParameter.cpp:18` exposes the cache.
   - **Trigger:** On the prepared default processor, load a preset with occupied slot 0 set to 0.515625 using `adoptPresetHostBindings=true`, then process until applied.
   - **Cause:** The core correctly adopts the new mapping/value, but parameter cache synchronization only occurs on `restoring` publication. Ordinary preset application never updates the host-facing cache from the applied mapping/value.
   - **Impact/evidence:** Actual output is **0.125**, and the applied core slot is **0.515625**, while `AudioProcessorParameter::getValue()` remains **0.53125** (the old unity gain). With no custom editor, the host parameter view is the available control surface and displays the wrong audible setting; host parameter reads/automation capture also see that old value. The native state codec canonicalizes occupied values, so this repro does **not** claim chunk corruption.
   - **Required correction:** Synchronize host-visible occupied slots with successful actual preset application, without reverting newer host automation, replaying stale values into a newly adopted mapping, or doing allocations/host notifications in the audio callback. Regress cache/core/audio agreement and concurrent newer-host-write ordering.

### Minor (Nice to Have)

None raised. Delivery documentation is still being completed by the executor, so stale roadmap/entrypoint prose is not presented as a finished-delivery defect.

## Verification and evidence

- Initial and final integrity checks: all **38/38** named source hashes match `.superpowers/m4/final-review-source.json`; independently regenerated full named-file baseline diff exactly matches `.superpowers/m4/final-review.patch`. All 12 helper review hashes remain unchanged; the six Task 1 reviewed source hashes also match the supplied/current manifest. No Git commands or checkout mutations were used.
- Read the actual latest processor log (**14 cases, 0 failures**) and actual bridge log (**4 cases, 0 failures**), and checked **26/26** archived resume command log SHA256 values. These successes cover their named scenarios, not the newly reproduced transitions. The final-core manifest reports four configurations and exit 0 with no source drift; its stale M0–M3 scope label is not treated as a new M4 host claim. No whole suite or matrix was rerun by this reviewer.
- Built only `outputs/validation/m4-2026-11-08/final-review/lifecycle-probe.cpp`, reusing the already built actual processor/Standalone/core/JUCE objects and libraries. **Compile exit 0; link exit 0; focused probe exit 1, five failed checks across the four issues above.** Both prepare variants belong to finding 1. No product source, test suite source, original build input, or existing binary was rebuilt/edited by the reviewer.
- Focused probe input: generated constant 0.25 stereo float input, 128-frame blocks; source/restoring processor at 48 kHz; reprepare at 96 kHz; saved Gain 0.5 via normalized slot 0.515625; exact expectations use 1e-6 sample tolerance. Standalone layout transition uses 48 kHz/128 frames. These are actual Utility processing results, not simulated device results.
- Exact argv/cwd/output/exit are in `outputs/validation/m4-2026-11-08/final-review/probe-results.json`; source/binary and 41 linked production/JUCE object/library hashes, baseline equivalence, source hashes, and resume-log integrity are in `final-review/integrity.json`. `run-probe.py` and `check-integrity.py` preserve the repeatable commands. The Python orchestration exits 0 after recording a failing child; the child **probe exit 1** is the authoritative behavior result.
- Existing-object reuse binds the reproduction to the retained build inputs/binaries and their hashes. It is not a claim of a fresh independent rebuild of every linked source. No network, installation, devices, DAW, GUI, subagents, or implementation fixes were performed.

## Recommendations

Make one focused correction pass with behavior regressions for these state-transition failures, then run affected actual processor/bridge checks and update source/artifact evidence. Recheck the full specification after changing the gate/cache lifecycle: simply clearing a gate early or restoring every cached value can reintroduce stale first output and overwrite newer host automation. Keep ordinary presets, explicit DAW restores, and recovery drafts distinct.

## Declined to judge

- **Real Logic AU and Cubase VST3 acceptance:** actual DAW authorization/environment and host-specific tests are outside this internal review; compiled bundles do not prove them.
- **Native VST3 offline render/state roundtrip:** still under executor diagnosis; latest reported staged probe finds one type then stalls in `createInstanceFromDescription`. No native-format pass inferred from the direct processor tests, and no root-cause verdict assigned while the executor investigates host initialization.
- **AU offline instantiation/render/state roundtrip:** no completed evidence supplied; AU build/identity is not an offline host execution pass.
- **Physical CoreAudio streaming, device permissions, hot-plug/reconnect behavior and driver failure qualification:** no real device was opened in this review. Native source stop/callback ordering was read for integration context; that does not certify hardware behavior.
- **Native-driver lock freedom, arbitrary private/system allocator interception, callback deadlines, dropout distribution, end-to-end latency and peak memory:** allocation/guard tests cover the stated application paths only; project rulings explicitly exclude these broader proofs.
- **Desktop Release/ASan/TSan completion and configuration-wide approval:** executor checks are not all complete; core matrix success is not desktop sanitizer evidence. The executor subsequently reported that the Release all-target build fails for macOS deployment 14 because unchanged renderer float parsing uses `std::from_chars`, available only at macOS 26 in this toolchain. `tools/render/main.cpp` and `tools/render/rig_io.cpp` are outside the frozen 38-file review; the executor owns a strict classic-locale parser correction and CLI regressions. This report does not re-review the M1 renderer or mark the Release preset passed. The reviewer ran only the focused existing-object reproduction.
- **Final rebuilt Standalone visual appearance:** earlier GUI observation is recorded, but the ASCII-label fix's visual recheck is pending; reviewer was prohibited from GUI work. Startup/Apply settings source and headless/bridge evidence do not prove final pixels.
- **Final M4 documentation/host checklists/verification entrypoint delivery:** Task 5 documentation and concrete host acceptance material remain executor-owned, unfinished work; no claim that the full implementation plan is already delivered.
- **Whole unchanged M3 correctness:** prior independently reviewed baseline is retained; unchanged code was read only at service, commit, control-capacity and state boundaries needed for this integration. No new whole-core audit is implied.
- **Recovery drafts becoming audible automatically:** intentionally disallowed by the approved design; their nonapplication is correct, not missing functionality. Finding 1 concerns explicit accepted restoration intent, not autoapplying a draft.
- **Saving host writes that have not reached an audio-applied core frame:** the approved coherent applied-state policy intentionally saves the actually applied occupied values; this review does not redefine that contract as “latest cache always wins.” Finding 4 concerns the opposite direction: an already applied preset absent from the host-visible cache.
- **Automatic routing adaptation of arbitrary custom Rigs:** explicitly unavailable endpoints must reject; finding 3 is limited to the internally generated default Rig, not automatic custom-routing inference.
- **Concurrent prepare/release/destruction with callbacks still running, multiple concurrent audio consumers, malformed host buffers violating JUCE's channel contract, and partial cross-frame buffer overlaps:** excluded by documented caller ownership/buffer contracts. Tested lifecycle findings use valid stopped/joined ordering and supported layouts.
- **Wait-free arbitrary multi-writer host atomics and version-wrap stress beyond the fixed 32-bit dirty-version cycle:** packed values are demonstrably lock-free on this target, but no wait-free contention bound or billions-of-updates stress is claimed. No plausible observed failure was established here.
- **Sample-accurate host automation, tempo-driven production DSP, real Amp/Cab, MIDI features, seamless graph/tail transitions, full editor and hardware platform completeness:** explicitly outside the Utility thin-adapter scope.
- **Windows/x64, other macOS versions, universal builds and broader compiler support:** this review and retained artifacts target current macOS arm64 only.
- **Distribution licensing entitlement, registered release identifiers, notarization/signing, plugin installation and publication:** private development artifacts only; none of these external release decisions are authorized or established by this review.
- **Independent online verification of JUCE provenance or complete third-party-source audit:** source lock/acquisition records and unchanged helper-reviewed gate are used; no network or dependency re-download was performed.

## Assessment

**Spec compliance:** **FAIL for the implemented subset pending fixes** — accepted restoration can produce stale sound across a valid lifecycle boundary, and a normal subsequent preset can leave permanent mute. The internal adapter is also incomplete in same-instance default layout changes and host parameter cache coherence.

**Task quality:** **With fixes** — the separation, RT boundary, actual audio tests and evidence discipline are sound, but tests currently isolate happy paths and miss consequential combinations of already supported operations.

**Ready to merge / accept this subset? No.** Fix the four reproduced issues and obtain affected fresh verification. Full M4 remains explicitly incomplete regardless of these fixes until its actual host-specific acceptance requirements are met.

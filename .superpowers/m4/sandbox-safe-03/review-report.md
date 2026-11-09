# Scoped addendum: current Utility AU sandbox declaration

Reviewed only `adapters/juce/CMakeLists.txt:16`, adding `AU_SANDBOX_SAFE TRUE`, against the current Utility adapter and M4 requirements. The prior five-file review is unchanged. This review performed read-only inspection and wrote only this addendum; it ran no builds, configure, tests, GUI, installation, device, or network actions.

## Strengths

- The diff is exactly the one-line insertion. The before SHA256 matches the supplied baseline (`794968866ebf9a44171f71f77572f6d12b8f1231ec297dca291c2ae1a99bf10e`); the after SHA256 (`448fb1c3966bdcfd8f960cb3d73df0ed9e7b9c48aa07939cfd38762bd06d7289`) matches the frozen sandbox-safe-03 matrix manifest.
- This is a supported capability declaration. The local SDK's `AudioComponent.h:98-128` defines `sandboxSafe` as allowing direct loading into a sandboxed process, with curtailed filesystem/device/network/IPC access. Locked JUCE's `docs/CMake API.md:619` documents the option, default FALSE. Its `juce_PlistOptions.cpp:342` emits `sandboxSafe=true` instead of the default `resourceUsage` claims for network and all-file access. This adds no entitlement, OS permission, or security-setting change. All four generated AU plists contain `sandboxSafe:true` and no `resourceUsage` dictionary.
- The current AU creates `BesselProcessor`, parameters and in-memory Utility state; it has no custom editor, device opening, networking, subprocess, or privileged-resource dependency. Device backend construction belongs to the separately linked Standalone support target, not the AU. Browser/CURL are disabled. Utility DSP uses host-provided buffers. Host state save encodes into a memory block; no production adapter path calls `atomicSave()`.
- The optional asset validation path is explicit rather than assumed sandbox access: `state_codec.cpp:574` checks `ifstream`, returns `asset.missing` on denial and `asset.hash` on read failure. Processor preflight runs outside audio processing and before state/preset publication. Running state/load rejection preserves the current sound; the existing behavioral test exercises the same unreadable-file branch. More precisely, a later failed `prepareToPlay()` shuts down to diagnostic/safe silence, so preservation of old sound must not be promised for every lifecycle failure.

## Issues

### Critical (Must Fix)

None found for this declaration and the current Utility scope.

### Important (Should Fix)

No supported blocking code finding. The forced-remote audio defect remains unresolved; the metadata change does not repair that path.

### Minor (Nice to Have)

None requiring correction.

## Recommendations

Retain this qualification boundary when adding Amp/Cab, external assets, licensing, editors or other resource consumers. Such changes need their own sandbox-access and failure-path review. Before attributing a Logic improvement to this declaration, record its actual loading mode and rerun first/repeated exports with the installed artifact.

## Evidence inspected

The installed-mode helper explicitly requests local/remote instantiation and checks `kAudioUnitProperty_LoadedOutOfProcess`; retained logs show four local instances at 0 and PASS, versus four remote instances at 1 followed by an audio failure. These establish the reported process-boundary distinction, not that the new flag forces a particular host choice. The sandbox-safe-03 matrix records four 26/26 CTest passes with zero exit code and no source drift; all twelve command-log hashes match. These are inspected executor results, not independently rerun execution.

## Declined to judge

- Whether Logic selects in-process loading after installation, and whether its first/repeated exports then pass: requires the separately authorized actual-host rerun; metadata alone proves neither.
- Correctness of forced-remote rendering: its retained failure remains an open limitation, outside this one-line declaration's mechanism.
- Future external-resource functionality, arbitrary sandbox profiles, Cubase/devices, distribution readiness and full M4 acceptance: not qualified by the current memory-based Utility implementation or these checks.

## Assessment

**Ready to merge? Yes, for the current internal Utility AU capability declaration.**

The declaration is consistent with the inspected production access paths and does not expand OS permissions. No blocking defect is supported by this change; actual Logic acceptance and forced-remote correctness remain separate unresolved judgments.

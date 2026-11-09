# AU negotiated-layout review 05

Read-only review of `cmake/BesselAuCompatibility.cmake` and `tests/desktop/au_format_probe.cpp` against the exact `host-breadth-05/*.before` copies. No Git metadata exists. No production/build inputs, UI, devices, installation, or network were changed or exercised by this reviewer.

## Strengths and safety reasoning

- The generated wrapper calls the existing `syncProcessorWithAudioUnit()` after superclass AU dictionary validation and before processor state restoration. The original JUCE `Initialize()` uses the same routine before preparation. That routine gathers all negotiated main/aux bus layouts, validates tag/channel consistency, applies the complete supported layout, and updates total channel counts. It does not infer buses from the saved Rig.
- `!IsInitialized()` excludes the newly added synchronization from initialized/running restores. `BesselProcessor::setStateInformation()` decodes and preflights the candidate before publishing or replacing configured state; with an existing engine it retains the running `x.layout`. Missing main outputs, unavailable aux ports, bad assets, and malformed core state therefore retain that existing rejection path. Invalid core payloads before initialization may synchronize host-negotiated processor buses first; this is consistent with the next `Initialize()` and does not authorize a Rig-selected running-layout change.
- The Release generated wrapper has exactly two logical differences from locked JUCE: the retained live/offline `ResetRenderTime()` insertion and this guarded synchronization. It does not modify the locked dependency. Unique-site counting currently succeeds at the intended restore site.
- The new native mono regression saves a settled half-gain mono instance at 48 kHz, restores before initialization into a fresh 96 kHz mono AU, and compares every sample starting with its first rendered block. Unity fallback would fail. The preserved original RED exits 1 at this assertion; the rebuilt GREEN exits 0.

## Issues

### Critical

None found.

### Important

None found in the reviewed change.

### Minor

1. **Read back rejected state identity/layout in the negative native case.** `tests/desktop/au_format_probe.cpp:249–255` verifies preserved stereo samples, but the existing stereo state and rejected mono candidate both use half gain, and the AU callback's success status cannot establish core acceptance/rejection (`setStateInformation` returns void). This is useful audible protection, but it does not independently prove the saved Rig stayed unchanged. Read input/output stream formats before/after and decode a post-restore ClassInfo to verify the original stereo Rig remains; using distinct candidate/current gains would further distinguish accidental adoption. The current source guard and processor preflight provide the safety argument; this is an evidence-strengthening recommendation, not an observed production failure.

## Evidence inspected or run

- Ran `python3 tools/dependencies/verify-juce.py build/dependencies/JUCE-d60b7a78030661574a615b586d9325ba7a7fa7dd`: exit 0, 5,194 files, exact locked tree SHA-256 `7f405694fc46c102722c05cc1c0ea8152d5a0bfecdf7fc703b0a35dcb4ded9ae`.
- Independently compared the generated Release wrapper to locked source with normalized newlines; only the two insertions above are present.
- Inspected `logic-fixes/host-breadth-05-mono-restore-{red,green}.{log,json}`: original failure and successful corrected first-block test.
- Inspected `host-breadth-05/full-matrix/verification.json`, all four CTest logs, and command records: Debug/Release/ASan/TSan configure/build/test exit 0; each CTest log reports 26/26 passed; recorded source drift is empty.
- Inspected `logic-fixes/host-breadth-05-native-{debug,release,asan,tsan}.{log,json}`: all exit 0 with the added native mono/rejected-running-restore scenario. These are coordinator-run results, not reviewer reruns.
- Current reviewed SHA-256: CMake `4e0d4cbcfa0950d0a07eca976a94b0236bb94fd3a8df0d16dc8723a39f57fcde`; probe `b2b2f7097a31a4446b18e15defb3cdc110a740e8b6d7cce3308c6c50b300b1b9`.

## Limitations and declined-to-judge items

- Native aux restoration was assessed through the common all-bus synchronization path and existing processor/core tests. The reviewed permanent native probe adds mono only; it does not independently establish native aux 1/2-channel save/reopen coverage.
- Actual Logic save/reopen, repeated export, sidechain routing, automation, and latency compensation remain outside this two-file source review and need their own host evidence. Native probe success does not complete those requirements or M4.
- No concurrent host callback/state-restoration stress run was performed; existing external lifecycle/serialization requirements still apply.

## Assessment

Ready for the next bounded validation step. No blocking finding in these two changes; the mono failure has a real audio regression and the initialized-layout boundary is explicit. This is not a full milestone or actual-host acceptance conclusion.

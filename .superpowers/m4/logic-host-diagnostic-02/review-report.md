# Scoped review: parameter text precision and AU render epochs

Reviewed the five-file `changes.patch` against the M4 adapter design and implementation plan. This checkout has no Git metadata; the review range is the supplied before/after snapshots, not invented commits. No builds, configuration, tests, installation, GUI, DAW, device, or network actions were performed by this reviewer. The only write is this report.

## Strengths

- Provenance checks passed: all existing before files match the prior `outputs/validation/m4-2026-11-09/logic-fixes/full-matrix/source-manifest.json`; every after file matches `identity.json` and the cache-fix-02 matrix source manifest. `BesselProcessor.cpp` is byte-identical to its reviewed baseline (`30b2535cf13679e0934c6e09b5139ccb0486928ad67aef8be01fa7389bc3b6ab`), with no temporary callback trace added.
- The locked JUCE directory remains immutable: independently recomputed 5,194-file fingerprint `7f405694fc46c102722c05cc1c0ea8152d5a0bfecdf7fc703b0a35dcb4ded9ae` matches the lock. Dependency verification precedes the compatibility include. The patch-site guard fails before scheduling generated output or changing source selection.
- `cmake/BesselAuCompatibility.cmake:13` inserts only `ResetRenderTime()` into the existing changed-mode callback-lock branch, after `setNonRealtime()` and before the existing reprepare. `AUBase::NeedsToRender()` compares sample time alone; invalidating that timestamp therefore addresses the demonstrated live/offline frame-zero cache collision. Repeating the same mode leaves caching intact. The new call changes timestamp metadata, adds no audio consumer, and preserves the externally stopped lifecycle requirement; the callback lock alone is not a substitute for that requirement.
- In all four configured build trees, generated AU text equals the normalized locked original plus the intended insertion (generated SHA256 `5e676d29dc00051036126bc69d0e93ec97b1bb0a11c09ff199649e8298611a12`). Their `build.make` files compile the generated client exactly once, omit the original AU_1 object, and retain original AU_2. Desktop remains opt-in and defaults OFF.
- `HostParameter.cpp:36` retains normalized parameter semantics and maximum-length handling while preserving the tested gain values through native display-text conversion. Trimming retains valid endpoint strings. The processor regression checks actual audio after round-trip; the native probe exercises public AU text APIs, state restore, and first-block samples at repeated frame zero in both mode directions, rather than checking implementation text.

## Issues

### Critical (Must Fix)

None found in the scoped change.

### Important (Should Fix)

None found in the scoped change. Real Logic acceptance remains failed as described below; this verdict does not close that issue.

### Minor (Nice to Have)

No corrective finding.

## Recommendations

When next extending `tests/desktop/au_format_probe.cpp:196`, add an unchanged-mode, same-timestamp replay assertion to preserve the complementary AU cache behavior mechanically. The present condition preserves it by inspection, but the new regression directly covers mode changes only.

## Evidence inspected

The retained precision RED has 25 cases / 1 failure, with output `0.2496` instead of `0.25`; the native text round-trip RED also fails. The native mode-boundary RED fails audio, while the public-reset control and patched native run pass. The cache-fix-02 matrix contains four 26/26 CTest passes, exit code zero and no source drift; all twelve recorded command-log hashes match. Its separate native AU matrix records four successful runs of the extended probe. These are inspected executor results, not independently rerun tests.

## Declined to judge

- Final Logic bounce correctness and its remaining root cause: the reopened and repeated unpadded comparison logs both report `passed:false`, max error `0.125` against `1e-6`; the parent additionally reports a first-export fade and repeated-export silence. Native AU passes cannot establish the complete Logic path, and DAW execution is outside this review. This remains a blocker to Logic/M4 acceptance, without attributing an unsupported cause to these five files.
- Concurrent mode changes during an active render: the specified contract requires externally stopped callbacks; this patch does not establish support for violating that lifecycle.
- Cubase, physical devices, real-time deadlines, distribution readiness and full M4 completion: outside the scoped fix and without acceptance evidence here.

## Assessment

**Ready to merge? Yes, for this scoped internal compatibility fix.**

The source changes address the demonstrated native parameter precision and cross-mode timestamp-cache defects without changing core ownership or the locked dependency. There is no blocking code finding in this patch; the failed real Logic exports still prevent a host-correctness or full-M4 completion claim.

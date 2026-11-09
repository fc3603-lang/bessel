# Logic-discovered host fixes: code review

## Scope and identity

Read-only review of the four files in `changes.patch`: `adapters/juce/BesselProcessor.cpp`, `adapters/juce/HostParameter.cpp`, `tests/desktop/juce_processor_test.cpp`, and `tests/desktop/au_format_probe.cpp`. Adjacent processor publication/lifecycle code, host parameter atomics, bus/clock mapping, realtime engine commit/control paths, RuntimePlan segmentation/input staging, Utility implementations, and locked JUCE AU/parameter code were inspected as needed.

There is no Git range in this workspace. I independently recomputed all four reconstructed-before and current-after SHA-256 hashes: every value matches `identity.json`. Recomputing the unified diff from those files produces exactly `changes.patch`. The parent reports that each before file also matches the prior delivery manifest; I did not independently reconstruct that earlier delivery.

This review made no product/build-input changes and executed no builds, tests, probes, installation, GUI, DAW, device, or network actions. The only written file is this report.

## Strengths

- `HostParameter.cpp:35-38` follows the locked JUCE default float-parameter convention precisely: nonpositive length means unlimited text; positive truncation keeps the prior behavior. The locked AU wrapper actually calls `getText(..., 0)` at `juce_audio_plugin_client_AU_1.mm:708`, so this repairs the observed API mismatch directly.
- `BesselProcessor.cpp:374-392` confines the additional processing to a nonzero offline callback with a published, non-preparing gate. It uses fixed stack storage and the sole audio consumer. The real input pointers are not passed to the preroll, and only the real render calls `HostClock::resolve`.
- Gate clearing requires both the expected applied request ID and a successful CAS. A concurrent publisher changing the gate to `preparing` cannot be mistaken for completion of the older restore. The publication path stores `preparing` and waits for `processing` to end before changing restore baselines/cache values. The acquire gate read/CAS and release publication retain the baseline visibility needed by the relaxed baseline loads.
- Resetting `consumed` to the restoration baseline before scanning snapshots preserves writes newer than that baseline: they are delivered to the real block. An unchanged restored cache is not incorrectly replayed over an adopted preset map. A superseding preset still owns the published request ID through the existing protect path; an unsuccessful CAS leaves the callback's mute protection in place.
- The 128-frame scratch render exceeds the only current parameter ramp length (Utility gain: 64 frames). RuntimePlan stages external inputs before touching aliased outputs and segments by the prepared maximum block size, so the scratch aliases remain valid even when the prepared block capacity is below 128. Utility delay and alignment histories start at zero; advancing them with zero input changes their cursor but does not remove or shift actual host-input samples. This conclusion applies to the current Utility implementation.
- The processor regression checks every sample in the first host block at lengths 1, 17, 128, and 1024, and checks callback allocation/free counts. The native AU probe adds an actual parameter-string property query and initialize-then-offline-restore order. These exercise the discovered failures through observable behavior rather than testing implementation text.

## Issues

### Critical (must fix)

None found in this diff.

### Important (should fix)

None found in this diff.

### Minor (nice to have)

None filed. The optional coverage recommendation below is not evidence of a functional defect.

## Evidence inspected

These are parent-produced execution records, inspected rather than independently rerun:

- `logic-regressions-behavior-red-20261109T041808897069.log`: 20 cases, two failures, specifically unlimited-length parameter text and first offline restored output (expected 0.125, actual 0 at tolerance 1e-6). The command ledger records exit 1.
- `logic-regressions-green-20261109T041936661762.log`: 20 cases, zero failures. The command ledger records exit 0.
- `au-parameter-text-red.log` / `.json`: native property query against the original installed AU reports blank parameter text, exit 1.
- `au-text-offline-first-block-green.log` / `.json`: native probe against the staged Debug AU records success and exit 0, including the new text/late-offline-restore assertions in the reviewed source.

All files above are under `outputs/validation/m4-2026-11-09/logic-fixes/`. The parent owns the full desktop matrix and its result assessment; I have not inferred a completed matrix result from the existence of its output files.

## Recommendations

Proceed with the parent's current matrix and receipt-bound actual Logic rerun. Keep the 1e-6 audio criterion and use exact parameter text entry for the half-gain case. The previously reported slider quantization (0.124800205 output) is distinct from the blank-text bug and does not justify changing the threshold.

As a future small regression extension, exercise the existing later-host-write, preset-supersession, and concurrent-restore scenarios with `setNonRealtime(true)` as well, and prepare one case with capacity below 128. The current new regression establishes the precise reported first-block defect; the other offline interleavings were assessed from source in this review, not independently executed.

## Declined to judge

- Actual post-update Logic project behavior and WAV exports: the parent reports that the receipt-matching installed artifact rerun is still pending; native AU evidence does not complete that host acceptance.
- Full M4 acceptance, Cubase, real devices, and standalone GUI operation: outside this four-file fix review and not executed here.
- Arbitrary future Amp/Cab/LFO warmup, saved runtime histories, or non-Utility tail behavior: those algorithms are not implemented by this change, so the fixed silence preroll is not evidence for them.
- Device deadlines, dropout rates, and uninstrumented system allocation behavior: no performance/device execution was authorized for this reviewer.
- Unchanged general core queue-capacity/rejection policies: this review followed the relevant commit and supersession contracts but did not perform a separate baseline-wide lifecycle audit.

## Assessment

**Ready to merge? Yes, for the scoped code review.** No supported blocking defect was found in the identified diff; the text fix matches JUCE's contract and the offline preroll preserves current Utility first-input behavior while retaining gate/version safeguards.

**Acceptance status:** ready to continue the remaining verification, not a declaration of completed M4 or Logic acceptance. The parent's full matrix assessment and actual updated-artifact Logic exports remain separate requirements. There is no independent execution claim from this review.

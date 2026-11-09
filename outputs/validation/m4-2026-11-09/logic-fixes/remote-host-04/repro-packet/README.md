# Same-time AU reset: local reproduction packet

Local evidence only; nothing in this packet has been sent to Apple or uploaded. It uses synthetic owned audio. No playback, audio device, system setting, SIP change or extra installation is required. The native source depends only on Apple's frameworks; it does not link or instantiate BESSEL/JUCE.

## Native reproduction

```sh
clang++ -std=c++20 -fblocks apple-only-reset-repro.mm -framework AudioToolbox -framework CoreFoundation -o apple-only-reset-repro
./apple-only-reset-repro local reset sample
./apple-only-reset-repro remote reset sample
./apple-only-reset-repro remote reinitialize sample
./apple-only-reset-repro remote reset host
```

The program finds exactly the system Apple SampleDelay AU, requests and reads back its actual process mode, sets stereo noninterleaved float32 at 48 kHz / 128 frames and zero delay. It renders silence at sampleTime=0, calls Reset (or fully Uninitialize/Initialize), then renders new input .25 at sampleTime=0. Input amplitude and callback count are atomic. It checks every output sample, not just the printed first sample.

Observed on the environment recorded in manifest.json:

| Case | Actual mode | New output | Input pulls | Exit |
| --- | --- | --- | --- | --- |
| local / Reset / sampleTime | 0 | .25 | 1→2 | 0 |
| remote / Reset / sampleTime | 1 | old 0 | 1→1 | 1 |
| remote / Uninitialize+Initialize / sampleTime | 1 | .25 | 1→2 | 0 |
| remote / Reset / sampleTime+different valid hostTime | 1 | old 0 | 1→1 | 1 |

Exit 1 is a retained failed audio check, not a passing acceptance test. Executor uses a 20-second owned-process bound and records cleanup. Earlier SampleDelay controls attempted OfflineRender and returned -10879 because that property is unsupported; the final Apple-only source does not use it. Those earlier failures are retained separately in the workspace and do not establish an audio result.

## Actual Logic control

Logic Pro 11.2 / 6306, native arm64, macOS version/build in manifest.json. A one-track stereo project routes directly to Stereo Out at 0 dB. Input is the included 1-second float32 .25 WAV. Insert Audio Units > Apple > AUSampleDelay > Stereo, zero sample delay. Bounce WAVE, float32, 48 kHz, interleaved, offline, normalization off, no dither/tail, from 1 1 1 1 to 1 3 1 1 at 120 BPM.

First export `logic-apple-au-first-48k.wav` matches the independent unity reference exactly. Second export `logic-apple-au-repeat-48k.wav` has first 1024 frames zero and then .25; maxAbsError=.25. BESSEL's exact half control also first passes and repeats with first1024zero; maxAbsError=.125. Its reopen-without-editor half export passes. All use the predeclared 1e-6 threshold; no omitted first block, forced warmup or relaxed tolerance.

This reproduces the symptom with a system AU and points to the host/process boundary. It does not identify the private framework implementation responsible, prove all AU hosts fail, or qualify full BESSEL M4. The later 96 kHz BESSEL constant first/repeat controls passed in their particular project and are documented in the project report; they do not erase the 48 kHz failure.

## Relevant primary documentation

- Apple's [out-of-process AU debugging overview](https://developer.apple.com/documentation/audiotoolbox/debugging-out-of-process-audio-units-on-apple-silicon) describes process selection by architecture or host preference. This work does not use its debugger/SIP procedure.
- Apple's [Audio Components and the Application Sandbox](https://developer.apple.com/library/archive/technotes/tn2247/_index.html) describes sandboxSafe as a capability declaration. It does not promise a host will choose in-process execution.
- The local macOS SDK AUComponent.h documents AudioUnitReset as clearing render state. The packet records the difference between Reset and full lifecycle reconstruction without treating reconstruction as proof that repeated normal bounce is fixed.

The packet contains the source, actual logs/results, environment and audio hashes. Original full CLI command records and Logic projects remain under the BESSEL workspace's outputs/validation/m4-2026-11-09; this packet is deliberately a focused reproduction rather than a full workspace or conversation export.

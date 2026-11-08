# M0/M1 core report

Implemented and verified offline core subset V01/V02/V03/V08. No Git repository was created and no commit was made. No sound device, speaker, network, publishing or plugin installation was used.

## Owned files

- `src/engine/core.cpp`: registry-driven non-realtime DAG compile, structured diagnostics, budgets, stable IDs, port/kind/channel checks, audio/sidechain cycles, per-instance buffers, alignment, synchronous failure preservation, prepared runtime and Engine lifecycle.
- `src/modules/utility/modules.cpp`: input/output/gain/split/merge/mono_to_stereo/stereo_to_mono/delay/latency built-ins. Stereo to mono is `(L+R)/2` (half each input before addition to avoid unnecessary intermediate overflow); Merge uses the two independent `mixGains`, including negative values.
- `tests/support/test_modules.hpp`: test-only square processor and sidechain pass-through processor, graph/audio helpers. No `test.square` built-in.
- `tests/unit/{graph,block,latency,parameter}_test.cpp`: 18 tests, plus integration with controller-owned 7 smoke/process tests, 25 total registered tests at this checkpoint.

No public headers, CMake, tools or README were changed by this worker.

## Red evidence

Initial linkable implementation was an explicit rejection/silence stub. After adding tests:

```sh
clang++ -std=c++20 -Iinclude -Itests src/engine/core.cpp src/modules/utility/modules.cpp tests/test_main.cpp tests/unit/smoke_test.cpp tests/unit/graph_test.cpp tests/unit/block_test.cpp tests/unit/latency_test.cpp tests/unit/parameter_test.cpp -o /tmp/bessel-core-red
/tmp/bessel-core-red
```

Compile exit 0; executable exit 1, 19 cases / 18 failures. Log `outputs/validation/m0-m1-2026-11-06/core-red.log`. The generic invalid-graph test already passed the rejection stub; the remaining cases failed on actual load/audio behavior, including all smoke tests.

Added ordinary audio-output to explicit sidechain-input semantics after controller clarification. Built the current implementation and ran:

```sh
/tmp/bessel-core-sidechain --case graph_audio_source_can_feed_explicit_sidechain_input
```

Exit 1 / one expected load rejection, saved `core-sidechain-red.log`, before implementing the compatible source-kind rule.

The first full implementation run crashed on mono_to_stereo. ASan localized an unconditional input channel 1 access before selecting the mono source; the preexisting channel-conversion test reproduced this. Source selection was corrected to channel 0 for mono-to-stereo before indexing. Later full sanitizer runs passed.

## Green commands and results

All paths below are relative to the repository.

```sh
cmake -S . -B build/core-worker -DCMAKE_BUILD_TYPE=Debug
cmake --build build/core-worker -j 2
build/core-worker/bin/bessel_core_tests
ctest --test-dir build/core-worker --output-on-failure
```

Each command exit 0. Full direct suite: **25 cases, 0 failures** (`core-green.log`). CTest: **7/7 passed**, including the offline CLI integration (`core-ctest.log`). Configure/build logs are `core-cmake-configure.log` and `core-cmake-build.log` in the same validation output directory.

```sh
clang++ -std=c++20 -fsanitize=address,undefined -g -Iinclude -Itests src/engine/core.cpp src/modules/utility/modules.cpp tests/test_main.cpp tests/unit/*.cpp -o /tmp/bessel-core-asan
/tmp/bessel-core-asan
```

Compile and executable exit 0; **25 cases, 0 failures**, no ASan/UBSan findings (`core-asan.log`). Controller owns final independent Debug/Release/ASan+UBSan/TSan configurations and source hash evidence.

## Behavior exercised

- Noncommuting Gain then Square = 4x² vs Square then Gain = 2x², stable layout/node reordering, test-only module exclusion from built-ins.
- Split/Merge independent gains and polarity, disconnected silence, explicit mono/stereo conversion, four marker routes and shared input endpoints, overlapping output endpoint rejection.
- Duplicate/empty IDs, unsupported factories, missing nodes/wrong-direction ports, duplicate incoming connections, bad channels/kinds, audio and sidechain cycles; ordinary audio signal may enter a sidechain input only through an explicit sidechain connection.
- Device node/connection/delay/sample budgets; exact 1280-sample identity allocation boundary; oversized user delay rejected before a custom factory is invoked.
- 17-frame algorithm latency aligned at converging inputs and final outputs; intentional 240-frame Delay at 48 kHz preserved (parallel impulse remains at 17 and 257); independent delay history, failed reload preserves existing history, reset clears it.
- 44.1/48/96 kHz, blocks 0/1/31/32/64/127/128/256/257/512/1024/4097 and variable sequence, tolerance 1e-6. Oversized calls are segmented into prepared storage.
- Gain events at exact boundaries and at frame 4096; invalid/unknown/nonfinite/descending/out-of-range events counted individually. Invalid events are ignored; the maximum previously seen offset is an ordering watermark, so later descending events are also ignored. Equal offsets retain input order. Zero-frame calls consume no events and advance no history/statistics.
- Input NaN/Inf zeroing and counters; internal nonfinite output zeroing before routing and counters. Controller's allocation/deallocation probe, alias permutation and absent/null input tests all pass.
- Prepare rejects invalid/nonfinite rates and zero/oversized capacities before mutating old state; valid prepare resets plan/history/stats. Reset clears history/stats while preserving parameter values and graph.

## Limits

- Engine load/prepare/reset are non-realtime and must not race process. No M2 publication/queue/concurrency or asynchronous retirement was implemented.
- Effective prepare limits: finite sample rate `(0, 768000]`, max block frames `[1, 1048576]`, channels `[1, 64]`; device input/output channels must fit the prepared capacity. Graph ports/nodes explicitly use mono or stereo; conversion is via dedicated modules.
- Ring sizes from NodeSpec are checked before factories. All graph-owned port/staging and alignment allocations are budgeted before allocation. User-supplied ModuleFactory/Processor private allocations and realtime behavior remain the caller's responsibility; the fixed public API provides no generic accounting of arbitrary injected processors.
- Process supports exact planar input/output aliases including permutations; partial/offset overlaps are outside the public contract. Caller output pointers must be non-null. Invalid nonzero blocks are silenced where pointers are valid and increment invalidBlocks.
- No performance deadline, real device, plugin host, subjective tone, M2 concurrency or arbitrary third-party allocator/lock freedom claim is made. TSan result is supplied by the controller.

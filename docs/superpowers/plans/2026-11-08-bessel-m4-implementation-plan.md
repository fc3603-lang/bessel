# BESSEL M4 Thin Adapter Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans task-by-task. Preserve existing tested code and record rulings in .superpowers/m4/progress.md.

**Goal:** Build isolated AUv2/VST3/custom default-device-off Standalone using the actual M3 core, with host-neutral contracts and editorless offline restoration evidence.
**Architecture:** Standard-library host value/bus/clock contracts feed RealtimeEngine; JUCE owns only format/parameter/state bridges. Custom Standalone owns device lifetime, not JUCE's auto-opening wrapper.
**Tech Stack:** C++20/CMake, JUCE9.0.5 commit d60b7a78030661574a615b586d9325ba7a7fa7dd, bundled VST3 SDK3.8.0, Apple SDK26.2. Core tests remain JUCE-free.
**Spec:** docs/superpowers/specs/2026-11-08-bessel-m4-adapter-design.md; existing roadmap M4 and core contracts.

## Global Constraints

No Git metadata: preserve M3 hash baseline, never invent commits/worktrees. Independent owned paths; source frozen during builds. Desktop dependency opt-in, no implicit network/installation. Products stay under build. No actual DAW/device operations without their specific authority. Internal development artifacts, no external distribution licence conclusion. Keep real Amp/Cab/UI/seamless/device deadlines explicitly unsupported.

## Review Focus

- Host callbacks can be audio-thread callbacks; no non-RT mutex/string/codec call from parameter setValue or process. Task1/3 guards exercise actual callback chain.
- Restore may precede prepare or occur without editor; first output must be saved sound or silence until ready, never stale default. Task3 process tests cover both orderings.
- Stale host parameter caches must not overwrite restored mapping/value; invalid orphan slots remain nonowners. Task1/3 actual audio and state checks.
- In-place mono/stereo plus optional aux must preserve inputs and explicit logical endpoints. Task2/3 buffers compared against known values.
- Reprepare/close and getState during Preparing must not mix specs/generations, release on audio, or apply recoveryDraft. Task3 concurrency/failure/first-block tests.

### Task 1: real-time host values and audio commit identity

Files: modify include/bessel/engine/{engine,realtime_engine}.hpp, include/bessel/control/control_runtime.hpp, src/{engine/realtime_engine,control/control_runtime}.cpp; create tests/unit/host_control_test.cpp. Root adds core_host_control CTest once before worker builds.
Interfaces: HostValueEvent{uint32_t slot;float normalizedValue}; HostValueOutcome{applied,unbound,rejected}; PreparedControl::applyHostValue(HostValueEvent) noexcept; RealtimeOptions.maxHostEvents256; trailing process span; AudioAppliedSnapshot{uint64_t requestId,generation,controlRevision;uint32_t latencyFrames,tailFrames}; RealtimeEngine::audioApplied()const noexcept audio-thread-only.
- [ ] Write tests for actual Gain Host override/ramp, invalid/unbound/retained invalid slots, finite/range/exhaustion, generation commit ordering, maxHostEvents/zero/stop and audioApplied metadata. Preserve original M3 calls.
- [ ] Build linkable rejecting stubs, run --group host_control, retain genuine behavior red.
- [ ] Implement bounded audio-only host update after graph commit before takeEvents, leave lastSequence/nonRT receipts unchanged; count rejected/excess events, unbound is safe no-op.
- [ ] Run host_control and full Debug CTest, actual AllocationProbe around process+audioApplied; save commands/logs/hashes. Independent scoped review if this settles before Task3.

### Task 2: dependency lock and host-neutral bus/clock contract

Files: root owns third_party/manifest.json, third_party/juce.lock.json, cmake/JuceDependency.cmake, adapters/juce/CMakeLists.txt, top CMakeLists/Presets; worker owns include/bessel/desktop/host_contract.hpp, src/desktop/host_contract.cpp, tests/desktop/host_contract_test.cpp.
Interfaces: desktop::BusLayout{uint32_t mainInputs,mainOutputs,auxInputs}; isSupported(BusLayout)noexcept; MappedBuses{array<constfloat*,4>inputs;array<float*,2>outputs;AudioBlockView block()const noexcept} via mapBuses(layout,mainInputs,auxInputs,outputs,frames)noexcept and explicit validity. HostClockInput optional<double>tempo,optional<int64_t>samplePosition,optional<bool>playing,bool externalSync; HostClock::resolve(input,frames)noexcept->ProcessContext, tap(double)noexcept->bool, reset()noexcept. Exact member signatures frozen in worker brief before use.
- [ ] Write red tests for 1→1/1→2/2→2, aux0/1/2, unsupported layouts/null pointers/alias input, noalloc; hosttempo/invalid/missing/rewind/playing/tap suppression/zero/overflow.
- [ ] Implement small pure pointer mapper/clock, no JUCE, devices or allocations; run own group and Debug suite, retain red/green.
- [ ] Root records official source/hash/license/SBOM and verifies chosen directory against lock. CMake desktop optionOFF leaves core offline; ON requires exact9.0.5 source. Explicit desktop-macos preset build into isolated folder, COPY_PLUGIN_AFTER_BUILD false.

### Task 3: actual JUCE processor/parameter/state bridge

Files: adapters/juce/BesselProcessor.{hpp,cpp}, HostParameter.{hpp,cpp}, HostState.{hpp,cpp}; tests/desktop/juce_processor_test.cpp; root desktop target wiring.
Interfaces: BesselProcessor derives juce::AudioProcessor, public construction/lifecycle/process/state APIs, 128 stable Host Slot IDs and atomics; actual core engine is private processor-owned. HostState encode/decode bounded adapter version1 checksum, configured-vs-applied variant, 128normalized slots; decoded core uses existing codec.
- [ ] Write real processor tests before implementation: parameter setValue guard; prepare/process actual mono/stereo/monoToStereo, slot automation; serialized roundtrip from separate processor without editor, setState before/afterprepare, first target samples, corrupt/unknown bytes preserve current audio; pending draft excluded; repeatedprepare48/96k+zero/oversize and destruction after callbackjoin.
- [ ] Build linkable class stubs, retain behavior red. Implement offRT preparation with fixed engine spec and owned core state; process only borrowed pointers, atomics, bounded events/coreprocess. Gate restore output by actual audio-applied request identity. No editor/GUI/device dependency required for processor tests.
- [ ] Implement adapter chunk kind configured/applied without fabricated audio generation, occupiedslot values from sameframe. Test exact decoded/readback and output, including orphan slots and lastSequence nuance.
- [ ] Run actual JUCEprocessor offline Debug/Release and sanitizer where feasible, preserving core regression and RT allocation evidence. Review actual code and failure paths before formats.

### Task 4: isolated format products and default-closed Standalone

Files: adapters/juce/StandaloneMain.cpp and optional DeviceSession.{hpp,cpp}, tests/desktop/standalone_test.cpp, tests/host/{logic-au,cubase-vst3,standalone}.md, tools/validation/verify-desktop.py.
- [ ] Write startup/device-gate behavior red (no backendinitialise/open until explicit action; stop/remove callback before processorclose). Keep simulatedstate checks separate from actual backend evidence.
- [ ] Implement custom JUCEapp (not auto-opening wrapper) with actual closed-device status, explicit device action, basic development controls. Construct same BesselProcessor.
- [ ] Build AU/VST3/customapp, verify bundle/plist/architecture/exported identity and dependency hashes. Offline loader/format tests only in isolation; no systemplugin copy/scanning.
- [ ] If isolated format loading/validation possible, run actual render/state roundtrip; otherwise record exact missing capability. Actual Logic/Cubase and physicaldevice checks remain pending with concrete ready artifacts.

### Task 5: verification, final independent review and delivery

- [ ] Freeze code/inputs. Full core fourpreset regression plus desktop actual processor/format tests, source+dependency identities and reference outputs. Test failures diagnose rather than blindly retry.
- [ ] Fresh whole-change review by most capable model, targeted reproduction/fixes and affected checks; no worker selfreport substitutes for parentverification.
- [ ] Update docs/API/results/roadmap with implemented/verified vs host/device notverified. Preserve M3 evidence; M4 baseline/diff/commands are distinct. Mark M4 entire milestone only with its host-specific acceptance evidence, otherwise state partial thin-adapter result.

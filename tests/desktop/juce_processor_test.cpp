#include "BesselProcessor.hpp"
#include "StandaloneBridge.hpp"
#include "HostState.hpp"
#include "support/test_modules.hpp"
#include "support/allocation_probe.hpp"
#include "bessel/engine/realtime_guard.hpp"
#include "bessel/control/control_runtime.hpp"
#include <atomic>
#include <thread>
#include <chrono>
#include <limits>
using namespace bessel;
using namespace bessel::desktop;
using namespace bessel::test;

BESSEL_TEST(juce_processor_editor_real_main_bus_meters, "juce_processor") {
    BesselProcessor p;
    CHECK(p.readMeters().sequence == 0);
    CHECK(p.readEditorState().supportedGain);
    CHECK(!p.readEditorState().prepared);
    CHECK(!p.readEditorState().appliedGain);
    p.getParameters()[0]->setValue(.5625f); // +2 x, independent normalized reference
    p.prepareToPlay(48000, 128);
    CHECK(p.readMeters().sequence == 0); // internal pre-roll is not input audio
    juce::AudioBuffer<float> b(2, 128);
    for (int f = 0; f < 128; ++f) {
        b.setSample(0, f, .25f);
        b.setSample(1, f, -.5f);
    }
    juce::MidiBuffer midi;
    {
        AllocationProbe probe;
        p.processBlock(b, midi);
    }
    CHECK(allocationCount == 0);
    CHECK(deallocationCount == 0);
    const auto m = p.readMeters();
    CHECK(m.sequence > 0);
    CHECK_NEAR(m.inputPeak, .5f, 1e-6);
    CHECK_NEAR(m.inputRms, .3952847075f, 1e-6);
    CHECK_NEAR(m.outputPeak, 1.f, 1e-6);
    CHECK_NEAR(m.outputRms, .790569415f, 1e-6);
    const auto e = p.readEditorState();
    CHECK(e.prepared && e.supportedGain && e.appliedGain);
    CHECK_NEAR(e.requestedGain, 2.f, 1e-6);
    CHECK_NEAR(*e.appliedGain, 2.f, 1e-6);
    b.clear();
    p.processBlock(b, midi);
    CHECK(p.readMeters().inputPeak == 0);
    CHECK(p.readMeters().outputRms == 0);
    const auto sequence = p.readMeters().sequence;
    juce::AudioBuffer<float> empty(2, 0);
    p.processBlock(empty, midi);
    CHECK(p.readMeters().sequence == sequence);
    p.releaseResources();
    CHECK(p.readMeters().sequence == 0);
    CHECK(!p.readEditorState().appliedGain);
}

BESSEL_TEST(juce_processor_meters_ignore_aux_and_nonfinite, "juce_processor") {
    BesselProcessor p;
    auto buses = p.getBusesLayout();
    buses.inputBuses.set(1, juce::AudioChannelSet::stereo());
    CHECK(p.setBusesLayout(buses));
    p.prepareToPlay(48000, 128);
    juce::AudioBuffer<float> b(4, 128);
    for (int c = 0; c < 4; ++c)
        std::fill_n(b.getWritePointer(c), 128, c < 2 ? .25f : 8.f);
    b.setSample(0, 0, std::numeric_limits<float>::quiet_NaN());
    b.setSample(1, 0, std::numeric_limits<float>::infinity());
    juce::MidiBuffer midi;
    p.processBlock(b, midi);
    auto m = p.readMeters();
    CHECK_NEAR(m.inputPeak, .25f, 1e-6);
    CHECK_NEAR(m.inputRms, .2490215227f, 1e-6); // sqrt(254 * .0625 / 256)
    CHECK_NEAR(m.outputPeak, .25f, 1e-6);
    CHECK_NEAR(m.outputRms, .2490215227f, 1e-6);
}

BESSEL_TEST(juce_processor_meter_snapshot_coherent_during_audio, "juce_processor") {
    BesselProcessor p;
    p.getParameters()[0]->setValue(.5625f);
    p.prepareToPlay(48000, 128);
    std::atomic<bool> ready{}, done{};
    std::thread audio([&] {
        juce::AudioBuffer<float> b(2, 128);
        juce::MidiBuffer midi;
        ready.store(true);
        for (int i = 0; i < 5000; ++i) {
            for (int c = 0; c < 2; ++c)
                std::fill_n(b.getWritePointer(c), 128, i % 2 ? .25f : .5f);
            p.processBlock(b, midi);
        }
        done.store(true);
    });
    bool coherent = true;
    std::uint64_t observed = 0;
    while (!ready.load()) std::this_thread::yield();
    do {
        const auto m = p.readMeters();
        if (m.sequence) {
            ++observed;
            coherent = coherent && m.sequence % 2 == 0 &&
                (m.inputPeak == .25f || m.inputPeak == .5f) &&
                m.inputPeak == m.inputRms && m.outputPeak == m.inputPeak * 2 &&
                m.outputPeak == m.outputRms;
        }
    } while (!done.load());
    audio.join();
    CHECK(coherent);
    CHECK(observed > 0);
}

BESSEL_TEST(juce_processor_editor_rejects_wrong_host_mapping, "juce_processor") {
    BesselProcessor p;
    p.prepareToPlay(48000, 128);
    auto state = p.readAppliedState();
    CHECK(state);
    auto rig = state->committed;
    rig.controls.hostSlots[0].address.parameterId = "bypass";
    rig.controls.hostSlots[0].normalizedValue = 0;
    HostState host{rig};
    auto bytes = encodeHostState(host);
    CHECK(bytes);
    p.releaseResources();
    p.setStateInformation(bytes.value->data(), static_cast<int>(bytes.value->size()));
    CHECK(p.lastError().empty());
    CHECK(!p.readEditorState().supportedGain);
    p.prepareToPlay(48000, 128);
    CHECK(!p.readEditorState().supportedGain);
    CHECK(!p.readEditorState().appliedGain);
}

BESSEL_TEST(juce_processor_editor_disables_gain_during_pending_mapping_restore, "juce_processor") {
    BesselProcessor p;
    p.prepareToPlay(48000, 128);
    auto state = p.readAppliedState();
    CHECK(state && p.readEditorState().supportedGain);
    auto rig = state->committed;
    rig.controls.hostSlots[0] = {0, {"g", "bypass"}, 0};
    auto bytes = encodeHostState(HostState{rig});
    CHECK(bytes);
    p.setStateInformation(bytes.value->data(), static_cast<int>(bytes.value->size()));
    CHECK(p.lastError().empty());
    CHECK(!p.readEditorState().supportedGain);
    CHECK(!p.readEditorState().appliedGain);
}

// These tests step audio blocks themselves and assert what waits for one.
[[maybe_unused]] const int idleApplyOff =
    (bessel::desktop::BesselProcessor::idleApplyMilliseconds.store(-1), 0);
namespace {
void fill(juce::AudioBuffer<float> &b, float value = .25f) {
    for (int c = 0; c < b.getNumChannels(); ++c)
        std::fill_n(b.getWritePointer(c), b.getNumSamples(), value);
}
void output(const juce::AudioBuffer<float> &, float);
namespace {
RigPreset desktopRig(std::uint32_t inputs = 2, std::uint32_t outputs = 2) {
    RigPreset p;
    p.graph.rigId = "desktop-test";
    p.graph.nodes = {{"in", "utility.input", inputs},
                     {"g", "utility.gain", inputs},
                     {"out", "utility.output", outputs}};
    p.graph.connections = {{"in", "out", "g", "in"}};
    if (inputs != outputs) {
        p.graph.nodes.push_back({"convert", "utility.mono_to_stereo"});
        p.graph.connections.push_back({"g", "out", "convert", "in"});
        p.graph.connections.push_back({"convert", "out", "out", "in"});
    } else
        p.graph.connections.push_back({"g", "out", "out", "in"});
    p.controls.baseValues = {{{"g", "gain"}, 1}};
    p.controls.hostSlots = {{0, {"g", "gain"}, .53125f}};
    return p;
}
juce::MemoryBlock chunk(const HostState &state) {
    auto bytes = encodeHostState(state);
    CHECK(bytes);
    return {bytes.value->data(), bytes.value->size()};
}
void restore(BesselProcessor &p, const HostState &state) {
    auto bytes = chunk(state);
    p.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    CHECK(p.lastError().empty());
}
HostState savedState(BesselProcessor &p) {
    juce::MemoryBlock bytes;
    p.getStateInformation(bytes);
    CHECK(bytes.getSize() > 0);
    auto state = decodeHostState({static_cast<const char *>(bytes.getData()), bytes.getSize()});
    CHECK(state);
    return std::move(*state.value);
}
void tick(BesselProcessor &p, juce::AudioBuffer<float> &b, float value = .25f) {
    fill(b, value);
    juce::MidiBuffer midi;
    p.processBlock(b, midi);
}
void layout(BesselProcessor &p, int inputs, int outputs, int aux = 0) {
    auto buses = p.getBusesLayout();
    buses.inputBuses.set(0, juce::AudioChannelSet::canonicalChannelSet(inputs));
    buses.inputBuses.set(1, juce::AudioChannelSet::canonicalChannelSet(aux));
    buses.outputBuses.set(0, juce::AudioChannelSet::canonicalChannelSet(outputs));
    CHECK(p.setBusesLayout(buses));
}
HostState complexDaw() {
    auto p = desktopRig();
    p.graph.nodes.push_back({"h", "utility.gain", 2});
    p.graph.connections = {
        {"in", "out", "g", "in"}, {"g", "out", "h", "in"}, {"h", "out", "out", "in"}};
    p.controls.scenes = {{"A", {{{"h", "gain"}, 1}}, {}}, {"B", {{{"h", "gain"}, .8f}}, {}}};
    p.controls.defaultScene = "A";
    p.controls.macros = {{"level", {{{"h", "gain"}, 0, 2, 1}}}};
    p.controls.stomps = {{"boost", {{{"g", "bypass"}, 1}}, true}};
    p.controls.hostSlots[0].normalizedValue = .515625f;
    auto control = compileControl(p, makeBuiltinCatalog(p));
    CHECK(control);
    control.control->activate(11, nullptr);
    ControlCommand command;
    command.generation = 11;
    command.sequence = 1;
    command.kind = ControlCommandKind::scene;
    command.id = "B";
    CHECK(control.control->apply(command) == ControlOutcome::applied);
    command.sequence = 2;
    command.kind = ControlCommandKind::macro;
    command.id = "level";
    command.value = .2f;
    CHECK(control.control->apply(command) == ControlOutcome::applied);
    command.sequence = 3;
    command.kind = ControlCommandKind::stomp;
    command.id = "boost";
    command.value = 1;
    CHECK(control.control->apply(command) == ControlOutcome::applied);
    control.control->publish();
    auto frame = control.control->snapshot();
    CHECK(frame);
    auto daw = makeDawState(p, *frame);
    auto draft = p;
    draft.graph.rigId = "unapplied-recovery";
    daw.recoveryDraft = std::move(draft);
    HostState result{std::move(daw)};
    result.hostValues[127] = .83f;
    return result;
}
} // namespace

BESSEL_TEST(juce_processor_layouts_aux_and_reprepare, "juce_processor") {
    for (auto sizes : {std::pair{1, 1}, std::pair{1, 2}, std::pair{2, 2}}) {
        BesselProcessor p;
        layout(p, sizes.first, sizes.second);
        p.prepareToPlay(48000, 16);
        CHECK(p.lastError().empty());
        juce::AudioBuffer<float> b(sizes.second, 257);
        tick(p, b);
        output(b, .25f);
        p.releaseResources();
        p.prepareToPlay(96000, 31);
        CHECK(p.lastError().empty());
        tick(p, b);
        output(b, .25f);
    }
    BesselProcessor p;
    layout(p, 2, 2, 2);
    auto rig = desktopRig();
    rig.graph.nodes.push_back({"aux", "utility.input", 2, 2});
    rig.graph.nodes.push_back({"mix", "utility.merge", 2});
    rig.graph.nodes.back().mixGains = {2, -1};
    rig.graph.connections = {{"in", "out", "g", "in"},
                             {"g", "out", "mix", "a"},
                             {"aux", "out", "mix", "b"},
                             {"mix", "out", "out", "in"}};
    restore(p, HostState{rig});
    p.prepareToPlay(48000, 16);
    CHECK(p.lastError().empty());
    juce::AudioBuffer<float> b(4, 129);
    fill(b, .25f);
    std::fill_n(b.getWritePointer(2), 129, .1f);
    std::fill_n(b.getWritePointer(3), 129, .2f);
    juce::MidiBuffer midi;
    {
        AllocationProbe probe;
        p.processBlock(b, midi);
    }
    CHECK(allocationCount == 0);
    CHECK(deallocationCount == 0);
    for (int f = 0; f < 129; ++f) {
        CHECK_NEAR(b.getSample(0, f), .4f, 1e-6);
        CHECK_NEAR(b.getSample(1, f), .3f, 1e-6);
    }
}
BESSEL_TEST(juce_processor_running_restore_and_post_restore_host_wins, "juce_processor") {
    BesselProcessor source;
    source.prepareToPlay(48000, 16);
    source.getParameters()[0]->setValue(.515625f);
    juce::AudioBuffer<float> b(2, 128);
    tick(source, b);
    tick(source, b);
    output(b, .125f);
    auto state = savedState(source);
    BesselProcessor p;
    p.prepareToPlay(48000, 16);
    tick(p, b);
    output(b, .25f);
    restore(p, state);
    tick(p, b);
    output(b, 0); // committing/settling block is explicitly muted
    tick(p, b);
    output(b, .125f);
    CHECK_NEAR(p.getParameters()[0]->getValue(), .515625f, 1e-7);
    p.getParameters()[0]->setValue(.5078125f); // .25 gain, after restoration
    tick(p, b);
    tick(p, b);
    output(b, .0625f);
    CHECK_NEAR(p.readAppliedState()->applied.document.hostSlots[0].normalizedValue, .5078125f,
               1e-7);
}
BESSEL_TEST(juce_processor_preprepare_automation_after_restore_wins, "juce_processor") {
    BesselProcessor source;
    source.prepareToPlay(48000, 128);
    auto state = savedState(source);
    BesselProcessor p;
    restore(p, state);
    p.getParameters()[0]->setValue(.5078125f);
    p.prepareToPlay(48000, 16);
    CHECK(p.lastError().empty());
    juce::AudioBuffer<float> b(2, 128);
    tick(p, b);
    tick(p, b);
    output(b, .0625f);
    CHECK_NEAR(p.getParameters()[0]->getValue(), .5078125f, 1e-7);
}
BESSEL_TEST(juce_processor_scene_macro_stomp_and_recovery_are_exact, "juce_processor") {
    auto state = complexDaw();
    for (bool running : {false, true}) {
        BesselProcessor p;
        if (running)
            p.prepareToPlay(48000, 16);
        restore(p, state);
        if (!running)
            p.prepareToPlay(48000, 16);
        CHECK(p.lastError().empty());
        juce::AudioBuffer<float> b(2, 128);
        tick(p, b);
        if (running) {
            output(b, 0);
            tick(p, b);
        }
        output(b, .1f);
        const auto read = p.readAppliedState();
        CHECK(read);
        CHECK(read->committed.graph.rigId == "desktop-test");
        CHECK(read->applied.state.sceneId == "B");
        CHECK(read->applied.state.macros[0].hasValue);
        CHECK_NEAR(read->applied.state.macros[0].position, .2f, 1e-7);
        CHECK(read->applied.state.stomps[0].active);
        CHECK_NEAR(p.getParameters()[127]->getValue(), .83f, 1e-7);
        auto saved = savedState(p);
        CHECK(std::get<DawState>(saved.core).committed.graph.rigId != "unapplied-recovery");
    }
}
BESSEL_TEST(juce_processor_latency_follows_a_rig_changed_while_running, "juce_processor") {
    auto rig = desktopRig();
    rig.graph.nodes.push_back({"lat", "utility.latency", 2});
    rig.graph.nodes.back().algorithmLatencyFrames = 17;
    rig.graph.connections = {
        {"in", "out", "g", "in"}, {"g", "out", "lat", "in"}, {"lat", "out", "out", "in"}};
    BesselProcessor p;
    restore(p, HostState{rig});
    p.prepareToPlay(48000, 16);
    CHECK(p.lastError().empty());
    CHECK(p.getLatencySamples() == 17);
    juce::AudioBuffer<float> b(2, 128);
    b.clear();
    b.setSample(0, 0, 1);
    b.setSample(1, 0, 1);
    juce::MidiBuffer midi;
    p.processBlock(b, midi);
    for (int c = 0; c < 2; ++c)
        for (int f = 0; f < 128; ++f)
            CHECK_NEAR(b.getSample(c, f), f == 17 ? 1 : 0, 1e-6);
    // A rig with another latency is accepted while running. The host keeps
    // the old figure until the audio thread has applied the new rig and a
    // non-realtime read reports it.
    auto result = p.loadPreset(desktopRig());
    CHECK(result.outcome == RequestOutcome::accepted);
    CHECK(p.lastError().empty());
    CHECK(p.getLatencySamples() == 17);
    tick(p, b);
    tick(p, b);
    (void)p.readEditorState();
    CHECK(p.getLatencySamples() == 0);
    b.clear();
    b.setSample(0, 0, 1);
    p.processBlock(b, midi);
    CHECK_NEAR(b.getSample(0, 0), 1, 1e-6); // No delay any more.
    // And back to a rig with latency.
    CHECK(p.loadPreset(rig).outcome == RequestOutcome::accepted);
    tick(p, b);
    tick(p, b);
    (void)p.readEditorState();
    CHECK(p.getLatencySamples() == 17);
}
BESSEL_TEST(juce_processor_live_tail_tracks_actual_applied_plan, "juce_processor") {
    BesselProcessor p;
    p.prepareToPlay(48000, 16);
    CHECK(p.getTailLengthSeconds() == 0);
    auto rig = desktopRig();
    rig.graph.nodes.push_back({"delay", "utility.delay", 2});
    rig.graph.nodes.back().delayFrames = 240;
    rig.graph.connections = {
        {"in", "out", "g", "in"}, {"g", "out", "delay", "in"}, {"delay", "out", "out", "in"}};
    CHECK(p.loadPreset(rig).outcome == RequestOutcome::accepted);
    CHECK(p.getTailLengthSeconds() == 0); // candidate has not been applied
    juce::AudioBuffer<float> b(2, 128);
    tick(p, b);
    CHECK_NEAR(p.getTailLengthSeconds(), 240.0 / 48000, 1e-12);
}
BESSEL_TEST(juce_processor_corruption_and_bad_assets_keep_old_audio, "juce_processor") {
    BesselProcessor p;
    p.prepareToPlay(48000, 16);
    p.getParameters()[0]->setValue(.515625f);
    juce::AudioBuffer<float> b(2, 128);
    tick(p, b);
    tick(p, b);
    output(b, .125f);
    auto original = savedState(p);
    auto bytes = chunk(original);
    static_cast<char *>(bytes.getData())[8] = 99;
    p.setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
    CHECK(!p.lastError().empty());
    tick(p, b);
    output(b, .125f);
    auto rig = desktopRig();
    rig.assets = {{"g", "/bessel-nonexistent-test-asset", std::string(64, 'a')}};
    auto bad = chunk(HostState{rig});
    p.setStateInformation(bad.getData(), static_cast<int>(bad.getSize()));
    CHECK(!p.lastError().empty());
    tick(p, b);
    output(b, .125f);
    CHECK_NEAR(p.getParameters()[0]->getValue(), .515625f, 1e-7);
    auto unknown = desktopRig();
    unknown.graph.nodes[1].typeId = "unknown.module";
    CHECK(p.loadPreset(unknown).outcome != RequestOutcome::accepted);
    tick(p, b);
    output(b, .125f);
}
BESSEL_TEST(juce_processor_zero_frame_does_not_consume_host_automation, "juce_processor") {
    BesselProcessor p;
    p.prepareToPlay(48000, 16);
    p.getParameters()[0]->setValue(.5078125f);
    juce::AudioBuffer<float> zero(2, 0);
    juce::MidiBuffer midi;
    p.processBlock(zero, midi);
    CHECK_NEAR(p.readAppliedState()->applied.document.hostSlots[0].normalizedValue, .53125f, 1e-7);
    juce::AudioBuffer<float> b(2, 129);
    tick(p, b);
    CHECK_NEAR(b.getSample(0, 128), .0625f, 1e-6);
}
void output(const juce::AudioBuffer<float> &b, float value) {
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int f = 0; f < b.getNumSamples(); ++f)
            CHECK_NEAR(b.getSample(c, f), value, 1e-6);
}
} // namespace
BESSEL_TEST(juce_processor_identity_and_default_audio, "juce_processor") {
    BesselProcessor p;
    CHECK(p.getParameters().size() == 128);
    for (int i = 0; i < 128; ++i) {
        auto *parameter = dynamic_cast<juce::AudioProcessorParameterWithID *>(p.getParameters()[i]);
        CHECK(parameter);
        CHECK(parameter->paramID.toStdString() == *hostParameterId(i));
        CHECK(parameter->getVersionHint() == 1);
    }
    p.prepareToPlay(48000, 16);
    CHECK(p.lastError().empty());
    juce::AudioBuffer<float> b(2, 129);
    juce::MidiBuffer midi;
    fill(b);
    p.processBlock(b, midi);
    output(b, .25f);
}

BESSEL_TEST(juce_processor_pending_preset_saves_committed_sound_and_draft, "juce_processor") {
    BesselProcessor p;
    p.prepareToPlay(48000, 16);
    auto pending = desktopRig();
    pending.graph.rigId = "pending-desktop";
    pending.controls.hostSlots[0].normalizedValue = .515625f;
    CHECK(p.loadPreset(pending, RigLoadMode::replaceRig, true).outcome == RequestOutcome::accepted);
    const auto state = savedState(p);
    const auto &daw = std::get<DawState>(state.core);
    CHECK(daw.committed.graph.rigId == "bessel.desktop.default");
    CHECK(daw.recoveryDraft);
    CHECK(daw.recoveryDraft->graph.rigId == "pending-desktop");
    BesselProcessor restored;
    restore(restored, state);
    restored.prepareToPlay(48000, 16);
    CHECK(restored.lastError().empty());
    juce::AudioBuffer<float> b(2, 128);
    tick(restored, b);
    output(b, .25f);
    tick(p, b);
    tick(p, b);
    output(b, .125f);
}

BESSEL_TEST(juce_processor_pending_explicit_restore_survives_reprepare, "juce_processor") {
    BesselProcessor source;
    source.prepareToPlay(48000, 128);
    source.getParameters()[0]->setValue(.515625f);
    juce::AudioBuffer<float> b(2, 128);
    tick(source, b);
    tick(source, b);
    const auto state = savedState(source);
    for (bool releaseFirst : {false, true}) {
        BesselProcessor p;
        p.prepareToPlay(48000, 128);
        restore(p, state);
        if (releaseFirst)
            p.releaseResources();
        p.prepareToPlay(96000, 16);
        CHECK(p.lastError().empty());
        tick(p, b);
        output(b, .125f);
        CHECK_NEAR(p.getParameters()[0]->getValue(), .515625f, 1e-7);
    }
}
BESSEL_TEST(juce_processor_preset_supersedes_restore_without_stranding_gate, "juce_processor") {
    BesselProcessor source;
    source.prepareToPlay(48000, 128);
    auto state = savedState(source);
    for (int frames : {16, 128}) {
        BesselProcessor p;
        p.prepareToPlay(48000, 16);
        restore(p, state);
        auto preset = desktopRig();
        preset.graph.rigId = "after-restore";
        CHECK(p.loadPreset(preset, RigLoadMode::replaceRig, true).outcome ==
              RequestOutcome::accepted);
        juce::AudioBuffer<float> b(2, frames);
        for (int i = 0; i < 16; ++i)
            tick(p, b);
        output(b, .25f);
        CHECK(p.readAppliedState()->committed.graph.rigId == "after-restore");
    }
}
BESSEL_TEST(juce_processor_adopted_slot_cache_matches_core_and_new_host_wins, "juce_processor") {
    BesselProcessor p;
    p.prepareToPlay(48000, 16);
    auto preset = desktopRig();
    preset.controls.hostSlots[0].normalizedValue = .515625f;
    CHECK(p.loadPreset(preset, RigLoadMode::replaceRig, true).outcome == RequestOutcome::accepted);
    juce::AudioBuffer<float> b(2, 128);
    tick(p, b);
    tick(p, b);
    output(b, .125f);
    CHECK_NEAR(p.getParameters()[0]->getValue(), .515625f, 1e-7);
    preset.graph.rigId = "adopt-newer-host";
    CHECK(p.loadPreset(preset, RigLoadMode::replaceRig, true).outcome == RequestOutcome::accepted);
    p.getParameters()[0]->setValue(.5078125f);
    tick(p, b);
    tick(p, b);
    output(b, .0625f);
    CHECK_NEAR(p.getParameters()[0]->getValue(), .5078125f, 1e-7);
    CHECK_NEAR(p.readAppliedState()->applied.document.hostSlots[0].normalizedValue, .5078125f,
               1e-7);
}
BESSEL_TEST(juce_processor_default_layout_change_preserves_gain_and_explicit_rig_rejects,
            "juce_processor") {
    // The Standalone processor: every pair is a bus; the main pair is what
    // changes width, and the unused extra outputs stay silent.
    BesselProcessor p(BesselProcessor::Interfaces::standalone);
    StandaloneBridge bridge(p);
    const auto run = [&](float expected, bool check) {
        juce::AudioBuffer<float> b(std::max(p.getTotalNumInputChannels(), p.getTotalNumOutputChannels()), 128);
        tick(p, b);
        if (!check) return;
        for (int bus = 0; bus < p.getBusCount(false); ++bus)
            output(p.getBusBuffer(b, false, bus), bus == 0 ? expected : 0.f);
    };
    CHECK(bridge.prepare(48000, 16, 2, 2));
    p.getParameters()[0]->setValue(.515625f);
    run(0, false);
    run(0, false);
    bridge.stop();
    CHECK(bridge.prepare(48000, 16, 1, 1));
    run(.125f, true);
    bridge.stop();
    CHECK(bridge.prepare(96000, 31, 1, 2));
    run(.125f, true);
    bridge.stop();
    CHECK(bridge.prepare(48000, 16, 2, 2));
    run(.125f, true);
    bridge.stop();
    BesselProcessor custom;
    restore(custom, HostState{desktopRig()});
    layout(custom, 1, 1);
    custom.prepareToPlay(48000, 16);
    CHECK(!custom.lastError().empty());
}

BESSEL_TEST(juce_processor_concurrent_audio_state_and_restore_join_before_release,
            "juce_processor") {
    BesselProcessor p;
    p.prepareToPlay(48000, 31);
    CHECK(p.lastError().empty());
    const auto original = savedState(p);
    std::atomic<std::uint64_t> callbacks{};
    std::atomic<bool> invalid{}, allocated{};
    std::jthread audio([&](std::stop_token stop) {
        juce::AudioBuffer<float> b(2, 31);
        juce::MidiBuffer midi;
        AllocationProbe probe;
        while (!stop.stop_requested()) {
            fill(b, .25f);
            p.processBlock(b, midi);
            for (int c = 0; c < 2; ++c)
                for (int f = 0; f < 31; ++f) {
                    const auto value = b.getSample(c, f);
                    if (!std::isfinite(value) || value < 0 || value > .250001f)
                        invalid.store(true);
                }
            callbacks.fetch_add(1, std::memory_order_release);
        }
        allocated.store(allocationCount != 0 || deallocationCount != 0, std::memory_order_release);
    });
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (callbacks.load(std::memory_order_acquire) < 10 &&
           std::chrono::steady_clock::now() < deadline)
        std::this_thread::yield();
    CHECK(callbacks.load() >= 10);
    for (int i = 0; i < 40; ++i) {
        p.getParameters()[0]->setValue(i % 2 ? .515625f : .53125f);
        auto state = savedState(p);
        CHECK(std::holds_alternative<DawState>(state.core));
        if (i % 4 == 0)
            restore(p, original);
    }
    audio.request_stop();
    audio.join();
    CHECK(!invalid.load());
    CHECK(!allocated.load());
    CHECK(callbacks.load() >= 10);
    p.releaseResources();
    p.prepareToPlay(96000, 16);
    CHECK(p.lastError().empty());
}

BESSEL_TEST(juce_processor_parameter_invalid_values_are_safe_and_bounded, "juce_processor") {
    BesselProcessor p;
    auto *slot = p.getParameters()[127];
    CHECK(slot->getValue() == .5f);
    {
        AllocationProbe probe;
        slot->setValue(std::numeric_limits<float>::quiet_NaN());
        slot->setValue(std::numeric_limits<float>::infinity());
    }
    CHECK(allocationCount == 0);
    CHECK(deallocationCount == 0);
    CHECK(slot->getValue() == .5f);
    slot->setValue(-1);
    CHECK(slot->getValue() == 0);
    slot->setValue(2);
    CHECK(slot->getValue() == 1);
}
BESSEL_TEST(juce_processor_parameter_text_unlimited_length_is_not_empty, "juce_processor") {
    BesselProcessor p;
    auto *slot = p.getParameters()[0];
    const auto text = slot->getText(.515625f, 64);
    CHECK(text.isNotEmpty());
    CHECK(slot->getText(.515625f, 0) == text); // AU requests unlimited text with zero.
    CHECK(slot->getText(.515625f, -1) == text);
    CHECK(slot->getText(.515625f, 4).length() <= 4);
    CHECK_NEAR(slot->getValueForText("0.515625"), .515625f, 1e-7);
}
BESSEL_TEST(juce_processor_parameter_text_round_trip_preserves_gain, "juce_processor") {
    for (auto [normalized, expected] :
         {std::pair{.53125f, .25f}, std::pair{.515625f, .125f}, std::pair{.5078125f, .0625f}}) {
        BesselProcessor p;
        p.prepareToPlay(48000, 128);
        auto *slot = p.getParameters()[0];
        const auto entered = slot->getValueForText(slot->getText(normalized, 0));
        slot->setValue(entered);
        juce::AudioBuffer<float> b(2, 128);
        tick(p, b);
        tick(p, b);
        output(b, expected);
    }
}
BESSEL_TEST(juce_processor_offline_late_restore_preserves_first_input_block, "juce_processor") {
    BesselProcessor source;
    source.prepareToPlay(48000, 128);
    source.getParameters()[0]->setValue(.515625f);
    juce::AudioBuffer<float> b(2, 1024);
    tick(source, b);
    auto state = savedState(source);
    for (int frames : {1, 17, 128, 1024}) {
        BesselProcessor p;
        p.setNonRealtime(true);
        p.prepareToPlay(48000, 1024);
        restore(p, state); // Native AU hosts may restore after initialize.
        juce::AudioBuffer<float> first(2, frames);
        fill(first);
        juce::MidiBuffer midi;
        {
            AllocationProbe probe;
            p.processBlock(first, midi);
        }
        CHECK(allocationCount == 0);
        CHECK(deallocationCount == 0);
        output(first, .125f);
        CHECK_NEAR(p.getParameters()[0]->getValue(), .515625f, 1e-7);
    }
}
BESSEL_TEST(juce_processor_configured_and_editorless_restore, "juce_processor") {
    BesselProcessor p;
    juce::MemoryBlock configured;
    p.getStateInformation(configured);
    CHECK(configured.getSize() > 0);
    auto decoded =
        decodeHostState({static_cast<const char *>(configured.getData()), configured.getSize()});
    CHECK(decoded);
    CHECK(std::holds_alternative<RigPreset>(decoded.value->core));
    p.prepareToPlay(48000, 128);
    CHECK(p.getParameters().size() == 128);
    p.getParameters()[0]->setValue(.515625f); // gain .5
    juce::AudioBuffer<float> b(2, 128);
    juce::MidiBuffer midi;
    fill(b);
    p.processBlock(b, midi);
    fill(b);
    p.processBlock(b, midi);
    output(b, .125f);
    juce::MemoryBlock state;
    p.getStateInformation(state);
    CHECK(state.getSize() > 0);
    BesselProcessor restored;
    restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    restored.prepareToPlay(96000, 16);
    CHECK(restored.lastError().empty());
    fill(b);
    restored.processBlock(b, midi);
    output(b, .125f);
    CHECK_NEAR(restored.getParameters()[0]->getValue(), .515625f, 1e-7);
}
BESSEL_TEST(juce_processor_callback_is_realtime_safe, "juce_processor") {
    BesselProcessor p;
    p.prepareToPlay(48000, 16);
    CHECK(p.getParameters().size() == 128);
    juce::AudioBuffer<float> b(2, 129);
    juce::MidiBuffer midi;
    fill(b);
    realtime::resetCounters();
    {
        AllocationProbe probe;
        realtime::Scope scope;
        p.getParameters()[0]->setValue(.5f);
        p.getParameters()[127]->setValue(.7f);
        p.processBlock(b, midi);
    }
    CHECK(allocationCount == 0);
    CHECK(deallocationCount == 0);
    auto counts = realtime::snapshot();
    CHECK(counts.locks == 0);
    CHECK(counts.files == 0);
    CHECK(counts.planDestructions == 0);
    CHECK_NEAR(b.getSample(0, 128), 0, 1e-6);
}

// A rig saved on a narrower main bus (mono in) still loads and plays on a
// stereo one; only the editor may decline it.
BESSEL_TEST(juce_processor_narrower_main_bus_rig_still_plays, "juce_processor") {
    BesselProcessor p;
    p.prepareToPlay(48000, 16);
    auto bytes = encodeHostState(HostState{desktopRig(1, 2)});
    CHECK(bytes);
    p.releaseResources();
    p.setStateInformation(bytes.value->data(), static_cast<int>(bytes.value->size()));
    p.prepareToPlay(48000, 16);
    CHECK(p.lastError().empty());
    juce::AudioBuffer<float> b(2, 257);
    tick(p, b);
    output(b, .25f);
    p.releaseResources();
}

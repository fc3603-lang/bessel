#include "JuceDeviceBackend.hpp"
#include "HostState.hpp"
#include "bessel/desktop/host_contract.hpp"
#include "StandaloneBridge.hpp"
#include "support/allocation_probe.hpp"
#include "support/test_harness.hpp"
#include <juce_audio_formats/juce_audio_formats.h>
#include <unistd.h>
#include <array>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>
#include <functional>
#include <limits>
#include <vector>

using namespace bessel::desktop;
using namespace bessel::test;
using namespace bessel;

BESSEL_TEST(standalone_real_backend_construction_and_configuration_leave_device_closed,
            "standalone") {
    BesselProcessor processor(BesselProcessor::Interfaces::standalone);
    JuceDeviceBackend backend(processor);
    {
        DeviceSession session(backend);
        CHECK(session.state() == DeviceSessionState::closed);
        CHECK(!backend.hasDevice());
        CHECK(!backend.isOpen());
        CHECK(!backend.isStreaming());
        CHECK(session.configure({}));
        CHECK(!backend.hasDevice());
        CHECK(!backend.isOpen());
        CHECK(!backend.isStreaming());
        session.disable();
        CHECK(!backend.hasDevice());
    }
    CHECK(!backend.hasDevice());
}

BESSEL_TEST(standalone_callback_actual_audio_permuted_inplace_and_oversize_without_allocation,
            "standalone") {
    BesselProcessor processor(BesselProcessor::Interfaces::standalone);
    StandaloneBridge bridge(processor);
    CHECK(bridge.prepare(48000, 16, 2, 2));
    CHECK(bridge.ready());
    CHECK(bridge.error().empty());
    std::array<float, 129> left{}, right{};
    for (std::size_t i = 0; i < left.size(); ++i) {
        left[i] = static_cast<float>(i) / 200;
        right[i] = -left[i];
    }
    const auto originalLeft = left, originalRight = right;
    const float *in[] = {left.data(), right.data()};
    float *out[] = {right.data(), left.data()};
    {
        AllocationProbe probe;
        bridge.audioDeviceIOCallbackWithContext(in, 2, out, 2, 129, {});
    }
    CHECK(allocationCount == 0);
    CHECK(deallocationCount == 0);
    for (std::size_t i = 0; i < left.size(); ++i) {
        CHECK_NEAR(right[i], originalLeft[i], 1e-6);
        CHECK_NEAR(left[i], originalRight[i], 1e-6);
    }
    bridge.stop();
    CHECK(!bridge.ready());
    bridge.audioDeviceIOCallbackWithContext(in, 2, out, 2, 129, {});
    for (float v : left)
        CHECK(v == 0);
    for (float v : right)
        CHECK(v == 0);
}

BESSEL_TEST(standalone_callback_mono_stereo_missing_input_and_zero_frame, "standalone") {
    BesselProcessor processor(BesselProcessor::Interfaces::standalone);
    StandaloneBridge bridge(processor);
    CHECK(bridge.prepare(96000, 31, 1, 2));
    std::array<float, 129> mono{}, right{};
    mono.fill(.25f);
    const float *in[] = {mono.data()};
    float *out[] = {mono.data(), right.data()};
    {
        AllocationProbe probe;
        bridge.audioDeviceIOCallbackWithContext(in, 1, out, 2, 129, {});
    }
    CHECK(allocationCount == 0);
    CHECK(deallocationCount == 0);
    for (std::size_t i = 0; i < mono.size(); ++i) {
        CHECK_NEAR(mono[i], .25f, 1e-6);
        CHECK_NEAR(right[i], .25f, 1e-6);
    }
    bridge.audioDeviceIOCallbackWithContext(nullptr, 0, out, 2, 129, {});
    for (float v : mono)
        CHECK(v == 0);
    for (float v : right)
        CHECK(v == 0);
    mono.fill(.8f);
    right.fill(.7f);
    bridge.audioDeviceIOCallbackWithContext(nullptr, 0, out, 2, 0, {});
    CHECK(mono[0] == .8f);
    CHECK(right[0] == .7f);
    bridge.stop();
}

BESSEL_TEST(standalone_bridge_invalid_prepare_and_wrong_channel_callback_are_safe, "standalone") {
    BesselProcessor processor(BesselProcessor::Interfaces::standalone);
    StandaloneBridge bridge(processor);
    CHECK(!bridge.prepare(std::numeric_limits<double>::quiet_NaN(), 128, 2, 2));
    CHECK(!bridge.prepare(48000, 0, 2, 2));
    CHECK(!bridge.prepare(48000, 128, 2, 1));
    CHECK(bridge.prepare(48000, 16, 2, 2));
    std::array<float, 8> data{};
    data.fill(1);
    float *output[] = {data.data()};
    bridge.audioDeviceIOCallbackWithContext(nullptr, 0, output, 1, 8, {});
    for (float v : data)
        CHECK(v == 0);
    bridge.stop();
    bridge.stop();
    CHECK(!bridge.ready());
}

BESSEL_TEST(standalone_bridge_needs_the_standalone_processor, "standalone") {
    BesselProcessor plugin;
    StandaloneBridge bridge(plugin);
    CHECK(!bridge.prepare(48000, 16, 2, 2));
    CHECK(!bridge.ready());
}

namespace {
// IN1 -> Gain -> OUT1, IN2 -> OUT2, IN3 -> OUT3: every pair stereo.
HostState routedRig() {
    RigPreset p;
    p.graph.rigId = "routed";
    NodeSpec in2{"in2", "utility.input", 2}, out2{"out2", "utility.output", 2};
    NodeSpec in3{"in3", "utility.input", 2}, out3{"out3", "utility.output", 2};
    in2.interfaceChannel = out2.interfaceChannel = 2;
    in3.interfaceChannel = out3.interfaceChannel = 4;
    p.graph.nodes = {{"in", "utility.input", 2}, {"g", "utility.gain", 2}, {"out", "utility.output", 2},
                     in2, out2, in3, out3};
    p.graph.connections = {{"in", "out", "g", "in"}, {"g", "out", "out", "in"},
                           {"in2", "out", "out2", "in"}, {"in3", "out", "out3", "in"}};
    p.controls.baseValues = {{{"g", "gain"}, 1}};
    p.controls.hostSlots = {{0, {"g", "gain"}, .53125f}};
    return HostState{p};
}
void restore(BesselProcessor &p, const HostState &state) {
    auto bytes = encodeHostState(state);
    CHECK(bytes);
    p.setStateInformation(bytes.value->data(), static_cast<int>(bytes.value->size()));
    CHECK(p.lastError().empty());
}
// A six-channel device: IN1 on inputs 5+6, IN2 and IN3 on inputs 1+2, OUT1
// and OUT2 both on outputs 1+2 (summed), OUT3 on outputs 5+6.
DeviceSettings routedSettings() {
    DeviceSettings settings;
    settings.inputStarts = {4, 0, 0, -1};
    settings.outputStarts = {0, 0, 4, -1};
    return settings;
}
} // namespace

BESSEL_TEST(standalone_routing_opens_only_the_channels_the_pairs_use, "standalone") {
    const auto settings = routedSettings();
    const auto required = requiredChannels(settings, 6, 6);
    CHECK(required.error.empty());
    CHECK(required.inputs == std::vector<bool>({true, true, false, false, true, true}));
    CHECK(required.outputs == std::vector<bool>({true, true, false, false, true, true}));
    const auto routing = routeChannels(settings, required.inputs, required.outputs);
    CHECK(routing.error.empty());
    CHECK(routing.activeInputs == 4 && routing.activeOutputs == 4);
    // The callback lists active channels only: device input 5 is index 2.
    CHECK((routing.inputs[0] == std::array<std::int32_t, 2>{2, 3}));
    CHECK((routing.inputs[1] == std::array<std::int32_t, 2>{0, 1}));
    CHECK((routing.inputs[2] == std::array<std::int32_t, 2>{0, 1}));
    CHECK((routing.inputs[3] == std::array<std::int32_t, 2>{-1, -1}));
    CHECK((routing.outputs[2] == std::array<std::int32_t, 2>{2, 3}));
    CHECK(routing.conflicts.size() == 2);
    CHECK(routing.conflicts[0] == "OUT1 and OUT2 share device output 1 (summed)");
    // A mono main pair takes one channel.
    auto mono = settings;
    mono.inputChannels = 1;
    mono.outputChannels = 1;
    mono.inputStarts = {5, -1, -1, -1};
    mono.outputStarts = {1, -1, -1, -1};
    const auto narrow = requiredChannels(mono, 6, 6);
    CHECK(narrow.inputs == std::vector<bool>({false, false, false, false, false, true}));
    CHECK(narrow.outputs == std::vector<bool>({false, true, false, false, false, false}));
    // A stereo pair on the last channel keeps the first; the second is silent.
    auto last = settings;
    last.inputStarts = {5, -1, -1, -1};
    const auto edge = requiredChannels(last, 6, 6);
    CHECK(edge.error.empty() && edge.inputs[5]);
    CHECK((routeChannels(last, edge.inputs, edge.outputs).inputs[0] == std::array<std::int32_t, 2>{0, -1}));
    // Past the device, or a channel the device did not open: refused, by name.
    auto past = settings;
    past.outputStarts[2] = 6;
    CHECK(requiredChannels(past, 6, 6).error == "OUT3 is set to device output 7, which this device does not have");
    auto opened = required;
    opened.outputs[4] = false;
    CHECK(routeChannels(settings, opened.inputs, opened.outputs).error == "OUT3: device output 5 did not open");
}

BESSEL_TEST(standalone_routed_pairs_play_through_the_processor_without_allocation, "standalone") {
    for (const bool inPlace : {false, true}) {
        BesselProcessor processor(BesselProcessor::Interfaces::standalone);
        restore(processor, routedRig());
        StandaloneBridge bridge(processor);
        const auto settings = routedSettings();
        const auto required = requiredChannels(settings, 6, 6);
        CHECK(bridge.prepare(48000, 16, routeChannels(settings, required.inputs, required.outputs)));
        CHECK(bridge.error().empty());
        // Active device inputs 1, 2, 5, 6 and outputs 1, 2, 5, 6.
        std::array<std::array<float, 129>, 4> device{}, played{};
        const std::array<float, 4> levels{.1f, .2f, .3f, .4f};
        for (std::size_t c = 0; c < 4; ++c) device[c].fill(levels[c]);
        const float *in[] = {device[0].data(), device[1].data(), device[2].data(), device[3].data()};
        // In place: each output is one of the inputs' own memory, permuted.
        float *out[] = {inPlace ? device[2].data() : played[0].data(), inPlace ? device[3].data() : played[1].data(),
                        inPlace ? device[0].data() : played[2].data(), inPlace ? device[1].data() : played[3].data()};
        {
            AllocationProbe probe;
            bridge.audioDeviceIOCallbackWithContext(in, 4, out, 4, 129, {});
        }
        CHECK(allocationCount == 0);
        CHECK(deallocationCount == 0);
        // Device outputs 1+2: OUT1 (IN1 = inputs 5+6) plus OUT2 (IN2 = inputs 1+2).
        // Device outputs 5+6: OUT3 (IN3 = inputs 1+2).
        const std::array<float, 4> expected{.3f + .1f, .4f + .2f, .1f, .2f};
        for (std::size_t c = 0; c < 4; ++c)
            for (std::size_t f = 0; f < 129; ++f) CHECK_NEAR(out[c][f], expected[c], 1e-6);
        const auto inputs = bridge.takeInputPeaks(), outputs = bridge.takeOutputPeaks();
        CHECK_NEAR(inputs[0], .4f, 1e-6);
        CHECK_NEAR(inputs[2], .2f, 1e-6);
        CHECK(inputs[3] == 0);
        CHECK_NEAR(outputs[1], .2f, 1e-6);
        CHECK(outputs[3] == 0);
        CHECK(bridge.takeInputPeaks()[0] == 0);
        bridge.stop();
    }
}

BESSEL_TEST(standalone_processor_has_every_pair_and_the_plugin_keeps_its_buses, "standalone") {
    BesselProcessor plugin, standalone(BesselProcessor::Interfaces::standalone);
    CHECK(plugin.getBusCount(true) == 2 && plugin.getBusCount(false) == 1);
    CHECK(!plugin.isStandalone());
    CHECK(standalone.getBusCount(true) == 4 && standalone.getBusCount(false) == 4);
    const auto pluginState = plugin.readEditorState(), standaloneState = standalone.readEditorState();
    for (std::size_t pair = 0; pair < 4; ++pair) {
        CHECK(pluginState.inputs[pair].available == (pair < 2));
        CHECK(pluginState.outputs[pair].available == (pair == 0));
        CHECK(standaloneState.inputs[pair].available);
        CHECK(standaloneState.outputs[pair].available);
    }
    // The Standalone accepts only its fixed set of buses, the main pair's width aside.
    auto layout = standalone.getBusesLayout();
    layout.outputBuses.set(2, juce::AudioChannelSet::mono());
    CHECK(!standalone.checkBusesLayoutSupported(layout));
    CHECK(!interfaceAvailable(false, 1, {2, 2, 2}));
    CHECK(interfaceAvailable(false, 3, {2, 2, 2, 2, 3}));
    CHECK(!interfaceAvailable(true, 4, {2, 2, 2, 2, 3}));
}

// MIDI from the input device reaches the Control Map on the next audio
// callback: CC 7 on channel 1 drives g gain 0..2 (immediate), so the output is
// the input times 2 x value / 127. (g itself belongs to Host Slot 001, the
// input level, so a second gain h is mapped.)
BESSEL_TEST(standalone_midi_input_reaches_the_control_map_without_allocation, "standalone") {
    RigPreset p;
    p.graph.rigId = "midi";
    p.graph.nodes = {{"in", "utility.input", 2}, {"g", "utility.gain", 2}, {"out", "utility.output", 2}};
    p.graph.connections = {{"in", "out", "g", "in"}, {"g", "out", "out", "in"}};
    p.controls.baseValues = {{{"g", "gain"}, 1}};
    p.controls.hostSlots = {{0, {"g", "gain"}, .53125f}};
    std::array<float, 64> left{}, right{}, outL{}, outR{};
    const float *in[] = {left.data(), right.data()};
    float *out[] = {outL.data(), outR.data()};
    BesselProcessor second(BesselProcessor::Interfaces::standalone, true);
    p.graph.nodes.push_back({"h", "utility.gain", 2});
    p.graph.connections = {{"in", "out", "g", "in"}, {"g", "out", "h", "in"}, {"h", "out", "out", "in"}};
    p.controls.baseValues.push_back({{"h", "gain"}, 1});
    p.controls.bindings = {{"m", midiCcSourceId(1, 7), {{"h", "gain"}, 0, 2, 1}, "", TakeoverPolicy::immediate}};
    restore(second, HostState{p});
    StandaloneBridge routed(second);
    CHECK(routed.prepare(48000, 64, 2, 2));
    const auto run = [&] {
        for (int block = 0; block < 4; ++block) {
            left.fill(.5f);
            right.fill(.5f);
            routed.audioDeviceIOCallbackWithContext(in, 2, out, 2, 64, {});
        }
        return outL[63];
    };
    CHECK_NEAR(run(), .5f, 1e-5);
    routed.handleIncomingMidiMessage(nullptr, juce::MidiMessage::controllerEvent(1, 7, 127));
    {
        AllocationProbe probe;
        left.fill(.5f);
        right.fill(.5f);
        routed.audioDeviceIOCallbackWithContext(in, 2, out, 2, 64, {});
    }
    CHECK(allocationCount == 0 && deallocationCount == 0);
    CHECK_NEAR(run(), 1.f, 1e-5); // .5 x 2.
    routed.handleIncomingMidiMessage(nullptr, juce::MidiMessage::controllerEvent(2, 7, 0)); // Other channel.
    CHECK_NEAR(run(), 1.f, 1e-5);
    // A full queue drops (and counts) instead of waiting.
    for (int i = 0; i < 1100; ++i)
        routed.handleIncomingMidiMessage(nullptr, juce::MidiMessage::controllerEvent(1, 7, 64));
    CHECK(routed.droppedMidi() > 0);
    CHECK_NEAR(run(), 2 * 64.f / 127 * .5f, 1e-5);
    routed.stop();
}

// Global Setup in the Standalone: a trim per input pair before the processor, and Global EQ on
// each output pair after it; both without allocation, the EQ only once it is turned on (off, the
// output is exactly what the processor made).
BESSEL_TEST(standalone_input_trim_and_global_eq, "standalone") {
    BesselProcessor processor(BesselProcessor::Interfaces::standalone);
    StandaloneBridge bridge(processor);
    CHECK(bridge.prepare(48000, 64, 2, 2));
    constexpr int frames = 9600;
    std::vector<float> left(frames), right(frames), outLeft(frames), outRight(frames);
    const auto play = [&](double hz) {
        for (int i = 0; i < frames; ++i)
            left[static_cast<std::size_t>(i)] = right[static_cast<std::size_t>(i)] =
                static_cast<float>(.1 * std::sin(2 * 3.14159265358979323846 * hz * i / 48000));
        const float *in[] = {left.data(), right.data()};
        float *out[] = {outLeft.data(), outRight.data()};
        for (int at = 0; at < frames; at += 480) {
            const float *i2[] = {in[0] + at, in[1] + at};
            float *o2[] = {out[0] + at, out[1] + at};
            AllocationProbe probe;
            bridge.audioDeviceIOCallbackWithContext(i2, 2, o2, 2, 480, {});
        }
        CHECK(allocationCount == 0 && deallocationCount == 0);
        float peak = 0;
        for (int i = frames / 2; i < frames; ++i) peak = std::max(peak, std::abs(outLeft[static_cast<std::size_t>(i)]));
        return peak;
    };
    const float plain = play(1000);
    const auto dry = outLeft;
    CHECK(plain > .05f);
    bridge.setInputTrims({6, 0, 0, 0});
    CHECK_NEAR(play(1000) / plain, std::pow(10.f, 6.f / 20), .01);
    bridge.setInputTrims({});
    // +12 dB at 1 kHz on OUT1: 1 kHz four times as loud, 100 Hz about as it was.
    std::array<OutputEq, devicePairs> eq{};
    eq[0].bands[2] = {true, 0, 0, 1000, 12, 2};
    bridge.setGlobalEq(eq);
    play(1000);
    CHECK(outLeft == dry); // Off: exactly what the processor made.
    eq[0].on = true;
    bridge.setGlobalEq(eq);
    CHECK_NEAR(play(1000) / plain, std::pow(10.f, 12.f / 20), .1);
    const float low = play(100);
    eq[0].on = false;
    bridge.setGlobalEq(eq);
    CHECK_NEAR(low / play(100), 1, .05);
    // Out of range comes in limited: +40 dB plays as +12.
    eq[0].on = true;
    eq[0].bands[2].gainDb = 40;
    bridge.setGlobalEq(eq);
    CHECK_NEAR(play(1000) / plain, std::pow(10.f, 12.f / 20), .1);
    bridge.stop();
}

// Each output pair has its own Global EQ: OUT3's (a +12 dB low shelf) changes OUT3 only, OUT1
// and OUT2 (summed on device outputs 1+2) stay exactly as they were; each pair's spectrum tap
// has what it played.
BESSEL_TEST(standalone_global_eq_is_per_output_pair, "standalone") {
    BesselProcessor processor(BesselProcessor::Interfaces::standalone);
    restore(processor, routedRig());
    StandaloneBridge bridge(processor);
    CHECK(bridge.preparedRate() == 0); // Not prepared: the editor draws the curves for 48 kHz.
    std::array<OutputEq, devicePairs> eq{};
    eq[2].on = true;
    eq[2].bands[0] = {true, 1, 0, 200, 12, 1};
    bridge.setGlobalEq(eq); // Before the device starts: taken at once.
    const auto settings = routedSettings();
    const auto required = requiredChannels(settings, 6, 6);
    CHECK(bridge.prepare(48000, 128, routeChannels(settings, required.inputs, required.outputs)));
    CHECK(bridge.preparedRate() == 48000); // The rate the curves are drawn for.
    std::array<std::array<float, 128>, 4> device{}, played{};
    const std::array<float, 4> levels{.1f, .2f, .3f, .4f};
    for (int block = 0; block < 40; ++block) { // Constant levels: the shelf settles at +12 dB.
        for (std::size_t c = 0; c < 4; ++c) device[c].fill(levels[c]);
        const float *in[] = {device[0].data(), device[1].data(), device[2].data(), device[3].data()};
        float *out[] = {played[0].data(), played[1].data(), played[2].data(), played[3].data()};
        AllocationProbe probe;
        bridge.audioDeviceIOCallbackWithContext(in, 4, out, 4, 128, {});
    }
    CHECK(allocationCount == 0);
    const float shelf = std::pow(10.f, 12.f / 20);
    CHECK(played[0][127] == .3f + .1f); // OUT1 + OUT2, untouched.
    CHECK(played[1][127] == .4f + .2f);
    CHECK_NEAR(played[2][127], .1f * shelf, .002); // OUT3 (IN3 = inputs 1+2), shelved.
    CHECK_NEAR(played[3][127], .2f * shelf, .004);
    std::vector<float> left, right;
    CHECK(bridge.readOutput(2, left, right, 4096));
    CHECK_NEAR(left.back(), .1f * shelf, .002);
    CHECK(bridge.readOutput(0, left, right, 4096));
    CHECK_NEAR(left.back(), .3f, 1e-6);
    CHECK(!bridge.readOutput(3, left, right, 4096)); // OUT4 is not routed: nothing played.
    bridge.stop();
}

// Changes while playing glide (no step larger than the music's own), turning an output's EQ on
// or off crossfades, and silence after it leaves no subnormal numbers.
BESSEL_TEST(standalone_global_eq_changes_glide_and_silence_settles, "standalone") {
    BesselProcessor processor(BesselProcessor::Interfaces::standalone);
    StandaloneBridge bridge(processor);
    CHECK(bridge.prepare(48000, 64, 2, 2));
    constexpr int frames = 48000;
    std::vector<float> in(frames), out(frames), outRight(frames);
    for (int i = 0; i < frames; ++i) in[static_cast<std::size_t>(i)] = static_cast<float>(.2 * std::sin(2 * 3.14159265358979323846 * 220 * i / 48000));
    std::array<OutputEq, devicePairs> eq{};
    eq[0].bands[1] = {true, 0, 0, 220, 0, 1};
    std::array<float, 4> switchSteps{};
    const auto run = [&](const std::vector<std::pair<int, std::array<OutputEq, devicePairs>>> &changes) {
        for (int at = 0; at < frames; at += 64) {
            for (const auto &[when, settings] : changes)
                if (when == at) bridge.setGlobalEq(settings);
            const float *i2[] = {in.data() + at, in.data() + at};
            float *o2[] = {out.data() + at, outRight.data() + at};
            AllocationProbe probe;
            bridge.audioDeviceIOCallbackWithContext(i2, 2, o2, 2, 64, {});
        }
        CHECK(allocationCount == 0);
    };
    const auto step = [&](int from, int to) {
        float s = 0;
        for (int i = std::max(from, 1); i < to; ++i) s = std::max(s, std::abs(out[static_cast<std::size_t>(i)] - out[static_cast<std::size_t>(i - 1)]));
        return s;
    };
    auto on = eq;
    on[0].on = true;
    auto loud = on;
    loud[0].bands[1].gainDb = 12;
    auto moved = loud;
    moved[0].bands[1].frequencyHz = 2000;
    moved[0].bands[1].q = 8;
    run({{0, eq}, {9600, on}, {19200, loud}, {28800, moved}, {38400, eq}});
    const float steady = step(1000, 9600), loudSteady = step(25000, 28800);
    std::printf("  steady %.4f, +12 dB steady %.4f; changes: on %.4f, +12 dB %.4f, moved %.4f, off %.4f\n", steady,
                loudSteady, step(9600, 12000), step(19200, 25000), step(28800, 33000), step(38400, 42000));
    CHECK(step(9600, 12000) <= steady * 1.05f);       // On (flat): nothing to hear.
    CHECK(step(19200, 25000) <= loudSteady * 1.05f);  // Up to +12 dB: no faster than the louder sine.
    CHECK(step(28800, 33000) <= loudSteady * 1.05f);  // The peak moves away.
    CHECK(step(38400, 42000) <= loudSteady * 1.05f);  // Off: back down.
    // A band switched on, its type changed, its slope changed (a +6 dB band at 220 Hz, on the sine).
    auto bandOff = on;
    bandOff[0].bands[2] = {false, 0, 0, 220, 6, 1};
    auto bandOn = bandOff;
    bandOn[0].bands[2].on = true;
    auto shelf = bandOn;
    shelf[0].bands[2].type = 1;
    auto pass = shelf;
    pass[0].bands[2] = {true, 3, 0, 300, 0, 1};
    auto steeper = pass;
    steeper[0].bands[2].slope = 1;
    run({{0, bandOff}, {9600, bandOn}, {19200, shelf}, {28800, pass}, {38400, steeper}});
    const float quiet = step(1000, 9600), boosted = step(14000, 19200);
    switchSteps = {step(9600, 9800), step(19200, 19400), step(28800, 29000), step(38400, 38600)};
    std::printf("  switches: steady %.4f / %.4f; band on %.4f, peak->shelf %.4f, ->high-pass %.4f, 12->24 dB %.4f\n", quiet,
                boosted, switchSteps[0], switchSteps[1], switchSteps[2], switchSteps[3]);
    CHECK(switchSteps[0] <= boosted * 1.05f && switchSteps[1] <= boosted * 1.05f); // On, and peak to shelf: no click.
    // Changing to a pass filter or its slope clears the band's filter state and clicks (12 and 7.6
    // times the sine's own step on 12-03): the Parametric EQ's existing behaviour, left for a decision.
    // Silence after a boost: the filters' state decays without subnormal numbers.
    std::fill(in.begin() + 1000, in.end(), 0.f);
    run({{0, loud}});
    for (int i = 24000; i < frames; ++i) CHECK(std::fpclassify(out[static_cast<std::size_t>(i)]) != FP_SUBNORMAL);
    bridge.stop();
}

// The Standalone's MIDI output: what the processor sends (a Scene's MIDI) is queued for the
// output port, in order, without allocation; MIDI that came in never is. Mute silences every
// output.
BESSEL_TEST(standalone_midi_out_and_output_mute, "standalone") {
    BesselProcessor processor(BesselProcessor::Interfaces::standalone, true);
    StandaloneBridge bridge(processor);
    CHECK(bridge.prepare(48000, 64, 2, 2));
    std::vector<float> left(256, .25f), right(256, .25f), outLeft(256), outRight(256);
    const auto block = [&] {
        const float *in[] = {left.data(), right.data()};
        float *out[] = {outLeft.data(), outRight.data()};
        AllocationProbe probe;
        bridge.audioDeviceIOCallbackWithContext(in, 2, out, 2, 256, {});
    };
    const auto settle = [&] {
        for (int i = 0; i < 30; ++i) {
            block();
            const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            while (processor.readEditorState().editorBusy && std::chrono::steady_clock::now() < end)
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    };
    const auto drain = [&] {
        std::vector<std::array<std::uint8_t, 3>> got;
        std::array<std::uint8_t, 3> m{};
        int n = 0;
        while (bridge.takeMidiOut(m, n)) got.push_back(m);
        return got;
    };
    settle();
    // Incoming MIDI: never sent out.
    bridge.handleIncomingMidiMessage(nullptr, juce::MidiMessage::controllerEvent(1, 7, 100));
    bridge.handleIncomingMidiMessage(nullptr, juce::MidiMessage::programChange(1, 3));
    block();
    CHECK(drain().empty());
    // Scenes on, Scene 2 sends PC 5 on channel 2 and CC 20 = 100.
    // A request refused while the processor is busy (as a click would be) is made again.
    const auto accepted = [&](const std::function<bool(NativeEditToken)> &request) {
        for (int attempt = 0; attempt < 500; ++attempt) {
            const auto state = processor.readEditorState();
            if (state.editToken && !state.editorBusy && request(*state.editToken)) return true;
            block();
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    };
    CHECK(accepted([&](NativeEditToken t) { return processor.requestEditorScene(1, t); })); settle();
    CHECK(accepted([&](NativeEditToken t) {
        return processor.requestEditorSceneMidi(1, {{SceneMidiKind::programChange, 2, 5, 0}, {SceneMidiKind::controlChange, 2, 20, 100}}, t);
    }));
    settle();
    drain();
    CHECK(accepted([&](NativeEditToken t) { return processor.requestEditorScene(0, t); })); settle();
    drain();
    CHECK(accepted([&](NativeEditToken t) { return processor.requestEditorScene(1, t); }));
    block();
    const auto sent = drain();
    CHECK(sent.size() == 2);
    if (sent.size() == 2) {
        CHECK(sent[0][0] == 0xc1 && sent[0][1] == 5);
        CHECK(sent[1][0] == 0xb1 && sent[1][1] == 20 && sent[1][2] == 100);
    }
    CHECK(allocationCount == 0);
    // Mute: silence out, then sound again.
    bridge.setOutputMuted(true);
    block();
    CHECK(std::all_of(outLeft.begin(), outLeft.end(), [](float v) { return v == 0; }));
    bridge.setOutputMuted(false);
    block();
    CHECK(std::any_of(outLeft.begin(), outLeft.end(), [](float v) { return v != 0; }));
    bridge.stop();
}

namespace {
// A DI file of `seconds` at 48 kHz, mono 32-bit float, in a private folder.
juce::File auditionDi(const juce::String &name, double seconds, const std::function<float(int)> &sample) {
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
                            .getChildFile("bessel-audition-processor-" + juce::String(getpid()));
    folder.createDirectory();
    const auto file = folder.getChildFile(name);
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(file);
    auto writer = juce::WavAudioFormat().createWriterFor(
        stream, juce::AudioFormatWriterOptions{}.withSampleRate(48000).withNumChannels(1).withBitsPerSample(32)
                    .withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    CHECK(writer != nullptr);
    const int frames = static_cast<int>(seconds * 48000);
    juce::AudioBuffer<float> buffer(1, frames);
    for (int n = 0; n < frames; ++n) buffer.setSample(0, n, sample(n));
    CHECK(writer->writeFromAudioSampleBuffer(buffer, 0, frames));
    return file;
}
bool auditionReady(BesselProcessor &p) {
    for (int i = 0; i < 2000 && p.readAudition().clip == AuditionReading::Clip::loading; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    return p.readAudition().clip == AuditionReading::Clip::ready;
}
float diSample(int n) { return .3f * static_cast<float>(std::sin(2 * 3.14159265358979323846 * 330 * n / 48000.0)); }
} // namespace

// DI audition in the processor: loaded, it never plays by itself (load, prepare, host state);
// playing, it replaces the live input (the default rig passes it unchanged) with no allocation over
// loop wraps, a loop change, a restart and a stop; an offline render never gets it.
BESSEL_TEST(audition_replaces_the_live_input_only_when_asked, "standalone") {
    BesselProcessor p;
    p.prepareToPlay(48000, 128);
    CHECK(p.lastError().empty());
    const auto file = auditionDi("di.wav", 1, diSample);
    CHECK(p.auditionLoad(file.getFullPathName().toStdString()));
    CHECK(auditionReady(p));
    juce::AudioBuffer<float> audio(2, 128);
    juce::MidiBuffer midi;
    std::vector<float> out;
    const auto play = [&](int blocks, float live, bool probe) {
        out.clear();
        for (int b = 0; b < blocks; ++b) {
            for (int c = 0; c < 2; ++c) std::fill_n(audio.getWritePointer(c), 128, live);
            if (probe) {
                AllocationProbe allocations;
                p.processBlock(audio, midi);
                CHECK(allocationCount == 0 && deallocationCount == 0);
            } else p.processBlock(audio, midi);
            out.insert(out.end(), audio.getReadPointer(0), audio.getReadPointer(0) + 128);
        }
    };
    play(50, .5f, false);
    CHECK(std::all_of(out.begin(), out.end(), [](float v) { return std::abs(v - .5f) < 1e-6f; }));
    CHECK(!p.readAudition().playing);
    // Played: the DI from the loop start (after the 10 ms crossover), the live input gone.
    p.auditionLoop(.2, .4);
    CHECK(p.auditionPlay(true));
    play(375, .5f, true); // One second: about five loop wraps.
    for (std::size_t n = 480; n < 9600; ++n) CHECK(std::abs(out[n] - diSample(static_cast<int>(n) + 9600)) < 1e-5f);
    p.auditionLoop(.5, .9);
    play(100, .5f, true);
    CHECK(p.auditionPlay(false));
    play(20, .5f, true);
    CHECK(std::abs(out.back() - .5f) < 1e-6f);
    // An offline render: the live input, whatever the audition is doing.
    CHECK(p.auditionPlay(true));
    p.setNonRealtime(true);
    play(20, .5f, false);
    CHECK(std::all_of(out.begin(), out.end(), [](float v) { return std::abs(v - .5f) < 1e-6f; }));
    p.setNonRealtime(false);
    // A host state and a new prepare stop it; at 96 kHz the DI is converted again, still stopped.
    juce::MemoryBlock saved;
    p.getStateInformation(saved);
    p.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(!p.readAudition().playing);
    CHECK(p.auditionPlay(true));
    p.releaseResources();
    p.prepareToPlay(96000, 128);
    CHECK(auditionReady(p));
    CHECK(!p.readAudition().playing);
    CHECK(std::abs(p.readAudition().seconds - 1) < 1e-9);
    CHECK(p.auditionPlay(true));
    play(200, .5f, true);
    float peak = 0;
    for (std::size_t n = 960; n < out.size(); ++n) peak = std::max(peak, std::abs(out[n]));
    CHECK(std::abs(peak - .3f) < .01f);
    // A file that is not audio: refused with a reason, the old DI gone, nothing playing.
    const auto bad = file.getSiblingFile("bad.wav");
    CHECK(bad.replaceWithText("not audio"));
    CHECK(p.auditionLoad(bad.getFullPathName().toStdString()));
    CHECK(!auditionReady(p) && !p.readAudition().error.empty() && !p.readAudition().playing);
    file.getParentDirectory().deleteRecursively();
}

// In the Standalone the DI goes in after the input trim (it is not trimmed again) and replaces the
// device input.
BESSEL_TEST(standalone_audition_is_not_trimmed_and_mutes_the_device_input, "standalone") {
    BesselProcessor processor(BesselProcessor::Interfaces::standalone);
    StandaloneBridge bridge(processor);
    CHECK(bridge.prepare(48000, 64, 2, 2));
    const auto file = auditionDi("bridge.wav", 1, diSample);
    CHECK(processor.auditionLoad(file.getFullPathName().toStdString()));
    CHECK(auditionReady(processor));
    bridge.setInputTrims({6, 0, 0, 0});
    CHECK(processor.auditionPlay(true));
    std::vector<float> live(480, .5f), outLeft(480), outRight(480);
    float peak = 0;
    for (int block = 0; block < 100; ++block) {
        const float *in[] = {live.data(), live.data()};
        float *out[] = {outLeft.data(), outRight.data()};
        AllocationProbe probe;
        bridge.audioDeviceIOCallbackWithContext(in, 2, out, 2, 480, {});
        CHECK(allocationCount == 0 && deallocationCount == 0);
        if (block >= 2)
            for (const float v : outLeft) peak = std::max(peak, std::abs(v));
    }
    CHECK(std::abs(peak - .3f) < .005f); // The DI's own level: no trim, no live input under it.
    bridge.stop();
    file.getParentDirectory().deleteRecursively();
}

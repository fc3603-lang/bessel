// Step 11, performance controls: module Channels, Scene Ignore / Revert, Modifiers.
#include "bessel/control/control_runtime.hpp"
#include "bessel/persistence/state_codec.hpp"
#include "support/test_harness.hpp"

using namespace bessel;

namespace {
RigPreset channelRig() {
    RigPreset p;
    p.graph.rigId = "channels";
    p.graph.nodes = {{"in", "utility.input", 1}, {"drive", "drive.overdrive", 1}, {"out", "utility.output", 1}};
    p.graph.connections = {{"in", "out", "drive", "in"}, {"drive", "out", "out", "in"}};
    ChannelSet set{"drive", 1, {{{{"drive", "drive"}, 2}}, {{{"drive", "drive"}, 7}}}};
    p.controls.channels = {set};
    p.controls.scenes = {{"one", {}, {}, {{"drive", 0}}}, {"two", {}, {}, {{"drive", 1}}}};
    p.controls.defaultScene = "one";
    p.controls.sceneIgnore = {"drive"};
    p.controls.sceneRevert = false;
    ModifierDefinition lfo;
    lfo.id = "lfo1";
    lfo.rateHz = 2;
    lfo.targets = {{{"drive", "tone"}, 20, 80, 1}};
    ModifierDefinition steps;
    steps.id = "seq1";
    steps.kind = ModifierKind::sequencer;
    steps.division = 3;
    steps.steps = {0, .5f, 1};
    p.controls.modifiers = {lfo, steps};
    return p;
}
} // namespace

// Schema 7 holds Channels, the Scenes' Channel choices, Scene Ignore, Revert and Modifiers;
// a schema-6 file opens with none of them (Revert on, as Scenes behaved), and a rig that has
// any cannot be written as schema 6. Invalid ones are refused.
BESSEL_TEST(schema_7_holds_channels_ignore_revert_and_modifiers, "control") {
    const auto p = channelRig();
    auto bytes = encodePreset(p);
    CHECK(bytes);
    auto decoded = decodePreset(*bytes.value);
    CHECK(decoded && !decoded.migrated);
    CHECK(decoded.value->controls.channels == p.controls.channels);
    CHECK(decoded.value->controls.scenes == p.controls.scenes);
    CHECK(decoded.value->controls.sceneIgnore == p.controls.sceneIgnore && !decoded.value->controls.sceneRevert);
    CHECK(decoded.value->controls.modifiers == p.controls.modifiers);
    CHECK(!encodePresetAsSchema(p, 6));
    auto plain = p;
    plain.controls = {};
    plain.controls.scenes = {{"one", {}, {}, {}}};
    auto six = encodePresetAsSchema(plain, 6);
    CHECK(six);
    auto opened = decodePreset(*six.value);
    CHECK(opened && opened.migrated && opened.value->controls.channels.empty() && opened.value->controls.sceneRevert &&
          opened.value->controls.modifiers.empty() && opened.value->controls.scenes[0].channels.empty());
    // Refused: one Channel, a choice past the module's Channels, a Channel holding another
    // module's value, a sequencer with no steps.
    const auto refused = [](RigPreset bad) { return !encodePreset(bad); };
    auto bad = p;
    bad.controls.channels[0].values.resize(1);
    bad.controls.channels[0].channel = 0;
    bad.controls.scenes[1].channels[0].channel = 0;
    CHECK(refused(bad));
    bad = p;
    bad.controls.scenes[1].channels[0].channel = 2;
    CHECK(refused(bad));
    bad = p;
    bad.controls.channels[0].values[0][0].address.instanceId = "other";
    CHECK(refused(bad));
    bad = p;
    bad.controls.modifiers[1].steps.clear();
    CHECK(refused(bad));
}

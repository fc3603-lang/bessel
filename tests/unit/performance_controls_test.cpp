// Step 11, performance controls: module Channels, Scene Ignore / Revert, Modifiers.
#include "bessel/application/graph_edit.hpp"
#include "bessel/application/rig_service.hpp"
#include "bessel/control/control_runtime.hpp"
#include "bessel/engine/realtime_engine.hpp"
#include "bessel/modules/effects.hpp"
#include "bessel/persistence/state_codec.hpp"
#include "support/allocation_probe.hpp"
#include "support/test_harness.hpp"
#include <array>

using namespace bessel;
using namespace bessel::test;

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
    p.controls.sceneRevert = true;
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
// a schema-6 file opens with none of them (Revert off: edits stay, as Scenes behaved), and a rig that has
// any cannot be written as schema 6. Invalid ones are refused.
BESSEL_TEST(schema_7_holds_channels_ignore_revert_and_modifiers, "control") {
    const auto p = channelRig();
    auto bytes = encodePreset(p);
    CHECK(bytes);
    auto decoded = decodePreset(*bytes.value);
    CHECK(decoded && !decoded.migrated);
    CHECK(decoded.value->controls.channels == p.controls.channels);
    CHECK(decoded.value->controls.scenes == p.controls.scenes);
    CHECK(decoded.value->controls.sceneIgnore == p.controls.sceneIgnore && decoded.value->controls.sceneRevert);
    CHECK(decoded.value->controls.modifiers == p.controls.modifiers);
    CHECK(!encodePresetAsSchema(p, 6));
    auto plain = p;
    plain.controls = {};
    plain.controls.scenes = {{"one", {}, {}, {}}};
    auto six = encodePresetAsSchema(plain, 6);
    CHECK(six);
    auto opened = decodePreset(*six.value);
    CHECK(opened && opened.migrated && opened.value->controls.channels.empty() && !opened.value->controls.sceneRevert &&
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

namespace {
std::unique_ptr<PreparedControl> prep(const RigPreset &p, std::optional<ControlFrame> restore = {}) {
    auto c = compileControl(p, makeBuiltinCatalog(p), {}, restore ? RigLoadMode::restoreDaw : RigLoadMode::replaceRig,
                            std::move(restore));
    for (const auto &d : c.diagnostics) std::fprintf(stderr, "%s\n", d.message.c_str());
    CHECK(c);
    c.control->activate(1, nullptr);
    c.control->publish();
    return std::move(c.control);
}
std::unique_ptr<PreparedControl> edit(const PreparedControl &from, const RigPreset &to, std::uint64_t generation) {
    auto c = compileControl(to, makeBuiltinCatalog(to), {}, RigLoadMode::sameRigEdit);
    for (const auto &d : c.diagnostics) std::fprintf(stderr, "%s\n", d.message.c_str());
    CHECK(c);
    CHECK(c.control->prepareTransition(from).empty());
    c.control->activate(generation, &from);
    c.control->publish();
    return std::move(c.control);
}
ControlFrame frame(PreparedControl &c) {
    c.publish();
    auto f = c.snapshot();
    CHECK(f);
    return *f;
}
float value(PreparedControl &c, std::string_view instance, std::string_view parameter) {
    for (const auto &p : frame(c).state.parameters)
        if (p.address.instanceId == instance && p.address.parameterId == parameter) return p.effectiveValue;
    CHECK(false);
    return -1;
}
ControlCommand command(ControlCommandKind kind, std::string id = {}, float v = 0, ParameterAddress address = {}) {
    ControlCommand c;
    c.kind = kind;
    c.id = std::move(id);
    c.value = v;
    c.address = std::move(address);
    c.generation = 1;
    return c;
}
// A drive with Channels A (drive 2) and B (drive 7) and a delay without; three Scenes: A, B,
// A again, the drive bypassed in the second. As the editor makes Scenes, every parameter has
// a value in every Scene (the drive's drive too: 5, unused while the drive has Channels).
RigPreset scenesWithChannels() {
    RigPreset p;
    p.graph.rigId = "channels";
    p.graph.nodes = {{"in", "utility.input", 1}, {"drive", "drive.overdrive", 1}, {"delay", "delay.digital", 1},
                     {"out", "utility.output", 1}};
    p.graph.connections = {{"in", "out", "drive", "in"}, {"drive", "out", "delay", "in"}, {"delay", "out", "out", "in"}};
    p.controls.channels = {{"drive", 0, {{{{"drive", "drive"}, 2}, {{"drive", "tone"}, 40}}, {{{"drive", "drive"}, 7}}}}};
    for (int s = 0; s < 3; ++s) {
        SceneDefinition scene{"s" + std::to_string(s + 1), {}, {}, {{"drive", s == 1 ? 1u : 0u}}};
        for (const auto &d : effectParameters("drive.overdrive"))
            scene.values.push_back({{"drive", d.id}, d.id == "drive" ? 5.f : d.id == "bypass" ? (s == 1 ? 1.f : 0.f) : d.defaultValue});
        scene.values.push_back({{"delay", "mix"}, 10.f * static_cast<float>(s + 1)});
        p.controls.scenes.push_back(std::move(scene));
    }
    p.controls.defaultScene = "s1";
    return p;
}
} // namespace

// A Scene selects a Channel: the drive's values are the Channel's (its own Scene values unused);
// a Channel holding no value of a parameter leaves it at its base value; bypass and the delay
// (no Channels) stay per Scene. An edit in a Scene is heard in every Scene on that Channel and
// in no other. Selecting a Channel in a Scene is that Scene's choice from then on.
BESSEL_TEST(channels_selected_by_scenes_and_shared, "control") {
    auto c = prep(scenesWithChannels());
    CHECK(value(*c, "drive", "drive") == 2 && value(*c, "drive", "tone") == 40 && value(*c, "delay", "mix") == 10);
    CHECK(c->apply(command(ControlCommandKind::scene, "s2")) == ControlOutcome::applied);
    CHECK(value(*c, "drive", "drive") == 7 && value(*c, "drive", "bypass") == 1 && value(*c, "delay", "mix") == 20);
    CHECK(value(*c, "drive", "tone") == 50); // B holds no tone: the base value (the default).
    CHECK(c->apply(command(ControlCommandKind::scene, "s1")) == ControlOutcome::applied);
    CHECK(c->apply(command(ControlCommandKind::manual, {}, 3.5f, {"drive", "drive"})) == ControlOutcome::applied);
    CHECK(c->apply(command(ControlCommandKind::scene, "s3")) == ControlOutcome::applied);
    CHECK(value(*c, "drive", "drive") == 3.5f && value(*c, "drive", "bypass") == 0 && value(*c, "delay", "mix") == 30);
    CHECK(c->apply(command(ControlCommandKind::scene, "s2")) == ControlOutcome::applied);
    CHECK(value(*c, "drive", "drive") == 7);
    // Scene 3 takes Channel B; Scene 1 stays on A.
    CHECK(c->apply(command(ControlCommandKind::scene, "s3")) == ControlOutcome::applied);
    CHECK(c->apply(command(ControlCommandKind::channel, "drive", 1)) == ControlOutcome::applied);
    CHECK(value(*c, "drive", "drive") == 7);
    CHECK(c->apply(command(ControlCommandKind::scene, "s1")) == ControlOutcome::applied);
    CHECK(value(*c, "drive", "drive") == 3.5f);
    CHECK(c->apply(command(ControlCommandKind::scene, "s3")) == ControlOutcome::applied);
    CHECK(value(*c, "drive", "drive") == 7);
    // Refused: a Channel the module does not have, a module without Channels.
    CHECK(c->apply(command(ControlCommandKind::channel, "drive", 2)) == ControlOutcome::rejected);
    CHECK(c->apply(command(ControlCommandKind::channel, "delay", 0)) == ControlOutcome::rejected);
    // The snapshot holds the edit, the choices and the stored (unused) Scene values.
    const auto f = frame(*c);
    CHECK(f.document.channels.size() == 1 && f.document.channels[0].values[0][0].value == 3.5f);
    CHECK(f.document.scenes[2].channels[0].channel == 1 && f.document.scenes[0].channels[0].channel == 0);
    CHECK(f.document.scenes[0].values[0].value == 5); // The drive's Scene value, kept but unused.
}

// The live Channels survive a save and restore, and a same-Rig edit; an edit that gives a
// module Channels takes the document's (here A = the drive as it is, B = another value).
BESSEL_TEST(channels_restore_and_same_rig_edit, "control") {
    auto c = prep(scenesWithChannels());
    CHECK(c->apply(command(ControlCommandKind::manual, {}, 4, {"drive", "drive"})) == ControlOutcome::applied);
    CHECK(c->apply(command(ControlCommandKind::scene, "s2")) == ControlOutcome::applied);
    auto saved = frame(*c);
    auto committed = scenesWithChannels();
    committed.controls = saved.document;
    auto restored = prep(committed, saved);
    CHECK(value(*restored, "drive", "drive") == 7);
    CHECK(restored->apply(command(ControlCommandKind::scene, "s1")) == ControlOutcome::applied);
    CHECK(value(*restored, "drive", "drive") == 4);
    // A same-Rig edit (the delay's mix in the document changes; the live state wins, as for
    // Scene values) keeps the live Channel values.
    auto edited = committed;
    edited.controls = frame(*restored).document;
    auto after = edit(*restored, edited, 2);
    CHECK(value(*after, "drive", "drive") == 4);
    CHECK(after->apply(command(ControlCommandKind::channel, "drive", 1)) == ControlOutcome::applied);
    CHECK(value(*after, "drive", "drive") == 7);
    // Giving the delay Channels in an edit: the document's values.
    auto more = edited;
    more.controls = frame(*after).document;
    more.controls.channels.push_back({"delay", 0, {{{{"delay", "mix"}, 33}}, {{{"delay", "mix"}, 66}}}});
    auto withDelay = edit(*after, more, 3);
    CHECK(value(*withDelay, "delay", "mix") == 33);
    CHECK(withDelay->apply(command(ControlCommandKind::channel, "delay", 1)) == ControlOutcome::applied);
    CHECK(value(*withDelay, "delay", "mix") == 66);
}

// Scene Ignore: the module's values are its base values in every Scene, so a Scene switch
// leaves them as they are; an edit is heard in every Scene; making a module Ignore in an edit
// keeps the value it has now; taking Ignore off brings each Scene's stored values back.
BESSEL_TEST(scene_ignore_keeps_a_module_across_scenes, "control") {
    auto plain = scenesWithChannels();
    plain.controls.channels.clear();
    for (auto &scene : plain.controls.scenes) scene.channels.clear();
    auto c = prep(plain);
    CHECK(c->apply(command(ControlCommandKind::scene, "s2")) == ControlOutcome::applied);
    CHECK(value(*c, "delay", "mix") == 20);
    auto ignoring = plain;
    ignoring.controls = frame(*c).document;
    ignoring.controls.sceneIgnore = {"delay"};
    auto ignored = edit(*c, ignoring, 2);
    CHECK(value(*ignored, "delay", "mix") == 20);
    CHECK(ignored->apply(command(ControlCommandKind::scene, "s1")) == ControlOutcome::applied);
    CHECK(value(*ignored, "delay", "mix") == 20 && value(*ignored, "drive", "bypass") == 0);
    CHECK(ignored->apply(command(ControlCommandKind::manual, {}, 45, {"delay", "mix"})) == ControlOutcome::applied);
    CHECK(ignored->apply(command(ControlCommandKind::scene, "s3")) == ControlOutcome::applied);
    CHECK(value(*ignored, "delay", "mix") == 45);
    auto back = plain;
    back.controls = frame(*ignored).document;
    back.controls.sceneIgnore.clear();
    auto restoredScenes = edit(*ignored, back, 3);
    CHECK(value(*restoredScenes, "delay", "mix") == 30);
    CHECK(restoredScenes->apply(command(ControlCommandKind::scene, "s1")) == ControlOutcome::applied);
    CHECK(value(*restoredScenes, "delay", "mix") == 10);
}

// Who owns a parameter (spec A09): a host slot over a Channel or Scene change, a Control Map
// binding holding it over a Channel change; once released, the stored value (Channel) again.
BESSEL_TEST(channel_changes_respect_host_and_held_controls, "control") {
    auto p = scenesWithChannels();
    p.controls.hostSlots = {{1, {"drive", "drive"}, .9f}};
    auto c = prep(p);
    CHECK_NEAR(value(*c, "drive", "drive"), 9, 1e-5);
    CHECK(c->apply(command(ControlCommandKind::channel, "drive", 1)) == ControlOutcome::applied);
    CHECK_NEAR(value(*c, "drive", "drive"), 9, 1e-5);
    CHECK(c->apply(command(ControlCommandKind::scene, "s2")) == ControlOutcome::applied);
    CHECK_NEAR(value(*c, "drive", "drive"), 9, 1e-5);
    auto release = command(ControlCommandKind::releaseHost);
    release.hostSlot = 1;
    CHECK(c->apply(release) == ControlOutcome::applied);
    CHECK(value(*c, "drive", "drive") == 7);
    // An Immediate, then a Hold, Control Map binding moved by its control keeps the parameter
    // through a Channel change.
    for (const auto policy : {TakeoverPolicy::immediate, TakeoverPolicy::hold}) {
        auto mapped = scenesWithChannels();
        mapped.controls.bindings = {{"m", midiCcSourceId(1, 11), {{"drive", "drive"}, 0, 10, 1}, "", policy}};
        auto m = prep(mapped);
        CHECK(m->applyPhysical({midiCcKey(1, 11), .3f}));
        CHECK(m->applyPhysical({midiCcKey(1, 11), .1f}));
        CHECK_NEAR(value(*m, "drive", "drive"), 1, 1e-5);
        CHECK(m->apply(command(ControlCommandKind::channel, "drive", 1)) == ControlOutcome::applied);
        CHECK_NEAR(value(*m, "drive", "drive"), 1, 1e-5);
    }
}

// Making a module Scene Ignore keeps what it plays: with Channels, the Channel of the Scene it
// was made Ignore in (B in Scene 2, drive 7) becomes its base Channel.
BESSEL_TEST(scene_ignore_with_channels_keeps_the_sound, "control") {
    auto c = prep(scenesWithChannels());
    CHECK(c->apply(command(ControlCommandKind::scene, "s2")) == ControlOutcome::applied);
    CHECK(value(*c, "drive", "drive") == 7);
    auto ignored = scenesWithChannels();
    ignored.controls = frame(*c).document;
    ignored.controls.sceneIgnore = {"drive"};
    auto after = edit(*c, ignored, 2);
    CHECK(value(*after, "drive", "drive") == 7);
    CHECK(after->apply(command(ControlCommandKind::scene, "s1")) == ControlOutcome::applied);
    CHECK(value(*after, "drive", "drive") == 7); // Ignore: the same in every Scene.
    CHECK(frame(*after).document.channels[0].channel == 1);
    // Made Ignore in Scene 1 (A, tone 40): Channel B, which has no tone, still plays the base 50.
    auto first = prep(scenesWithChannels());
    CHECK(value(*first, "drive", "tone") == 40);
    auto fromFirst = scenesWithChannels();
    fromFirst.controls = frame(*first).document;
    fromFirst.controls.sceneIgnore = {"drive"};
    auto ignoredFirst = edit(*first, fromFirst, 2);
    CHECK(value(*ignoredFirst, "drive", "tone") == 40);
    CHECK(ignoredFirst->apply(command(ControlCommandKind::channel, "drive", 1)) == ControlOutcome::applied);
    CHECK(value(*ignoredFirst, "drive", "tone") == 50);
}

// An edit that makes a module Scene Ignore, or gives it Channels, leaves a parameter a held
// control owns where the control has it.
BESSEL_TEST(ignore_or_channels_edit_keeps_a_held_control, "control") {
    auto p = scenesWithChannels();
    p.controls.bindings = {{"m", midiCcSourceId(1, 11), {{"delay", "mix"}, 0, 100, 1}, "", TakeoverPolicy::hold}};
    auto c = prep(p);
    CHECK(c->applyPhysical({midiCcKey(1, 11), .5f}));
    CHECK(c->applyPhysical({midiCcKey(1, 11), .8f}));
    CHECK_NEAR(value(*c, "delay", "mix"), 80, 1e-3);
    auto ignored = p;
    ignored.controls = frame(*c).document;
    ignored.controls.sceneIgnore = {"delay"};
    auto after = edit(*c, ignored, 2);
    CHECK_NEAR(value(*after, "delay", "mix"), 80, 1e-3);
    auto channels = p;
    channels.controls = frame(*after).document;
    channels.controls.sceneIgnore.clear();
    channels.controls.channels.push_back({"delay", 0, {{{{"delay", "mix"}, 5}}, {{{"delay", "mix"}, 6}}}});
    auto again = edit(*after, channels, 3);
    CHECK_NEAR(value(*again, "delay", "mix"), 80, 1e-3);
}

// A waiting pickup binding picks up at the value a Channel change gives the parameter (as after
// a Scene change), not at the value it had before.
BESSEL_TEST(pickup_after_a_channel_change_waits_for_the_new_value, "control") {
    auto p = scenesWithChannels();
    p.controls.scenes.clear();
    p.controls.defaultScene.clear();
    p.controls.bindings = {{"m", midiCcSourceId(1, 11), {{"drive", "drive"}, 0, 10, 1}, "", TakeoverPolicy::pickup}};
    auto c = prep(p);
    (void)c->applyPhysical({midiCcKey(1, 11), .1f}); // 1: waiting for Channel A's 2.
    CHECK(value(*c, "drive", "drive") == 2);
    CHECK(c->apply(command(ControlCommandKind::channel, "drive", 1)) == ControlOutcome::applied);
    CHECK(value(*c, "drive", "drive") == 7);
    (void)c->applyPhysical({midiCcKey(1, 11), .3f}); // Crosses 2, not 7: still waiting.
    CHECK(value(*c, "drive", "drive") == 7);
    (void)c->applyPhysical({midiCcKey(1, 11), .8f}); // Crosses 7: taken over.
    CHECK_NEAR(value(*c, "drive", "drive"), 8, 1e-5);
}

// A Scene's pickup binding must be reachable from every Channel's value of its parameter (a
// Channel can be selected at any time), not from the Scene's own value, unused.
BESSEL_TEST(scene_pickup_reachability_uses_channel_values, "control") {
    auto p = scenesWithChannels();
    for (auto &v : p.controls.scenes[0].values)
        if (v.address.parameterId == "drive") v.value = 3; // Reachable, but unused.
    p.controls.scenes[0].bindings = {{"b", midiCcSourceId(1, 11), {{"drive", "drive"}, 0, 5, 1}, "", TakeoverPolicy::pickup}};
    CHECK(!compileControl(p, makeBuiltinCatalog(p), {}, RigLoadMode::replaceRig)); // Channel B's 7.
    p.controls.scenes[0].bindings[0].target.maximum = 8;
    CHECK(compileControl(p, makeBuiltinCatalog(p), {}, RigLoadMode::replaceRig));
}

// Removing a module takes its Channels, Scene Channel choices, Scene Ignore and Control Map
// entries with it: a module added later with the same ID starts afresh.
BESSEL_TEST(removing_a_module_forgets_its_channels_and_ignore, "control") {
    auto p = scenesWithChannels();
    p.controls.sceneIgnore = {"drive"};
    p.controls.bindings = {{"m", midiCcSourceId(1, 11), {{"drive", "tone"}, 0, 100, 1}, "", TakeoverPolicy::pickup}};
    auto removed = removeNodeBridging(p, "drive");
    CHECK(removed);
    const auto &c = removed.value->controls;
    CHECK(c.channels.empty() && c.sceneIgnore.empty() && c.bindings.empty());
    for (const auto &scene : c.scenes) CHECK(scene.channels.empty());
    CHECK(freshInstanceId(removed.value->graph, "drive") == "drive");
}

// On the audio thread: a Channel change posted to the engine applies at a block start, ramps
// the parameter (Gain's 64 frames) and allocates nothing.
BESSEL_TEST(channel_change_on_the_audio_thread_without_allocation, "control") {
    RigPreset p;
    p.graph.rigId = "channel-audio";
    p.graph.nodes = {{"i", "utility.input"}, {"g", "utility.gain"}, {"o", "utility.output"}};
    p.graph.connections = {{"i", "out", "g", "in"}, {"g", "out", "o", "in"}};
    p.controls.channels = {{"g", 0, {{{{"g", "gain"}, 1}}, {{{"g", "gain"}, 2}}}}};
    RealtimeEngine engine{{48000, 64, 4}};
    RigService service{engine, [](auto task) { task(); }};
    CHECK(service.beginPreset(p, {}, 1, RigLoadMode::replaceRig).outcome == RequestOutcome::accepted);
    std::array<float, 64> in{}, out{};
    in.fill(.5f);
    const float *ins[] = {in.data()};
    float *outs[] = {out.data()};
    engine.process({ins, outs, 64});
    CHECK(engine.readApplied().generation != 0);
    CHECK_NEAR(out[63], .5f, 1e-6);
    ControlCommand c;
    c.generation = engine.readApplied().generation;
    c.sequence = 1;
    c.kind = ControlCommandKind::channel;
    c.id = "g";
    c.value = 1;
    CHECK(engine.postControl(c).outcome == ControlOutcome::accepted);
    {
        AllocationProbe probe;
        for (int block = 0; block < 3; ++block) engine.process({ins, outs, 64});
    }
    CHECK(allocationCount == 0 && deallocationCount == 0);
    CHECK_NEAR(out[63], 1.f, 1e-6);
}

// storedValue (the editor's view of a document) agrees with the runtime for every parameter in
// every Scene, with Channels, Scene Ignore and plain Scene values; storeValue writes where the
// runtime's own edit would (the Channel, the base, the Scene).
BESSEL_TEST(stored_value_agrees_with_the_runtime, "control") {
    auto p = scenesWithChannels();
    p.controls.sceneIgnore = {"delay"};
    p.controls.baseValues = {{{"delay", "mix"}, 25}};
    const auto catalog = makeBuiltinCatalog(p);
    auto c = prep(p);
    for (const auto &scene : p.controls.scenes) {
        CHECK(c->apply(command(ControlCommandKind::scene, scene.id)) == ControlOutcome::applied);
        for (const auto &spec : catalog) {
            const auto stored = storedValue(p.controls, scene.id, spec.address, spec.definition.unit).value_or(spec.initialValue);
            if (stored != value(*c, spec.address.instanceId, spec.address.parameterId))
                std::fprintf(stderr, "%s %s.%s: stored %g\n", scene.id.c_str(), spec.address.instanceId.c_str(),
                             spec.address.parameterId.c_str(), stored);
            CHECK(stored == value(*c, spec.address.instanceId, spec.address.parameterId));
        }
    }
    auto doc = p.controls;
    storeValue(doc, "s2", {"drive", "tone"}, "%", 61); // Channel B had no tone: B gets one.
    CHECK(doc.channels[0].values[1].size() == 2 && doc.channels[0].values[1][1].value == 61);
    storeValue(doc, "s2", {"delay", "mix"}, "%", 70); // Ignore: the base value.
    CHECK(doc.baseValues[0].value == 70);
    storeValue(doc, "s2", {"drive", "bypass"}, "boolean", 0); // Bypass: the Scene's.
    CHECK(*storedValue(doc, "s2", {"drive", "bypass"}, "boolean") == 0 && *storedValue(doc, "s1", {"drive", "drive"}, "ratio") == 2);
}

// Taking a module's Channels away in an edit keeps each Scene's sound: a Scene takes the values
// of the Channel it selected (here the drive of Scenes 1 and 3 is Channel A's 2, Scene 2's B's 7).
BESSEL_TEST(removing_channels_keeps_each_scene, "control") {
    auto rig = scenesWithChannels();
    for (auto &v : rig.controls.scenes[1].values)
        if (v.address.parameterId == "tone") v.value = 30; // Unused: Channel B has no tone (base 50).
    auto c = prep(rig);
    auto without = scenesWithChannels();
    without.controls = frame(*c).document;
    without.controls.channels.clear();
    for (auto &scene : without.controls.scenes) scene.channels.clear();
    auto after = edit(*c, without, 2);
    CHECK(value(*after, "drive", "drive") == 2);
    for (const auto &[scene, drive] : std::vector<std::pair<const char *, float>>{{"s2", 7}, {"s3", 2}, {"s1", 2}}) {
        CHECK(after->apply(command(ControlCommandKind::scene, scene)) == ControlOutcome::applied);
        CHECK(value(*after, "drive", "drive") == drive);
    }
    CHECK(value(*after, "drive", "tone") == 40); // Channel A's tone; Scene 2 (B, no tone) the base value it played.
    CHECK(after->apply(command(ControlCommandKind::scene, "s2")) == ControlOutcome::applied);
    CHECK(value(*after, "drive", "tone") == 50);
}

namespace {
// A Gain driven 0-10 by CC 11 (channel 1) with the given takeover, through two Scenes that store
// 5 (as the spec's cases: the Scene's value at mid travel).
RigPreset pedalRig(TakeoverPolicy policy) {
    RigPreset p;
    p.graph.rigId = "pedal";
    p.graph.nodes = {{"i", "utility.input"}, {"g", "utility.gain"}, {"o", "utility.output"}};
    p.graph.connections = {{"i", "out", "g", "in"}, {"g", "out", "o", "in"}};
    p.controls.baseValues = {{{"g", "gain"}, 5}};
    p.controls.scenes = {{"A", {{{"g", "gain"}, 5}}, {}}, {"B", {{{"g", "gain"}, 5}}, {}}};
    p.controls.defaultScene = "A";
    p.controls.bindings = {{"m", midiCcSourceId(1, 11), {{"g", "gain"}, 0, 10, 1}, "", policy}};
    return p;
}
void pedal(PreparedControl &c, float position) { (void)c.applyPhysical({midiCcKey(1, 11), position}); }
} // namespace

// The spec's takeover cases (developer spec, control ownership table):
// - Immediate: on activation the pedal's remembered position is used (pedal at the heel, the
//   Scene's 5 at mid travel: immediate gives 0).
// - Pickup: waits to reach or cross the anchor; from 0.3 to 0.7 crosses 0.5 with no event at
//   exactly 0.5; a knob edit while waiting moves the anchor.
// - Hold (move): the Scene's value holds until the pedal really moves; the same position sent
//   again is not a move.
// - Disconnected: the last value stays; on reconnection the takeover rule applies again.
BESSEL_TEST(takeover_modes_follow_the_spec_cases, "control") {
    {
        auto c = prep(pedalRig(TakeoverPolicy::immediate));
        pedal(*c, 0);
        CHECK(value(*c, "g", "gain") == 0);
        CHECK(c->apply(command(ControlCommandKind::scene, "B")) == ControlOutcome::applied);
        CHECK(value(*c, "g", "gain") == 0); // The remembered heel position, not the Scene's 5.
    }
    {
        auto c = prep(pedalRig(TakeoverPolicy::pickup));
        pedal(*c, .3f);
        CHECK(value(*c, "g", "gain") == 5);
        pedal(*c, .7f);
        CHECK_NEAR(value(*c, "g", "gain"), 7, 1e-5); // Crossed 0.5.
        CHECK(c->apply(command(ControlCommandKind::scene, "B")) == ControlOutcome::applied);
        CHECK(value(*c, "g", "gain") == 5); // Waiting again, at the Scene's value.
        CHECK(c->apply(command(ControlCommandKind::manual, {}, 8, {"g", "gain"})) == ControlOutcome::applied);
        pedal(*c, .6f);
        CHECK(value(*c, "g", "gain") == 8); // The anchor is the knob's 8 now: 0.6 has not reached it.
        pedal(*c, .9f);
        CHECK_NEAR(value(*c, "g", "gain"), 9, 1e-5);
    }
    {
        auto c = prep(pedalRig(TakeoverPolicy::hold));
        pedal(*c, .2f);
        pedal(*c, .2f);
        CHECK(c->apply(command(ControlCommandKind::scene, "B")) == ControlOutcome::applied);
        CHECK(value(*c, "g", "gain") == 5);
        pedal(*c, .2f); // The same position again: not a move.
        CHECK(value(*c, "g", "gain") == 5);
        pedal(*c, .25f);
        CHECK_NEAR(value(*c, "g", "gain"), 2.5f, 1e-5);
    }
    {
        auto c = prep(pedalRig(TakeoverPolicy::pickup));
        pedal(*c, .4f);
        pedal(*c, .6f);
        CHECK_NEAR(value(*c, "g", "gain"), 6, 1e-5);
        auto off = command(ControlCommandKind::disconnect, midiCcSourceId(1, 11));
        CHECK(c->apply(off) == ControlOutcome::applied);
        CHECK_NEAR(value(*c, "g", "gain"), 6, 1e-5); // Unplugged: the last value stays.
        bool offline = false;
        for (const auto &b : frame(*c).state.bindings) offline |= b.state == TakeoverState::offline;
        CHECK(offline);
    }
}

namespace {
// The spec's macro example: one pedal (CC 11) raises the delay's mix and lowers the drive's
// level, through a macro in the Control Map.
RigPreset macroRig() {
    auto p = scenesWithChannels();
    p.controls.macros = {{"pedal", {{{"delay", "mix"}, 0, 100, 1}, {{"drive", "level"}, 0, -20, 1}}}};
    ControlBinding map{"m", midiCcSourceId(1, 11), {}, "pedal", TakeoverPolicy::immediate};
    p.controls.bindings = {map};
    return p;
}
} // namespace

// A Control Map entry can move a macro: the control moves every target of it in every Scene
// (and with Scenes off), each over its own range; the macro reads back the position.
BESSEL_TEST(control_map_moves_a_macro_in_every_scene, "control") {
    for (const bool scenes : {true, false}) {
        auto p = macroRig();
        if (!scenes) {
            p.controls.scenes.clear();
            p.controls.defaultScene.clear();
            p.controls.channels[0].channel = 0;
        }
        auto c = prep(p);
        CHECK(c->applyPhysical({midiCcKey(1, 11), .25f}));
        CHECK_NEAR(value(*c, "delay", "mix"), 25, 1e-4);
        CHECK_NEAR(value(*c, "drive", "level"), -5, 1e-4);
        const auto f = frame(*c);
        CHECK(f.state.macros.size() == 1 && f.state.macros[0].hasValue && f.state.macros[0].position == .25f);
        if (scenes) {
            CHECK(c->apply(command(ControlCommandKind::scene, "s2")) == ControlOutcome::applied);
            CHECK(c->applyPhysical({midiCcKey(1, 11), .5f}));
            CHECK_NEAR(value(*c, "delay", "mix"), 50, 1e-4);
            CHECK_NEAR(value(*c, "drive", "level"), -10, 1e-4);
        }
    }
}

// A macro moved by hand (the editor's macro knob) is refused as a whole when a host slot owns
// one of its targets: neither target changes.
BESSEL_TEST(macro_move_is_all_or_nothing, "control") {
    auto p = macroRig();
    p.controls.bindings.clear();
    p.controls.hostSlots = {{1, {"drive", "level"}, .5f}};
    auto c = prep(p);
    const auto mix = value(*c, "delay", "mix"), level = value(*c, "drive", "level");
    CHECK(c->apply(command(ControlCommandKind::macro, "pedal", .8f)) == ControlOutcome::rejected);
    CHECK(value(*c, "delay", "mix") == mix && value(*c, "drive", "level") == level);
    p.controls.hostSlots.clear();
    auto free = prep(p);
    CHECK(free->apply(command(ControlCommandKind::macro, "pedal", .8f)) == ControlOutcome::applied);
    CHECK_NEAR(value(*free, "delay", "mix"), 80, 1e-4);
}

// Saved as schema 7 (not as 6); a macro target also mapped directly, a macro naming one
// parameter twice, or an unknown macro are refused.
BESSEL_TEST(macro_control_map_entries_need_schema_7, "control") {
    const auto p = macroRig();
    auto bytes = encodePreset(p);
    CHECK(bytes);
    auto decoded = decodePreset(*bytes.value);
    CHECK(decoded && decoded.value->controls.bindings == p.controls.bindings);
    CHECK(!encodePresetAsSchema(p, 6));
    auto both = p;
    both.controls.bindings.push_back({"d", midiCcSourceId(1, 12), {{"delay", "mix"}, 0, 100, 1}, "", TakeoverPolicy::pickup});
    CHECK(!compileControl(both, makeBuiltinCatalog(both)));
    auto twice = p;
    twice.controls.macros[0].targets.push_back({{"delay", "mix"}, 100, 0, 1});
    CHECK(!compileControl(twice, makeBuiltinCatalog(twice)));
    auto unknown = p;
    unknown.controls.bindings[0].macroId = "other";
    CHECK(!encodePreset(unknown) && !compileControl(unknown, makeBuiltinCatalog(unknown)));
}

// A macro moving a parameter of a module with Channels writes into the Channel the Scene plays
// (heard in every Scene on that Channel), and a Channel change afterwards gives that Channel's
// own value back.
BESSEL_TEST(macro_on_a_module_with_channels_edits_the_channel, "control") {
    auto p = macroRig();
    p.controls.bindings.clear();
    p.controls.macros = {{"pedal", {{{"drive", "drive"}, 0, 10, 1}}}};
    auto c = prep(p);
    CHECK(c->apply(command(ControlCommandKind::macro, "pedal", .4f)) == ControlOutcome::applied);
    CHECK_NEAR(value(*c, "drive", "drive"), 4, 1e-4);
    CHECK(c->apply(command(ControlCommandKind::scene, "s3")) == ControlOutcome::applied); // Also on A.
    CHECK_NEAR(value(*c, "drive", "drive"), 4, 1e-4);
    CHECK(c->apply(command(ControlCommandKind::scene, "s2")) == ControlOutcome::applied); // B.
    CHECK(value(*c, "drive", "drive") == 7);
}

namespace {
// A Gain moved 0-2 by a Modifier (5 Hz triangle LFO unless given), fed a constant .5.
RigPreset modifierRig(ModifierDefinition m = {}) {
    RigPreset p;
    p.graph.rigId = "modifier";
    p.graph.nodes = {{"i", "utility.input"}, {"g", "utility.gain"}, {"o", "utility.output"}};
    p.graph.connections = {{"i", "out", "g", "in"}, {"g", "out", "o", "in"}};
    if (m.id.empty()) {
        m.id = "lfo";
        m.shape = 1;
        m.rateHz = 5;
    }
    if (m.targets.empty()) m.targets = {{{"g", "gain"}, 0, 2, 1}};
    p.controls.modifiers = {m};
    return p;
}
// The output of `frames` frames rendered in blocks of `block` frames.
std::vector<float> renderModifier(const RigPreset &p, std::uint32_t block, std::uint32_t frames = 4800,
                                  std::uint64_t *invalid = nullptr) {
    RealtimeEngine engine{{48000, 512, 4}};
    RigService service{engine, [](auto task) { task(); }};
    CHECK(service.beginPreset(p, {}, 1, RigLoadMode::replaceRig).outcome == RequestOutcome::accepted);
    std::vector<float> in(512, .5f), out(512), all;
    const float *ins[] = {in.data()};
    float *outs[] = {out.data()};
    for (std::uint32_t done = 0; done < frames;) {
        const auto n = std::min(block, frames - done);
        engine.process({ins, outs, n});
        all.insert(all.end(), out.begin(), out.begin() + n);
        done += n;
    }
    if (invalid) *invalid = engine.stats().invalidEvents;
    return all;
}
} // namespace

// A Modifier sounds the same whatever the host's blocks (32, 512 or 100 frames): it advances on
// a grid of 32 frames from the stream start, and the engine splits blocks there. Its output
// follows its shape: a triangle LFO at 5 Hz moves the Gain 0 -> 2 -> 0 every 9600 frames.
BESSEL_TEST(modifier_sounds_the_same_whatever_the_blocks, "control") {
    const auto p = modifierRig();
    std::uint64_t invalid = 1;
    const auto reference = renderModifier(p, 32, 9600, &invalid);
    CHECK(invalid == 0);
    for (const std::uint32_t block : {512u, 100u}) {
        const auto other = renderModifier(p, block, 9600, &invalid);
        CHECK(invalid == 0);
        CHECK(other.size() == reference.size());
        float worst = 0;
        for (std::size_t i = 0; i < other.size(); ++i) worst = std::max(worst, std::abs(other[i] - reference[i]));
        CHECK(worst < 1e-6f);
    }
    // .5 in: the triangle's gain is 1 a quarter cycle in (frame 2400), 2 at half (4800), 1 at
    // three quarters (7200); the Gain's 64-frame ramp lags it a little.
    CHECK_NEAR(reference[2400], .5f, .03f);
    CHECK_NEAR(reference[4800], 1, .03f);
    CHECK_NEAR(reference[7200], .5f, .03f);
}

// A Modifier never writes what is stored: the document keeps the Gain's base value while it
// moves, a knob edit is stored (heard once the Modifier goes), and a host slot owns it over the
// Modifier.
BESSEL_TEST(modifier_leaves_stored_values_and_gives_way_to_the_host, "control") {
    auto p = modifierRig();
    p.controls.baseValues = {{{"g", "gain"}, 1.5f}};
    auto c = prep(p);
    c->tickModifiers(48000, 120);
    c->advanceFrames(modifierInterval);
    for (int i = 0; i < 100; ++i) {
        c->tickModifiers(48000, 120);
        c->advanceFrames(modifierInterval);
    }
    const auto moved = value(*c, "g", "gain");
    CHECK(moved != 1.5f && moved > 0 && moved < 2);
    const auto f = frame(*c);
    const auto stored = [&](PreparedControl &x) {
        for (const auto &b : frame(x).document.baseValues)
            if (b.address == ParameterAddress{"g", "gain"}) return b.value;
        return -100.f;
    };
    CHECK(stored(*c) == 1.5f);
    CHECK(c->apply(command(ControlCommandKind::manual, {}, .7f, {"g", "gain"})) == ControlOutcome::applied);
    CHECK(value(*c, "g", "gain") == moved);
    CHECK(stored(*c) == .7f);
    // A host slot owns it.
    auto hosted = p;
    hosted.controls.hostSlots = {{1, {"g", "gain"}, .75f}};
    auto h = prep(hosted);
    for (int i = 0; i < 20; ++i) h->tickModifiers(48000, 120);
    CHECK_NEAR(value(*h, "g", "gain"), 8, 1e-4); // .75 of -16..16.
    // Without the Modifier the stored value is heard.
    auto plain = p;
    plain.controls = frame(*c).document;
    plain.controls.modifiers.clear();
    auto after = edit(*c, plain, 2);
    CHECK(value(*after, "g", "gain") == .7f);
}

// Sequencer steps at a tempo division (1/8 at 120 BPM: a step every 12000 frames), and a
// same-rig edit that keeps the timing keeps the clock (no restart).
BESSEL_TEST(modifier_sequencer_steps_and_keeps_its_clock_over_an_edit, "control") {
    ModifierDefinition seq;
    seq.id = "seq";
    seq.kind = ModifierKind::sequencer;
    seq.division = 2; // An eighth: half a beat.
    seq.steps = {0, .5f, 1};
    auto p = modifierRig(seq);
    auto c = prep(p);
    const auto run = [](PreparedControl &x, int ticks) {
        for (int i = 0; i < ticks; ++i) {
            x.tickModifiers(48000, 120);
            x.advanceFrames(modifierInterval);
        }
    };
    run(*c, 1);
    CHECK(value(*c, "g", "gain") == 0);
    run(*c, 12000 / 32 + 1); // The second step (past its first grid point).
    CHECK_NEAR(value(*c, "g", "gain"), 1, 1e-5);
    auto edited = p;
    edited.controls = frame(*c).document;
    edited.controls.modifiers[0].targets[0].maximum = 4; // Range only: the clock goes on.
    auto after = edit(*c, edited, 2);
    CHECK_NEAR(value(*after, "g", "gain"), 2, 1e-5);
    run(*after, 12000 / 32);
    CHECK_NEAR(value(*after, "g", "gain"), 4, 1e-5); // Third step: the clock went on.
}

// Refused: a choice or switch, a parameter its module does not ramp, one also moved by a
// binding, two Modifiers on one parameter, more than 16 targets, an unknown division.
BESSEL_TEST(modifier_targets_are_checked, "control") {
    const auto refused = [](const RigPreset &p) { return !compileControl(p, makeBuiltinCatalog(p)); };
    auto p = modifierRig();
    CHECK(!refused(p));
    auto choice = p;
    choice.controls.modifiers[0].targets = {{{"g", "bypass"}, 0, 1, 1}};
    CHECK(refused(choice));
    auto bound = p;
    bound.controls.bindings = {{"m", midiCcSourceId(1, 11), {{"g", "gain"}, 0, 2, 1}, "", TakeoverPolicy::pickup}};
    CHECK(refused(bound));
    auto twice = p;
    twice.controls.modifiers.push_back(p.controls.modifiers[0]);
    twice.controls.modifiers[1].id = "other";
    CHECK(refused(twice));
    auto division = p;
    division.controls.modifiers[0].division = 7;
    CHECK(refused(division));
    RigPreset many;
    many.graph.rigId = "many";
    many.graph.nodes = {{"i", "utility.input"}, {"e1", "eq.parametric"}, {"e2", "eq.parametric"}, {"o", "utility.output"}};
    many.graph.connections = {{"i", "out", "e1", "in"}, {"e1", "out", "e2", "in"}, {"e2", "out", "o", "in"}};
    ModifierDefinition wide;
    wide.id = "wide";
    for (const char *eq : {"e1", "e2"})
        for (const auto &d : effectParameters("eq.parametric"))
            if (!d.discrete && d.smoothingFrames && d.unit != "button" && d.unit != "curve")
                wide.targets.push_back({{eq, d.id}, d.minimum, d.maximum, 1});
    CHECK(wide.targets.size() > 16);
    // Two parametric EQs and the IN / OUT settings pass the default 64 parameters: a larger
    // catalogue, as the plug-in has (512), so only the modifier's target count decides.
    const auto refusedWide = [](const RigPreset &r) {
        ControlLimits limits;
        limits.maxParameters = 128;
        return !compileControl(r, makeBuiltinCatalog(r), limits);
    };
    many.controls.modifiers = {wide};
    CHECK(refusedWide(many));
    wide.targets.resize(16);
    many.controls.modifiers = {wide};
    CHECK(!refusedWide(many));
    auto delayTime = scenesWithChannels();
    ModifierDefinition t;
    t.id = "t";
    for (const auto &d : effectParameters("delay.digital"))
        if (d.smoothingFrames == 0 && !d.discrete) t.targets = {{{"delay", d.id}, d.minimum, d.maximum, 1}};
    delayTime.controls.modifiers = {t};
    CHECK(!t.targets.empty());
    CHECK(refused(delayTime)); // Not ramped by its module.
}

// Damping smooths a Modifier's jumps: a square LFO's step reaches about 63 % of the way in its
// damping time (10 ms = 15 intervals) instead of at once.
BESSEL_TEST(modifier_damping_smooths_jumps, "control") {
    ModifierDefinition square;
    square.id = "sq";
    square.shape = 2;
    square.rateHz = 1; // High for half a second, then low.
    square.dampingMs = 10;
    auto c = prep(modifierRig(square));
    for (int i = 0; i < 750; ++i) c->tickModifiers(48000, 120); // Settled high (gain 2).
    CHECK_NEAR(value(*c, "g", "gain"), 2, 1e-3);
    for (int i = 0; i < 15; ++i) c->tickModifiers(48000, 120); // Low from tick 750.
    const auto g = value(*c, "g", "gain");
    CHECK(std::isfinite(g) && g > .6f && g < 1); // 2 * e^-1 = .74 (one interval of lag).
}

// Modulated blocks on the audio thread allocate nothing.
BESSEL_TEST(modifier_blocks_allocate_nothing, "control") {
    RealtimeEngine engine{{48000, 512, 4}};
    RigService service{engine, [](auto task) { task(); }};
    CHECK(service.beginPreset(modifierRig(), {}, 1, RigLoadMode::replaceRig).outcome == RequestOutcome::accepted);
    std::vector<float> in(512, .5f), out(512);
    const float *ins[] = {in.data()};
    float *outs[] = {out.data()};
    engine.process({ins, outs, 512});
    {
        AllocationProbe probe;
        for (int block = 0; block < 4; ++block) engine.process({ins, outs, 512});
    }
    CHECK(allocationCount == 0 && deallocationCount == 0);
    CHECK(engine.stats().invalidEvents == 0);
}

// The envelope follower: the input's level (-60 dB to 0 dB, raised by the sensitivity) rises
// over the attack and falls over the release, moving its targets 0-2 here.
BESSEL_TEST(modifier_envelope_follows_the_input, "control") {
    ModifierDefinition env;
    env.id = "env";
    env.kind = ModifierKind::envelope;
    env.attackMs = 1;
    env.releaseMs = 50;
    auto c = prep(modifierRig(env));
    const auto run = [&](float peak, int ticks) {
        for (int i = 0; i < ticks; ++i) c->tickModifiers(48000, 120, peak);
    };
    run(0, 10);
    CHECK(value(*c, "g", "gain") == 0);
    run(.5f, 30); // -6 dB: level .9 within a few ms.
    CHECK_NEAR(value(*c, "g", "gain"), 1.8f, .01f);
    run(0, 1); // Release: falling, not gone.
    const auto falling = value(*c, "g", "gain");
    CHECK(falling < 1.8f && falling > 1.5f);
    run(0, 1500); // A second later: gone.
    CHECK(value(*c, "g", "gain") < .01f);
    // +6 dB sensitivity: the same input reads 0 dB.
    env.sensitivityDb = 6;
    auto hot = prep(modifierRig(env));
    for (int i = 0; i < 60; ++i) hot->tickModifiers(48000, 120, .5f);
    CHECK_NEAR(value(*hot, "g", "gain"), 2, .01f);
}

// With an input that changes (silence, a burst, silence) the envelope sounds the same at any
// block size, as the LFO does.
BESSEL_TEST(modifier_envelope_sounds_the_same_whatever_the_blocks, "control") {
    ModifierDefinition env;
    env.id = "env";
    env.kind = ModifierKind::envelope;
    env.attackMs = 5;
    env.releaseMs = 80;
    env.dampingMs = 2;
    const auto p = modifierRig(env);
    const auto render = [&](std::uint32_t block) {
        RealtimeEngine engine{{48000, 512, 4}};
        RigService service{engine, [](auto task) { task(); }};
        CHECK(service.beginPreset(p, {}, 1, RigLoadMode::replaceRig).outcome == RequestOutcome::accepted);
        std::vector<float> in(512), out(512), all;
        const float *ins[] = {in.data()};
        float *outs[] = {out.data()};
        for (std::uint32_t done = 0; done < 14400;) {
            const auto n = std::min<std::uint32_t>(block, 14400 - done);
            for (std::uint32_t i = 0; i < n; ++i) {
                const auto t = done + i;
                in[i] = t >= 2400 && t < 7200 ? .5f * static_cast<float>(std::sin(t * .05)) : 0.f;
            }
            engine.process({ins, outs, n});
            all.insert(all.end(), out.begin(), out.begin() + n);
            done += n;
        }
        CHECK(engine.stats().invalidEvents == 0);
        return all;
    };
    const auto reference = render(32);
    float loud = 0;
    for (std::size_t i = 4800; i < 7200; ++i) loud = std::max(loud, std::abs(reference[i]));
    CHECK(loud > .7f); // .5 in at about 1.8 gain.
    for (const std::uint32_t block : {512u, 100u}) {
        const auto other = render(block);
        float worst = 0;
        for (std::size_t i = 0; i < other.size(); ++i) worst = std::max(worst, std::abs(other[i] - reference[i]));
        CHECK(worst < 1e-6f);
    }
}

// A block far longer than the engine was prepared for, with many host events near its end and
// a Modifier on 16 targets: Modifier ticks never take the host events' room (no write past the
// event buffer; the ticks past the reserve count as invalid and the Modifier holds there).
BESSEL_TEST(modifier_ticks_leave_room_for_host_events, "control") {
    RigPreset p;
    p.graph.rigId = "wide";
    p.graph.nodes = {{"i", "utility.input"}, {"e1", "eq.parametric"}, {"e2", "eq.parametric"}, {"o", "utility.output"}};
    p.graph.connections = {{"i", "out", "e1", "in"}, {"e1", "out", "e2", "in"}, {"e2", "out", "o", "in"}};
    ModifierDefinition wide;
    wide.id = "wide";
    for (const char *eq : {"e1", "e2"})
        for (const auto &d : effectParameters("eq.parametric"))
            if (!d.discrete && d.smoothingFrames && wide.targets.size() < 16)
                wide.targets.push_back({{eq, d.id}, d.minimum, d.maximum, 1});
    p.controls.modifiers = {wide};
    RealtimeOptions options;
    options.parameterCapacity = 128;
    RealtimeEngine engine{{48000, 128, 4}, options};
    RigService service{engine, [](auto task) { task(); }};
    CHECK(service.beginPreset(p, {}, 1, RigLoadMode::replaceRig).outcome == RequestOutcome::accepted);
    std::vector<float> in(8192, .1f), out(8192);
    const float *ins[] = {in.data()};
    float *outs[] = {out.data()};
    engine.process({ins, outs, 128});
    std::vector<ParameterEvent> events;
    for (std::uint32_t i = 0; i < 200; ++i) events.push_back({"e2", "bypass", 0, 8000 + i, 0});
    const auto before = engine.stats().invalidEvents;
    engine.process({ins, outs, 8192}, events);
    CHECK(engine.stats().invalidEvents > before); // The ticks past the reserve.
}

// The envelope follower hears the main input (channels 0-1), not the side chain after it.
BESSEL_TEST(modifier_envelope_hears_the_main_input_only, "control") {
    ModifierDefinition env;
    env.id = "env";
    env.kind = ModifierKind::envelope;
    env.attackMs = 0;
    auto p = modifierRig(env);
    RealtimeEngine engine{{48000, 512, 4}};
    RigService service{engine, [](auto task) { task(); }};
    CHECK(service.beginPreset(p, {}, 1, RigLoadMode::replaceRig).outcome == RequestOutcome::accepted);
    std::vector<float> silent(512), loud(512, .9f), out(512), out2(512);
    const float *ins[] = {silent.data(), silent.data(), loud.data(), loud.data()};
    float *outs[] = {out.data(), out2.data()};
    for (int i = 0; i < 8; ++i) engine.process({ins, outs, 512});
    // The Gain sees silence on its input: only a moved gain would show, so read it back.
    const auto frame = engine.readDawState();
    CHECK(frame);
    for (const auto &r : frame->applied.state.parameters)
        if (r.address == ParameterAddress{"g", "gain"}) CHECK(r.effectiveValue == 0);
}

// Scene MIDI (33): entering a Scene gives its messages once, in order; loading the rig or
// selecting the Scene in force gives none unless resend is on. Saved as schema 7, refused
// as 6; invalid messages refused.
BESSEL_TEST(scene_midi_goes_out_when_a_scene_is_entered, "control") {
    auto p = scenesWithChannels();
    const std::vector<SceneMidiMessage> second{{SceneMidiKind::programChange, 2, 12, 0},
                                               {SceneMidiKind::controlChange, 2, 11, 100}};
    p.controls.scenes[1].midi = second;
    auto c = prep(p);
    CHECK(c->takeSceneMidi().empty()); // Loading sends nothing.
    CHECK(c->apply(command(ControlCommandKind::scene, "s2")) == ControlOutcome::applied);
    const auto sent = c->takeSceneMidi();
    CHECK(std::vector<SceneMidiMessage>(sent.begin(), sent.end()) == second);
    CHECK(c->takeSceneMidi().empty()); // Once.
    CHECK(c->apply(command(ControlCommandKind::scene, "s2")) == ControlOutcome::applied);
    CHECK(c->takeSceneMidi().empty()); // The Scene in force: not again.
    CHECK(c->apply(command(ControlCommandKind::scene, "s1")) == ControlOutcome::applied);
    CHECK(c->takeSceneMidi().empty()); // Scene 1 has none.
    auto again = p;
    again.controls.sceneMidiResend = true;
    auto r = prep(again);
    CHECK(r->apply(command(ControlCommandKind::scene, "s2")) == ControlOutcome::applied);
    CHECK(r->takeSceneMidi().size() == 2);
    CHECK(r->apply(command(ControlCommandKind::scene, "s2")) == ControlOutcome::applied);
    CHECK(r->takeSceneMidi().size() == 2); // Resent.
    // Codec.
    auto bytes = encodePreset(again);
    CHECK(bytes);
    auto decoded = decodePreset(*bytes.value);
    CHECK(decoded && decoded.value->controls.scenes[1].midi == second && decoded.value->controls.sceneMidiResend);
    auto plain = again;
    plain.controls.channels.clear();
    for (auto &scene : plain.controls.scenes) scene.channels.clear();
    plain.controls.sceneMidiResend = false;
    CHECK(!encodePresetAsSchema(plain, 6)); // Messages alone.
    for (auto &scene : plain.controls.scenes) scene.midi.clear();
    CHECK(encodePresetAsSchema(plain, 6));
    plain.controls.sceneMidiResend = true;
    CHECK(!encodePresetAsSchema(plain, 6)); // Resend alone.
    // A Scene entered in the block where a same-rig edit lands still sends its MIDI.
    auto pending = prep(p);
    CHECK(pending->apply(command(ControlCommandKind::scene, "s2")) == ControlOutcome::applied);
    auto edited = p;
    edited.controls = frame(*pending).document;
    auto after = edit(*pending, edited, 2);
    CHECK(after->takeSceneMidi().size() == 2);
    auto bad = p;
    bad.controls.scenes[1].midi[0].channel = 0;
    CHECK(!encodePreset(bad));
    bad = p;
    bad.controls.scenes[1].midi[1].value = 128;
    CHECK(!encodePreset(bad));
    bad = p;
    bad.controls.scenes[1].midi.resize(17);
    CHECK(!encodePreset(bad));
}

// Scene Revert: on, leaving a Scene (or selecting it again) drops the edits made in it, its
// values and Channel choice, so it comes back as it was entered, also over an edit of the rig;
// off (the default, as Scenes always behaved), the edits stay.
BESSEL_TEST(scene_revert_drops_a_scenes_edits_on_leaving_it, "control") {
    const auto mixIn = [](PreparedControl &c) { return value(c, "delay", "mix"); };
    // Off: an edit stays.
    auto kept = prep(scenesWithChannels());
    CHECK(kept->apply(command(ControlCommandKind::manual, {}, 77, {"delay", "mix"})) == ControlOutcome::applied);
    CHECK(kept->apply(command(ControlCommandKind::scene, "s2")) == ControlOutcome::applied);
    CHECK(kept->apply(command(ControlCommandKind::scene, "s1")) == ControlOutcome::applied);
    CHECK(mixIn(*kept) == 77);
    // On.
    auto p = scenesWithChannels();
    p.controls.sceneRevert = true;
    auto c = prep(p);
    CHECK(mixIn(*c) == 10);
    CHECK(c->apply(command(ControlCommandKind::manual, {}, 77, {"delay", "mix"})) == ControlOutcome::applied);
    CHECK(c->apply(command(ControlCommandKind::channel, "drive", 1)) == ControlOutcome::applied); // B in s1.
    CHECK(mixIn(*c) == 77 && value(*c, "drive", "drive") == 7);
    CHECK(c->apply(command(ControlCommandKind::scene, "s2")) == ControlOutcome::applied);
    CHECK(mixIn(*c) == 20);
    CHECK(c->apply(command(ControlCommandKind::scene, "s1")) == ControlOutcome::applied);
    CHECK(mixIn(*c) == 10 && value(*c, "drive", "drive") == 2); // As entered: A, mix 10.
    // Selecting the Scene in force again reverts it too.
    CHECK(c->apply(command(ControlCommandKind::manual, {}, 55, {"delay", "mix"})) == ControlOutcome::applied);
    CHECK(c->apply(command(ControlCommandKind::scene, "s1")) == ControlOutcome::applied);
    CHECK(mixIn(*c) == 10);
    // An edit of the rig in between keeps the Scene as it was entered (not as edited).
    CHECK(c->apply(command(ControlCommandKind::manual, {}, 66, {"delay", "mix"})) == ControlOutcome::applied);
    auto edited = p;
    edited.controls = frame(*c).document;
    auto after = edit(*c, edited, 2);
    CHECK(mixIn(*after) == 66);
    CHECK(after->apply(command(ControlCommandKind::scene, "s3")) == ControlOutcome::applied);
    CHECK(after->apply(command(ControlCommandKind::scene, "s1")) == ControlOutcome::applied);
    CHECK(mixIn(*after) == 10);
    // Channels removed while in a Scene: it was entered playing Channel A (drive 2), and comes
    // back so, not with its unused Scene value (5).
    auto channels = prep(p);
    CHECK(value(*channels, "drive", "drive") == 2);
    auto off = p;
    off.controls = frame(*channels).document;
    off.controls.channels.clear();
    for (auto &scene : off.controls.scenes) scene.channels.clear();
    auto without = edit(*channels, off, 2);
    CHECK(value(*without, "drive", "drive") == 2);
    CHECK(without->apply(command(ControlCommandKind::scene, "s2")) == ControlOutcome::applied);
    CHECK(without->apply(command(ControlCommandKind::scene, "s1")) == ControlOutcome::applied);
    CHECK(value(*without, "drive", "drive") == 2);
}

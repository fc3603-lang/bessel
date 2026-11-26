// The Control Map (ControlDocument::bindings): bindings in force whatever the
// Scene, and with Scenes off. Expected values follow the takeover table of
// the developer spec ("参数地址、曲线与时序") and the CC row of the MIDI table:
// a CC value v moves its source to v / 127.
#include "bessel/application/rig_service.hpp"
#include "bessel/control/control_runtime.hpp"
#include "bessel/engine/realtime_engine.hpp"
#include "bessel/persistence/state_codec.hpp"
#include "support/allocation_probe.hpp"
#include "support/test_harness.hpp"
#include <chrono>
#include <thread>
using namespace bessel;
using namespace bessel::test;
namespace {
const std::string cc11 = midiCcSourceId(1, 11);
ControlBinding mapped(TakeoverPolicy policy = TakeoverPolicy::pickup, std::string source = cc11) {
    return {"map-g", std::move(source), {{"g", "gain"}, 0, 10, 1}, "", policy};
}
// g gain 2 stored; no Scenes unless asked.
RigPreset rig(bool scenes = false) {
    RigPreset p;
    p.graph.rigId = "map-rig";
    p.graph.nodes = {{"g", "utility.gain"}, {"h", "utility.gain"}};
    p.controls.baseValues = {{{"g", "gain"}, 2}};
    if (scenes) {
        p.controls.scenes = {{"A", {{{"g", "gain"}, 2}}, {}}, {"B", {{{"g", "gain"}, 5}}, {}}};
        p.controls.defaultScene = "A";
    }
    p.controls.bindings = {mapped()};
    return p;
}
std::unique_ptr<PreparedControl> prep(const RigPreset &p, std::optional<ControlFrame> restore = {}) {
    auto c = compileControl(p, makeBuiltinCatalog(p), {},
                            restore ? RigLoadMode::restoreDaw : RigLoadMode::replaceRig, std::move(restore));
    for (const auto &d : c.diagnostics) std::fprintf(stderr, "%s\n", d.message.c_str());
    CHECK(c);
    c.control->activate(1, nullptr);
    c.control->publish();
    return std::move(c.control);
}
ControlFrame frame(PreparedControl &c) {
    c.publish();
    auto f = c.snapshot();
    CHECK(f);
    return *f;
}
float gain(PreparedControl &c, std::string_view id = "g") {
    for (const auto &p : frame(c).state.parameters)
        if (p.address.instanceId == id && p.address.parameterId == "gain") return p.effectiveValue;
    CHECK(false);
    return 0;
}
void cc(PreparedControl &c, std::uint32_t value, std::uint32_t channel = 1, std::uint32_t controller = 11) {
    (void)c.applyPhysical({midiCcKey(channel, controller), static_cast<float>(value) / 127.f});
}
ControlCommand command(ControlCommandKind kind, std::string id = {}, float value = 0) {
    ControlCommand c;
    c.kind = kind;
    c.id = std::move(id);
    c.value = value;
    c.generation = 1;
    return c;
}
} // namespace

BESSEL_TEST(control_map_source_ids_and_keys, "control") {
    CHECK(cc11 == "midi:*:1:cc:11");
    CHECK(midiCcKey(cc11) == midiCcKey(1, 11) && midiCcKey(1, 11) != 0);
    CHECK(midiCcKey(midiCcSourceId(16, 127)) == midiCcKey(16, 127));
    CHECK(midiCcKey(16, 127) != midiCcKey(1, 0) && midiCcKey(2, 0) != midiCcKey(1, 127));
    for (const auto *bad : {"midi:*:0:cc:11", "midi:*:17:cc:1", "midi:*:1:cc:128", "midi:*:01:cc:1",
                            "midi:*:1:cc:", "midi:*:1:pc:1", "midi:*:1:cc:11x", "pedal", ""})
        CHECK(midiCcKey(bad) == 0);
    CHECK(midiCcKey(0, 1) == 0 && midiCcKey(17, 1) == 0 && midiCcKey(1, 128) == 0);
}

// With Scenes off the map still acts (the Scene machinery is not switched on).
// Pickup: the stored 2 is at 2/10 of the range; the CC takes over only once
// it reaches or crosses that point, even without a value exactly on it.
BESSEL_TEST(control_map_pickup_without_scenes_crosses_its_anchor, "control") {
    auto c = prep(rig());
    CHECK(frame(*c).state.sceneId.empty());
    CHECK_NEAR(gain(*c), 2, 0);
    cc(*c, 0);
    CHECK_NEAR(gain(*c), 2, 0); // First position: waiting.
    cc(*c, 13);                 // 13/127 * 10 = 1.02: still below 2.
    CHECK_NEAR(gain(*c), 2, 0);
    cc(*c, 38); // 2.99: crossed 2 without hitting it.
    CHECK_NEAR(gain(*c), 38.f / 127 * 10, 1e-5);
    cc(*c, 127);
    CHECK_NEAR(gain(*c), 10, 1e-5);
    // Another channel or controller is a different source.
    cc(*c, 0, 2, 11);
    cc(*c, 0, 1, 12);
    CHECK_NEAR(gain(*c), 10, 1e-5);
    // Disconnecting keeps the last value.
    CHECK(c->apply(command(ControlCommandKind::disconnect, cc11)) == ControlOutcome::applied);
    CHECK_NEAR(gain(*c), 10, 1e-5);
    // Out-of-range positions and unknown keys change nothing.
    CHECK(!c->applyPhysical({midiCcKey(1, 11), 1.5f}));
    CHECK(!c->applyPhysical({midiCcKey(3, 3), .5f}));
    CHECK(!c->applyPhysical({0, .5f}));
}

BESSEL_TEST(control_map_immediate_and_host_ownership, "control") {
    auto p = rig();
    p.controls.bindings = {mapped(TakeoverPolicy::immediate)};
    // A host slot owns g gain: the CC must not move it.
    p.controls.hostSlots = {{1, {"g", "gain"}, .5f}};
    auto c = prep(p);
    cc(*c, 127);
    CHECK_NEAR(gain(*c), 0, 1e-6); // Host .5 of -16..16.
    auto q = rig();
    q.controls.bindings = {mapped(TakeoverPolicy::immediate)};
    auto d = prep(q);
    cc(*d, 64); // Immediate: the first position takes over at once.
    CHECK_NEAR(gain(*d), 64.f / 127 * 10, 1e-5);
}

// With Scenes on, the map is in every Scene, and each Scene switch starts the
// pickup again from that Scene's value.
BESSEL_TEST(control_map_follows_every_scene_with_pickup_again, "control") {
    auto c = prep(rig(true));
    cc(*c, 0);
    cc(*c, 64); // Crosses A's 2: 5.04.
    CHECK_NEAR(gain(*c), 64.f / 127 * 10, 1e-5);
    CHECK(c->apply(command(ControlCommandKind::scene, "B")) == ControlOutcome::applied);
    CHECK_NEAR(gain(*c), 5, 0); // B's own value, no jump to the pedal.
    cc(*c, 70); // 5.51: moving away from 5 (it was at 5.04): no crossing yet.
    CHECK_NEAR(gain(*c), 5, 0);
    cc(*c, 50); // 3.94: crossed 5 on the way down, so it takes over.
    CHECK_NEAR(gain(*c), 50.f / 127 * 10, 1e-5);
    CHECK(c->apply(command(ControlCommandKind::scene, "A")) == ControlOutcome::applied);
    CHECK_NEAR(gain(*c), 2, 0);
    // A Scene binding of its own on the same parameter conflicts with the map.
    auto p = rig(true);
    p.controls.scenes[1].bindings = {{"own", "pedal", {{"g", "gain"}, 0, 10, 1}, "", TakeoverPolicy::pickup}};
    CHECK(!compileControl(p, makeBuiltinCatalog(p)));
    // A map binding may move a macro (schema 7), one that exists.
    auto m = rig();
    m.controls.macros = {{"both", {{{"g", "gain"}, 0, 1, 1}}}};
    m.controls.bindings[0].macroId = "both";
    CHECK(compileControl(m, makeBuiltinCatalog(m)));
    m.controls.bindings[0].macroId = "neither";
    CHECK(!compileControl(m, makeBuiltinCatalog(m)));
}

// Saved with the project and restored: map, source position and takeover.
BESSEL_TEST(control_map_saves_and_restores_without_scenes, "control") {
    auto p = rig();
    auto c = prep(p);
    cc(*c, 0);
    cc(*c, 127);
    const auto saved = frame(*c);
    CHECK(saved.document.bindings.size() == 1 && saved.state.bindings.size() == 1);
    DawState d;
    d.committed = p;
    d.committed.controls = saved.document; // A DAW state commits what it applied.
    d.applied = saved;
    auto bytes = encodeDawState(d);
    CHECK(bytes);
    auto decoded = decodeDawState(*bytes.value);
    CHECK(decoded && !decoded.migrated);
    CHECK(decoded.value->committed.controls.bindings == p.controls.bindings);
    CHECK(decoded.value->applied.state.sceneId.empty()); // Still no Scenes.
    auto restored = prep(decoded.value->committed, decoded.value->applied);
    CHECK_NEAR(gain(*restored), 10, 1e-5);
    // Offline until the controller is heard again; then, being pickup, it
    // waits to reach the held 10 before it moves the parameter.
    cc(*restored, 0);
    CHECK_NEAR(gain(*restored), 10, 1e-5);
    cc(*restored, 127);
    cc(*restored, 64);
    CHECK_NEAR(gain(*restored), 64.f / 127 * 10, 1e-5);
    // A schema-3 file has no map: it opens with none.
    auto old = p;
    old.controls.bindings.clear();
    auto three = encodePresetAsSchema(old, 3);
    CHECK(three);
    auto opened = decodePreset(*three.value);
    CHECK(opened && opened.migrated && opened.value->controls.bindings.empty());
    CHECK(!encodePresetAsSchema(p, 3)); // Schema 3 cannot hold a map.
}

// A same-Rig edit (the editor's path) may add or remove a map binding. The
// new one engages; a removed one gives the parameter back its stored value.
BESSEL_TEST(control_map_same_rig_edit_adds_and_removes, "control") {
    auto without = rig();
    without.controls.bindings.clear();
    auto with = rig();
    with.controls.bindings[0].takeover = TakeoverPolicy::immediate;
    const auto edit = [](const PreparedControl &from, const RigPreset &to) {
        auto c = compileControl(to, makeBuiltinCatalog(to), {}, RigLoadMode::sameRigEdit);
        CHECK(c);
        CHECK(c.control->prepareTransition(from).empty());
        return std::move(c.control);
    };
    auto first = prep(without);
    auto added = edit(*first, with);
    added->activate(2, first.get());
    added->publish();
    CHECK(added->applyPhysical({midiCcKey(1, 11), 1}));
    CHECK_NEAR(gain(*added), 10, 1e-5);
    auto removed = edit(*added, without);
    removed->activate(3, added.get());
    removed->publish();
    CHECK_NEAR(gain(*removed), 2, 0);
    CHECK(!removed->applyPhysical({midiCcKey(1, 11), .5f}));
}

// On the audio thread: positions arrive with process, apply at the block
// start, and nothing allocates.
BESSEL_TEST(control_map_realtime_physical_events_without_allocation, "control") {
    RigPreset p;
    p.graph.rigId = "map-audio";
    p.graph.nodes = {{"i", "utility.input"}, {"g", "utility.gain"}, {"o", "utility.output"}};
    p.graph.connections = {{"i", "out", "g", "in"}, {"g", "out", "o", "in"}};
    p.controls.bindings = {{"m", cc11, {{"g", "gain"}, 0, 2, 1}, "", TakeoverPolicy::immediate}};
    RealtimeEngine engine{{48000, 64, 4}};
    RigService service{engine};
    auto begun = service.beginPreset(p, {}, 1, RigLoadMode::replaceRig);
    CHECK(begun.outcome == RequestOutcome::accepted);
    std::array<float, 64> in{}, out{};
    in.fill(.5f);
    const float *ins[] = {in.data()};
    float *outs[] = {out.data()};
    for (int i = 0; i < 2000 && engine.readApplied().generation == 0; ++i) {
        engine.process({ins, outs, 64});
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(engine.readApplied().generation != 0);
    const std::array<PhysicalEvent, 3> events{{{midiCcKey(1, 11), 127.f / 127}, {0, .5f}, {midiCcKey(1, 11), 2.f}}};
    const auto before = engine.stats().invalidEvents;
    {
        AllocationProbe probe;
        for (int block = 0; block < 4; ++block)
            engine.process({ins, outs, 64}, {}, {}, {}, block == 0 ? std::span{events} : std::span<const PhysicalEvent>{});
    }
    CHECK(allocationCount == 0 && deallocationCount == 0);
    CHECK(engine.stats().invalidEvents == before + 2); // Key 0 and position 2.
    CHECK_NEAR(out[63], 1.f, 1e-5);                    // .5 x gain 2.
}

// A manual (knob) edit of a parameter its map owns: the knob's value holds
// and the map picks it up again from there (pickup, anchor = the new value).
BESSEL_TEST(control_map_manual_edit_takes_the_value_back, "control") {
    auto c = prep(rig());
    cc(*c, 0);
    cc(*c, 64);
    CHECK_NEAR(gain(*c), 64.f / 127 * 10, 1e-5);
    ControlCommand edit = command(ControlCommandKind::manual, {}, 8);
    edit.address = {"g", "gain"};
    CHECK(c->apply(edit) == ControlOutcome::applied);
    CHECK_NEAR(gain(*c), 8, 0);
    cc(*c, 90); // 7.09: not yet at 8.
    CHECK_NEAR(gain(*c), 8, 0);
    cc(*c, 110); // 8.66: crossed 8.
    CHECK_NEAR(gain(*c), 110.f / 127 * 10, 1e-5);
}

// Hold takes over again on the next movement; an immediate map that owns its
// parameter refuses the knob, as a Scene binding does (it could not re-engage).
BESSEL_TEST(control_map_manual_edit_with_hold_and_immediate, "control") {
    auto hold = rig();
    hold.controls.bindings = {mapped(TakeoverPolicy::hold)};
    auto c = prep(hold);
    cc(*c, 0);
    cc(*c, 64);
    CHECK_NEAR(gain(*c), 64.f / 127 * 10, 1e-5);
    ControlCommand edit = command(ControlCommandKind::manual, {}, 8);
    edit.address = {"g", "gain"};
    CHECK(c->apply(edit) == ControlOutcome::applied);
    CHECK_NEAR(gain(*c), 8, 0);
    cc(*c, 64); // The same position again: no movement.
    CHECK_NEAR(gain(*c), 8, 0);
    cc(*c, 65);
    CHECK_NEAR(gain(*c), 65.f / 127 * 10, 1e-5);
    auto immediate = rig();
    immediate.controls.bindings = {mapped(TakeoverPolicy::immediate)};
    auto d = prep(immediate);
    cc(*d, 64);
    CHECK(d->apply(edit) == ControlOutcome::rejected);
    CHECK_NEAR(gain(*d), 64.f / 127 * 10, 1e-5);
    cc(*d, 70);
    CHECK_NEAR(gain(*d), 70.f / 127 * 10, 1e-5);
}

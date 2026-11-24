#include "bessel/control/control_runtime.hpp"
#include "bessel/persistence/state_codec.hpp"
#include "support/test_harness.hpp"
#include <cstdio>
using namespace bessel;
BESSEL_TEST(version_strict_manifest_copy_and_future_rejection, "version") {
    RigPreset p;
    p.graph.rigId = "r";
    p.graph.nodes = {{"g", "utility.gain"}};
    auto v = validatePreset(p);
    CHECK(v);
    CHECK(v.value->modules.size() == 1);
    CHECK(p.modules.empty());
    p = *v.value;
    // Only the current schema is written; older ones are converted on decode.
    for (auto version : {0u, currentPresetSchema - 1, currentPresetSchema + 1}) {
        auto bad = p;
        bad.schemaVersion = version;
        CHECK(!encodePreset(bad));
    }
    auto bad = p;
    bad.modules[0].algorithmVersion = 2;
    CHECK(!encodePreset(bad));
    bad = p;
    bad.modules[0].parameterSchemaVersion = 2;
    CHECK(!encodePreset(bad));
    bad = p;
    bad.modules[0].qualityProfile = "future";
    CHECK(!encodePreset(bad));
    bad = p;
    bad.graph.nodes[0].typeId = "unknown";
    CHECK(!encodePreset(bad));
    bad = p;
    bad.modules[0].instanceId = "missing";
    CHECK(!encodePreset(bad));
}

namespace {
// Rewrites an encoded preset as if an older schema had written it: the schema is the first
// field of the payload, and the header carries the payload's checksum.
std::string asSchema(std::string bytes, std::uint32_t schema, std::size_t at = 74) {
    for (std::size_t i = 0; i < 4; ++i)
        bytes[at + i] = static_cast<char>((schema >> (8 * i)) & 255);
    const auto sum = sha256(std::string_view{bytes}.substr(74));
    bytes.replace(10, 64, sum);
    return bytes;
}
float base(const RigPreset &p, std::string_view parameter) {
    for (auto &v : p.controls.baseValues)
        if (v.address.parameterId == parameter)
            return v.value;
    return -1000;
}
} // namespace
// Schema 1 -> 2 moved the Compressor to the parameter index ranges and defaults. A schema-1
// preset keeps its values, the old defaults it relied on, and the values its host slots and
// scenes pointed at.
BESSEL_TEST(version_schema_one_compressor_keeps_its_sound, "version") {
    RigPreset p;
    p.graph.rigId = "r";
    p.graph.nodes = {{"in", "utility.input"}, {"c", "dynamics.compressor"}, {"out", "utility.output"}};
    p.graph.connections = {{"in", "out", "c", "in"}, {"c", "out", "out", "in"}};
    p.controls.baseValues = {{{"c", "threshold"}, -30}};
    p.controls.scenes = {{"A", {{{"c", "makeup"}, 6}}, {}}};
    p.controls.defaultScene = "A";
    p.controls.hostSlots = {{1, {"c", "attack"}, .5f}};
    auto encoded = encodePreset(p);
    CHECK(encoded);
    auto current = decodePreset(*encoded.value);
    CHECK(current);
    CHECK(!current.migrated);
    CHECK(current.value->controls.baseValues.size() == 1);

    auto old = decodePreset(*encodePresetAsSchema(p, 1).value);
    CHECK(old);
    CHECK(old.migrated);
    const auto &m = *old.value;
    CHECK(m.schemaVersion == currentPresetSchema);
    CHECK(base(m, "threshold") == -30);
    // Schema-1 defaults that differ from the new ones become explicit.
    CHECK(base(m, "ratio") == 4);
    CHECK(base(m, "release") == 150);
    CHECK(base(m, "attack") == 10);
    CHECK(base(m, "makeup") == -1000); // Same default as before: still inherited.
    CHECK(m.controls.scenes[0].values[0].value == 6);
    // Host slot .5 meant 50.05 ms on the old 0.1-100 ms range; it still does on 0.1-200 ms.
    CHECK_NEAR(.1f + m.controls.hostSlots[0].normalizedValue * 199.9f, 50.05f, 1e-3);
    CHECK(encodePreset(m)); // Saves as the current schema.

    // Written by the schema-2 build: its Compressor already had the new definitions.
    auto two = decodePreset(*encodePresetAsSchema(p, 2).value);
    CHECK(two && two.migrated && two.value->controls.baseValues.size() == 1);
    CHECK(two.value->controls.hostSlots[0].normalizedValue == .5f);
    CHECK(!decodePreset(asSchema(*encoded.value, 0)));
    CHECK(!decodePreset(asSchema(*encoded.value, currentPresetSchema + 1)));
}

// Renamed and split parameters: a host slot follows a parameter that only changed name, and
// one on a parameter that was split hands its value to the base and loses its target. The
// codec does not check parameter IDs, so the schema-1 IDs are written as they were and the
// schema field rewritten.
BESSEL_TEST(version_schema_one_slots_follow_renames_and_splits, "version") {
    RigPreset p;
    p.graph.rigId = "r";
    p.graph.nodes = {{"in", "utility.input"}, {"clip", "drive.hard_clip"}, {"d", "delay.digital"},
                     {"out", "utility.output"}};
    p.graph.connections = {{"in", "out", "clip", "in"}, {"clip", "out", "d", "in"}, {"d", "out", "out", "in"}};
    p.controls.baseValues = {{{"clip", "filter"}, 2}};
    p.controls.hostSlots = {{1, {"clip", "distortion"}, .4f}, {2, {"d", "sync"}, .6f}};
    // The host slot overrode this Scene's sync before; after migration the Scene must not
    // bring its own division back. Its value on the renamed distortion stays pinned.
    p.controls.scenes = {{"A", {{{"d", "sync"}, 1}, {{"clip", "distortion"}, 0}}, {}}};
    p.controls.defaultScene = "A";
    auto encoded = encodePreset(p);
    CHECK(encoded);
    // Written by schema 1 (through both steps) or by the schema-2 build (step 2 -> 3 only):
    // those parameters changed in step 2 -> 3 either way.
    for (const std::uint32_t schema : {1u, 2u}) {
    auto old = decodePreset(*encodePresetAsSchema(p, schema).value);
    CHECK(old && old.migrated);
    const auto &m = old.value->controls;
    // distortion 0-10 -> drive 0-10: same place, new name, still driving it.
    CHECK(m.hostSlots[0].address.parameterId == "drive" && m.hostSlots[0].targetValid);
    CHECK_NEAR(m.hostSlots[0].normalizedValue, .4f, 1e-6);
    // filter 2 (dark at 10) -> tone 80 % (bright at 100).
    CHECK(base(*old.value, "tone") == 80);
    // sync .6 of 0-5 = 3 (1/8) -> Sync mode at division 1 (1/8), held in the base; the slot
    // keeps its place but no longer drives anything.
    CHECK(!m.hostSlots[1].targetValid);
    CHECK(base(*old.value, "mode") == 1 && base(*old.value, "division") == 1);
    CHECK(base(*old.value, "sync") == -1000);
    std::vector<std::string> scene;
    for (const auto &v : m.scenes[0].values) scene.push_back(v.address.instanceId + "." + v.address.parameterId);
    CHECK(scene == std::vector<std::string>{"clip.drive"});
    CHECK(encodePreset(*old.value));
    }
}

// A schema-1 DAW state whose active Scene has a pedal binding on a renamed or split parameter
// still restores: the binding readback follows the rename, or goes with the binding.
BESSEL_TEST(version_schema_one_scene_bindings_restore, "version") {
    struct Case { const char *type, *bound; std::vector<std::pair<const char *, float>> values; };
    for (const auto &k : {Case{"drive.overdrive", "tone", {{"drive", 15}, {"tone", 4000}, {"level", 0}, {"input", 0}, {"bypass", 0}}},
                          Case{"drive.hard_clip", "distortion", {{"distortion", 6}, {"filter", 4}, {"level", 0}, {"input", 0}, {"bypass", 0}}},
                          Case{"drive.fuzz", "fuzz", {{"fuzz", 7}, {"tone", 5000}, {"level", 0}, {"input", 0}, {"bypass", 0}}},
                          Case{"delay.digital", "sync", {{"time", 350}, {"feedback", .35f}, {"mix", .3f}, {"sync", 0}, {"bypass", 0}}}}) {
        RigPreset p;
        p.graph.rigId = "r";
        p.graph.nodes = {{"in", "utility.input", 2}, {"fx", k.type, 2}, {"out", "utility.output", 2}};
        p.graph.connections = {{"in", "out", "fx", "in"}, {"fx", "out", "out", "in"}};
        ControlBinding b;
        b.id = "b";
        b.sourceId = "pedal";
        b.target = {{"fx", k.bound}, 0, 1, 1};
        b.takeover = TakeoverPolicy::immediate;
        p.controls.scenes = {{"A", {}, {b}}};
        p.controls.defaultScene = "A";
        DawState d;
        d.committed = p;
        d.applied.generation = 1;
        d.applied.document = p.controls;
        d.applied.state.sceneId = "A";
        for (auto [id, v] : k.values)
            d.applied.state.parameters.push_back({{"fx", id}, v, v, std::nullopt, ControlSource::base});
        d.applied.state.bindings.push_back({"b", {"fx", k.bound}, TakeoverState::offline, 0, 0});
        d.applied.state.sources.push_back({"pedal", 0, false});
        auto encoded = encodeDawState(d);
        CHECK(encoded);
                for (const std::uint32_t schema : {1u, 2u}) {
            auto old = decodeDawState(*encodeDawStateAsSchema(d, schema).value);
            CHECK(old && old.migrated);
            auto restored = compileControl(old.value->committed, makeBuiltinCatalog(old.value->committed), {},
                                           RigLoadMode::restoreDaw, old.value->applied);
            if (!restored)
                for (auto &x : restored.diagnostics) std::fprintf(stderr, "%s: %s\n", k.type, x.message.c_str());
            CHECK(restored);
        }
    }
}

// Schema 4 -> 5: a macro and a Control Map entry on the 3-band EQ's Mid frequency (linear,
// 200..5000 Hz) move onto the Parametric EQ's band 2 frequency, which is on a log scale. They
// keep their linear sweep: half way is still 2600 Hz, not the geometric mean (1000 Hz).
// The 3-band EQ no longer exists, so the schema-4 document is built in memory.
#include "../../src/persistence/parameter_migration.hpp"
BESSEL_TEST(version_schema_four_eq_bindings_keep_their_sweep, "version") {
    RigPreset p;
    p.schemaVersion = 4;
    p.graph.rigId = "r";
    p.graph.nodes = {{"in", "utility.input"}, {"eq", "eq.three_band"}, {"out", "utility.output"}};
    p.graph.connections = {{"in", "out", "eq", "in"}, {"eq", "out", "out", "in"}};
    p.controls.macros = {{"m", {{{"eq", "mid_freq"}, 200, 5000, 1}}}};
    p.controls.scenes = {{"A", {}, {{"pedal", "pedal", {}, "m", TakeoverPolicy::immediate}}}};
    p.controls.defaultScene = "A";
    CHECK(migratePreset(p));
    CHECK(p.graph.nodes[1].typeId == "eq.parametric");
    const auto &t = p.controls.macros[0].targets[0];
    CHECK(t.address == ParameterAddress{"eq", "b2_freq"} && t.minimum == 200 && t.maximum == 5000 && t.linear);
    auto c = compileControl(p, makeBuiltinCatalog(p));
    for (const auto &d : c.diagnostics) std::fprintf(stderr, "%s\n", d.message.c_str());
    CHECK(c);
    c.control->activate(1, nullptr);
    ControlCommand move;
    move.generation = 1;
    move.sequence = 1;
    move.kind = ControlCommandKind::physical;
    move.id = "pedal";
    move.value = .5f;
    CHECK(c.control->apply(move) == ControlOutcome::applied);
    c.control->publish();
    const auto frame = c.control->snapshot();
    CHECK(frame);
    for (const auto &r : frame->state.parameters)
        if (r.address == ParameterAddress{"eq", "b2_freq"}) CHECK_NEAR(r.effectiveValue, 2600, .01);
    // The same through the codec: the marker is saved (schema 5) and read back.
    auto bytes = encodePreset(p);
    CHECK(bytes);
    auto back = decodePreset(*bytes.value);
    CHECK(back && back.value->controls.macros[0].targets[0].linear);
    // A Control Map entry on Mid frequency likewise.
    RigPreset q = p;
    q.schemaVersion = 4;
    q.graph.nodes[1].typeId = "eq.three_band";
    q.controls = {};
    q.controls.bindings = {{"map", midiCcSourceId(1, 2), {{"eq", "mid_freq"}, 200, 5000, 1}, "", TakeoverPolicy::immediate}};
    CHECK(migratePreset(q));
    CHECK(q.controls.bindings[0].target.address.parameterId == "b2_freq" && q.controls.bindings[0].target.linear);
}

// Schema 8 adds the Performance page: written and read back; a schema-7 writer refuses it and a
// schema-7 file reads with none. Duplicates, inverted ranges and long labels are refused.
BESSEL_TEST(version_schema_eight_performance_page, "version") {
    RigPreset p;
    p.graph.rigId = "r";
    p.graph.nodes = {{"g", "utility.gain"}};
    p.controls.performance = {{{"g", "gain"}, "Lead level", 0.5f, 1.5f}};
    auto bytes = encodePreset(p);
    CHECK(bytes);
    auto back = decodePreset(*bytes.value);
    CHECK(back && !back.migrated && back.value->controls.performance == p.controls.performance);
    CHECK(!encodePresetAsSchema(p, 7));
    auto seven = p;
    seven.controls.performance.clear();
    auto old = decodePreset(*encodePresetAsSchema(seven, 7).value);
    CHECK(old && old.migrated && old.value->controls.performance.empty());
    for (auto bad : {std::vector<PerformanceControl>{{{"g", "gain"}, "a", 0, 1}, {{"g", "gain"}, "b", 0, 1}},
                     std::vector<PerformanceControl>{{{"g", "gain"}, "a", 1, 0}},
                     std::vector<PerformanceControl>{{{"g", "gain"}, std::string(40, 'x'), 0, 1}}}) {
        auto q = p;
        q.controls.performance = bad;
        CHECK(!encodePreset(q));
    }
}

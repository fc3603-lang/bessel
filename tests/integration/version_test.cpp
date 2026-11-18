#include "bessel/persistence/state_codec.hpp"
#include "support/test_harness.hpp"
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
std::string asSchema(std::string bytes, std::uint32_t schema) {
    for (int i = 0; i < 4; ++i)
        bytes[74 + i] = static_cast<char>((schema >> (8 * i)) & 255);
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

    auto old = decodePreset(asSchema(*encoded.value, 1));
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
    auto encoded = encodePreset(p);
    CHECK(encoded);
    auto old = decodePreset(asSchema(*encoded.value, 1));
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
    CHECK(encodePreset(*old.value));
}

#include "bessel/application/serial_asset_order.hpp"
#include "support/test_harness.hpp"

#include <algorithm>
#include <array>

using namespace bessel;

namespace {
RigPreset serialPreset(bool cabFirst = false, bool converter = false) {
    RigPreset p;
    p.graph.rigId = "serial.asset.order";
    p.graph.nodes = {{"in", "utility.input"}, {"g", "utility.gain"},
                     {"amp", "amp.nam.lstm"}, {"cab", "cab.ir"},
                     {"out", "utility.output", converter ? 2u : 1u}};
    p.graph.nodes[1].gain = .75f;
    p.graph.nodes[2].layoutSlot = cabFirst ? 5 : 3;
    p.graph.nodes[3].layoutSlot = cabFirst ? 3 : 5;
    p.graph.connections = cabFirst
        ? std::vector<Connection>{{"in", "out", "g", "in"}, {"g", "out", "cab", "in"},
                                  {"cab", "out", "amp", "in"}}
        : std::vector<Connection>{{"in", "out", "g", "in"}, {"g", "out", "amp", "in"},
                                  {"amp", "out", "cab", "in"}};
    const auto last = cabFirst ? "amp" : "cab";
    if (converter) {
        p.graph.nodes.push_back({"convert", "utility.mono_to_stereo"});
        p.graph.connections.push_back({last, "out", "convert", "in"});
        p.graph.connections.push_back({"convert", "out", "out", "in"});
    } else {
        p.graph.connections.push_back({last, "out", "out", "in"});
    }
    for (const auto &n : p.graph.nodes) p.modules.push_back({n.instanceId, n.typeId});
    p.assets = {{"amp", "/nonexistent/serial-model.nam", std::string(64, 'a')},
                {"cab", "/nonexistent/serial-ir.wav", std::string(64, 'b')}};
    p.controls.baseValues = {{{"g", "gain"}, .75f}, {{"amp", "gain"}, 1.25f},
                             {{"cab", "gain"}, .5f}};
    p.controls.macros = {{"tone", {{{"amp", "gain"}, 0, 1, 2},
                                    {{"cab", "gain"}, 1, 0, .5f}}}};
    SceneDefinition scene;
    scene.id = "lead";
    scene.values = {{{"amp", "gain"}, .8f}, {{"cab", "gain"}, .6f}};
    scene.bindings = {{"pedal", "expression", {{"amp", "gain"}, .1f, .9f, 2},
                       {}, TakeoverPolicy::hold},
                      {"macro", "knob", {}, "tone", TakeoverPolicy::immediate}};
    p.controls.scenes.push_back(scene);
    p.controls.defaultScene = "lead";
    p.controls.stomps = {{"boost", {{{"amp", "gain"}, 2}}, true}};
    for (unsigned i = 0; i < 128; ++i)
        p.controls.hostSlots.push_back({i, {i == 0 ? "g" : (i % 2 ? "amp" : "cab"), "gain"},
                                       static_cast<float>(i) / 127, i != 126, i != 127});
    return p;
}

template<class Preset> auto &node(Preset &p, std::string_view id) {
    const auto it = std::find_if(p.graph.nodes.begin(), p.graph.nodes.end(),
                                [&](const auto &n) { return n.instanceId == id; });
    CHECK(it != p.graph.nodes.end());
    return *it;
}

void samePreset(const RigPreset &actual, const RigPreset &expected) {
    CHECK(actual.graph == expected.graph);
    const auto a = encodePreset(actual), e = encodePreset(expected);
    CHECK(a); CHECK(e); CHECK(*a.value == *e.value);
}

void rejected(const RigPreset &p) {
    const auto graphBefore = p.graph;
    const auto inspected = inspectSerialAssetOrder(p.graph);
    CHECK(!inspected); CHECK(!inspected.diagnostics.empty());
    const auto swapped = swapSerialAssets(p);
    CHECK(!swapped); CHECK(!swapped.diagnostics.empty());
    CHECK(p.graph == graphBefore);
}
} // namespace

// Catch inferring order from node storage, layout, or only one recognized order.
BESSEL_TEST(serial_asset_order_inspects_both_orders_and_optional_converter, "serial_asset_order") {
    for (bool cabFirst : {false, true}) for (bool converter : {false, true}) {
        auto p = serialPreset(cabFirst, converter);
        node(p, "amp").typeId = "amp.nam.wavenet";
        node(p, "amp").layoutSlot = -97;
        node(p, "cab").layoutSlot = 210;
        std::reverse(p.graph.nodes.begin(), p.graph.nodes.end());
        std::reverse(p.graph.connections.begin(), p.graph.connections.end());
        const auto order = inspectSerialAssetOrder(p.graph);
        CHECK(order); CHECK(order.diagnostics.empty());
        CHECK(*order.value == (cabFirst ? SerialAssetOrder::cabThenAmp : SerialAssetOrder::ampThenCab));
    }
}

// Catch changing identities/parameters/controls or dropping values while rewiring.
BESSEL_TEST(serial_asset_order_swap_rewires_and_preserves_the_entire_preset, "serial_asset_order") {
    auto p = serialPreset();
    node(p, "amp").mixGains = {.3f, .8f};
    node(p, "amp").delayFrames = 33;
    node(p, "cab").algorithmLatencyFrames = 21;
    node(p, "in").interfaceChannel = 2;
    const auto before = p;
    auto expected = p;
    expected.graph.connections = {{"in", "out", "g", "in"}, {"g", "out", "cab", "in"},
                                   {"cab", "out", "amp", "in"}, {"amp", "out", "out", "in"}};
    node(expected, "amp").layoutSlot = 5;
    node(expected, "cab").layoutSlot = 3;
    const auto swapped = swapSerialAssets(p);
    CHECK(swapped); CHECK(swapped.diagnostics.empty());
    samePreset(*swapped.value, expected);
    samePreset(p, before);
    const auto order = inspectSerialAssetOrder(swapped.value->graph);
    CHECK(order); CHECK(*order.value == SerialAssetOrder::cabThenAmp);
}

// Catch CAB->AMP not returning AMP->CAB, or moving the converter before assets.
BESSEL_TEST(serial_asset_order_reverse_swap_keeps_converter_and_edge_storage_order, "serial_asset_order") {
    auto p = serialPreset(true, true);
    std::reverse(p.graph.nodes.begin(), p.graph.nodes.end());
    std::reverse(p.graph.connections.begin(), p.graph.connections.end());
    auto expected = p;
    expected.graph.connections = {{"convert", "out", "out", "in"}, {"cab", "out", "convert", "in"},
                                   {"amp", "out", "cab", "in"}, {"g", "out", "amp", "in"},
                                   {"in", "out", "g", "in"}};
    node(expected, "amp").layoutSlot = 3;
    node(expected, "cab").layoutSlot = 5;
    const auto swapped = swapSerialAssets(p);
    CHECK(swapped); samePreset(*swapped.value, expected);
}

// Catch lossy sorting/canonicalization, including legacy zero layout normalization.
BESSEL_TEST(serial_asset_order_two_swaps_roundtrip_and_leave_zero_layout_unchanged, "serial_asset_order") {
    for (bool cabFirst : {false, true}) for (bool converter : {false, true}) {
        auto p = serialPreset(cabFirst, converter);
        node(p, "amp").layoutSlot = 0;
        node(p, "cab").layoutSlot = 0;
        std::rotate(p.graph.nodes.begin(), p.graph.nodes.begin() + 2, p.graph.nodes.end());
        std::rotate(p.graph.connections.begin(), p.graph.connections.begin() + 1, p.graph.connections.end());
        const auto once = swapSerialAssets(p);
        CHECK(once); CHECK(node(*once.value, "amp").layoutSlot == 0);
        CHECK(node(*once.value, "cab").layoutSlot == 0);
        const auto twice = swapSerialAssets(*once.value);
        CHECK(twice); samePreset(*twice.value, p);
    }
}

// Catch accidental codec/platform/asset validation in a structural value command.
BESSEL_TEST(serial_asset_order_does_not_validate_assets_channels_or_version_metadata, "serial_asset_order") {
    auto p = serialPreset();
    p.schemaVersion = 99;
    p.modules[2].algorithmVersion = 72;
    p.modules[3].parameterSchemaVersion = 19;
    p.modules[2].qualityProfile = "caller-owned";
    p.assets[0].path = "";
    p.assets[0].sha256 = "unchecked";
    node(p, "amp").channels = 47;
    p.controls.hostSlots[0].normalizedValue = 4;
    CHECK(inspectSerialAssetOrder(p.graph));
    const auto swapped = swapSerialAssets(p);
    CHECK(swapped);
    CHECK(swapped.value->schemaVersion == 99);
    CHECK(swapped.value->modules[2].algorithmVersion == 72);
    CHECK(swapped.value->modules[3].parameterSchemaVersion == 19);
    CHECK(swapped.value->modules[2].qualityProfile == "caller-owned");
    CHECK(swapped.value->assets[0].path.empty());
    CHECK(swapped.value->assets[0].sha256 == "unchecked");
    CHECK(node(*swapped.value, "amp").channels == 47);
    CHECK(swapped.value->controls.hostSlots[0].normalizedValue == 4);
    CHECK(p.graph.connections[1].destinationId == "amp");
    CHECK(p.graph.nodes[2].layoutSlot == 3);
}

// Catch accepting missing roles, duplicate IDs, or unsupported extra modules.
BESSEL_TEST(serial_asset_order_rejects_missing_duplicate_and_extra_nodes, "serial_asset_order") {
    for (const auto id : {"in", "g", "amp", "cab", "out"}) {
        auto p = serialPreset();
        std::erase_if(p.graph.nodes, [&](const auto &n) { return n.instanceId == id; });
        rejected(p);
        p = serialPreset();
        p.graph.nodes.push_back(node(p, id));
        rejected(p);
    }
    auto p = serialPreset();
    p.graph.nodes.push_back({"extra", "utility.gain"}); rejected(p);
    p = serialPreset();
    node(p, "cab").instanceId = "amp"; rejected(p);
    p = serialPreset(true, true);
    p.graph.nodes.push_back({"convert", "utility.mono_to_stereo"}); rejected(p);
}

// Catch treating canonical IDs alone as adequate native role identification.
BESSEL_TEST(serial_asset_order_rejects_wrong_node_types_and_noncanonical_ids, "serial_asset_order") {
    for (const auto id : {"in", "g", "amp", "cab", "out", "convert"}) {
        auto p = serialPreset(false, true);
        node(p, id).typeId = "utility.delay"; rejected(p);
        p = serialPreset(false, true);
        node(p, id).instanceId = std::string(id) + "2"; rejected(p);
    }
    auto p = serialPreset(false, true);
    node(p, "convert").typeId = "utility.stereo_to_mono"; rejected(p);
}

// Catch count-only inspection, fanout/duplicates, cycles, orphaned conversion,
// bypasses, and accepting chains with the fixed input/gain roles moved.
BESSEL_TEST(serial_asset_order_rejects_every_incomplete_duplicate_or_extra_edge, "serial_asset_order") {
    for (bool cabFirst : {false, true}) for (bool converter : {false, true}) {
        const auto good = serialPreset(cabFirst, converter);
        for (std::size_t i = 0; i < good.graph.connections.size(); ++i) {
            auto p = good;
            p.graph.connections.erase(p.graph.connections.begin() + static_cast<std::ptrdiff_t>(i));
            rejected(p);
            p = good;
            p.graph.connections[i] = good.graph.connections[(i + 1) % good.graph.connections.size()];
            rejected(p);
            p = good;
            p.graph.connections.push_back(good.graph.connections[i]); rejected(p);
            p = good;
            std::swap(p.graph.connections[i].sourceId, p.graph.connections[i].destinationId);
            rejected(p);
        }
        auto p = good;
        p.graph.connections.push_back({"g", "out", "out", "in"}); rejected(p);
        p = good;
        p.graph.connections[1].destinationId = "unknown"; rejected(p);
    }
    auto p = serialPreset(false, true);
    p.graph.connections = {{"in", "out", "g", "in"}, {"g", "out", "amp", "in"},
                           {"amp", "out", "cab", "in"}, {"cab", "out", "out", "in"},
                           {"convert", "out", "out", "in"}};
    rejected(p);
    p = serialPreset();
    p.graph.connections = {{"in", "out", "amp", "in"}, {"amp", "out", "g", "in"},
                           {"g", "out", "cab", "in"}, {"cab", "out", "out", "in"}};
    rejected(p);
}

// Catch ignoring port direction/names or permitting sidechain as an audio edge.
BESSEL_TEST(serial_asset_order_rejects_wrong_ports_and_sidechain_on_every_edge, "serial_asset_order") {
    for (bool cabFirst : {false, true}) {
        const auto good = serialPreset(cabFirst, true);
        for (std::size_t i = 0; i < good.graph.connections.size(); ++i) {
            for (const auto port : {"", "in", "other"}) {
                auto p = good; p.graph.connections[i].sourcePort = port; rejected(p);
            }
            for (const auto port : {"", "out", "other"}) {
                auto p = good; p.graph.connections[i].destinationPort = port; rejected(p);
            }
            auto p = good; p.graph.connections[i].kind = PortKind::sidechain; rejected(p);
            p = good; p.graph.connections.push_back({"amp", "out", "cab", "in", PortKind::sidechain});
            rejected(p);
        }
    }
}

// Catch persistence silently reverting graph order or changing control identity.
BESSEL_TEST(serial_asset_order_codec_roundtrip_retains_each_swapped_order, "serial_asset_order") {
    for (bool cabFirst : {false, true}) {
        auto p = serialPreset(cabFirst, true);
        node(p, "amp").typeId = "amp.nam.wavenet";
        p.modules[2].typeId = "amp.nam.wavenet";
        const auto swapped = swapSerialAssets(p); CHECK(swapped);
        const auto bytes = encodePreset(*swapped.value); CHECK(bytes);
        const auto restored = decodePreset(*bytes.value); CHECK(restored);
        samePreset(*restored.value, *swapped.value);
        const auto order = inspectSerialAssetOrder(restored.value->graph); CHECK(order);
        CHECK(*order.value == (cabFirst ? SerialAssetOrder::ampThenCab : SerialAssetOrder::cabThenAmp));
    }
}

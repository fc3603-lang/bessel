#include "bessel/application/graph_edit.hpp"
#include "support/test_modules.hpp"

#include <algorithm>

using namespace bessel;
using namespace bessel::test;

namespace {
// in -> g(x2) -> s(x^2) -> d(x3) -> out, legacy all-zero layout.
RigPreset chain() {
    RigPreset p;
    p.graph = identity();
    auto g = node("g", "gain"), d = node("d", "gain"), s = node("s", "gain");
    g.gain = 2;
    d.gain = 3;
    s.typeId = "test.square";
    p.graph.nodes.insert(p.graph.nodes.begin() + 1, {g, s, d});
    p.graph.connections = {wire("i", "g"), wire("g", "s"), wire("s", "d"), wire("d", "o")};
    p.controls.baseValues = {{{"g", "gain"}, 2}, {{"d", "gain"}, 3}};
    p.controls.hostSlots = {{0, {"g", "gain"}, .5f}, {1, {"d", "gain"}, .25f}};
    p.assets = {{"s", "/nonexistent/asset", std::string(64, 'a')}};
    return p;
}
const NodeSpec &at(const RigPreset &p, std::string_view id) {
    const auto it = std::find_if(p.graph.nodes.begin(), p.graph.nodes.end(),
                                 [&](const NodeSpec &n) { return n.instanceId == id; });
    CHECK(it != p.graph.nodes.end());
    return *it;
}
std::vector<float> render(const RigPreset &p, std::vector<float> input) {
    Engine e;
    e.prepare({});
    const auto errors = e.loadRig(p.graph, {}, testRegistry());
    CHECK(errors.empty());
    return run(e, {std::move(input)})[0];
}
template <class T> void rejectedUnchanged(const CodecResult<T> &result, const RigPreset &now,
                                          const RigPreset &before) {
    CHECK(!result);
    CHECK(!result.diagnostics.empty());
    CHECK(now.graph == before.graph);
}
} // namespace

// Catch deriving position from document order or trusting legacy zero slots.
BESSEL_TEST(graph_edit_layout_resolves_legacy_and_keeps_explicit_slots, "graph_edit") {
    auto p = chain();
    std::reverse(p.graph.nodes.begin(), p.graph.nodes.end());
    CHECK(signalOrder(p.graph) == std::vector<std::string>({"g", "s", "d"}));
    auto layout = resolveLayout(p.graph);
    CHECK(layout.size() == 3 && layout["g"] == 1 && layout["s"] == 3 && layout["d"] == 5);
    CHECK(!layout.contains("i") && !layout.contains("o"));
    for (auto &n : p.graph.nodes) {
        if (n.instanceId == "g") n.layoutSlot = 17;
        if (n.instanceId == "s") n.layoutSlot = 0;
        if (n.instanceId == "d") n.layoutSlot = 31;
    }
    layout = resolveLayout(p.graph);
    CHECK(layout["g"] == 17 && layout["s"] == 0 && layout["d"] == 31);
    for (auto &n : p.graph.nodes)
        if (n.instanceId == "d") n.layoutSlot = 17; // Collision falls back to signal order.
    layout = resolveLayout(p.graph);
    CHECK(layout["g"] == 1 && layout["s"] == 3 && layout["d"] == 5);
    const auto normalized = normalizeLayout(p);
    CHECK(at(normalized, "g").layoutSlot == 1 && at(normalized, "d").layoutSlot == 5);
    CHECK(normalized.graph.connections == p.graph.connections);
}

// Catch a swap that only moves pictures: the rendered samples must change, and
// identities, parameters, assets and Host Slots must stay with their module.
BESSEL_TEST(graph_edit_swap_changes_audio_order_and_keeps_identity, "graph_edit") {
    const auto p = chain();
    const auto before = p;
    checkSignal(render(p, {.25f, -.5f}), {.75f, 3}); // 3 * (2x)^2
    const auto swapped = swapNodes(p, "g", "s");
    CHECK(swapped);
    CHECK(p.graph == before.graph);
    checkSignal(render(*swapped.value, {.25f, -.5f}), {.375f, 1.5f}); // 3 * 2 * x^2
    CHECK(swapped.value->graph.connections ==
          std::vector<Connection>({wire("i", "s"), wire("s", "g"), wire("g", "d"), wire("d", "o")}));
    CHECK(at(*swapped.value, "g").layoutSlot == 3 && at(*swapped.value, "s").layoutSlot == 1);
    CHECK(at(*swapped.value, "d").layoutSlot == 5);
    CHECK(at(*swapped.value, "g").gain == 2 && at(*swapped.value, "s").typeId == "test.square");
    CHECK(swapped.value->controls == p.controls);
    CHECK(swapped.value->assets.size() == 1 && swapped.value->assets[0].nodeId == "s");
    // Non-adjacent modules exchange roles without shifting the one between them.
    const auto outer = swapNodes(p, "d", "g");
    CHECK(outer);
    CHECK(outer.value->graph.connections ==
          std::vector<Connection>({wire("i", "d"), wire("d", "s"), wire("s", "g"), wire("g", "o")}));
    checkSignal(render(*outer.value, {.25f, -.5f}), {1.125f, 4.5f}); // 2 * (3x)^2
    CHECK(at(*outer.value, "s").layoutSlot == 3);
    const auto back = swapNodes(*outer.value, "g", "d");
    CHECK(back);
    CHECK(back.value->graph == normalizeLayout(p).graph);
}

BESSEL_TEST(graph_edit_swap_rejects_endpoints_missing_and_incompatible_roles, "graph_edit") {
    auto p = chain();
    const auto before = p;
    rejectedUnchanged(swapNodes(p, "g", "g"), p, before);
    rejectedUnchanged(swapNodes(p, "g", "missing"), p, before);
    rejectedUnchanged(swapNodes(p, "i", "g"), p, before);
    rejectedUnchanged(swapNodes(p, "g", "o"), p, before);
    // A Merge role needs two inputs; a single-path module cannot occupy it.
    RigPreset parallel;
    parallel.graph = identity();
    parallel.graph.nodes.push_back(node("sp", "split"));
    parallel.graph.nodes.push_back(node("m", "merge"));
    parallel.graph.nodes.push_back(node("g", "gain"));
    parallel.graph.connections = {wire("i", "sp"), wire("sp", "g", "a"), wire("g", "m", "out", "a"),
                                  wire("sp", "m", "b", "b"), wire("m", "o")};
    const auto parallelBefore = parallel;
    rejectedUnchanged(swapNodes(parallel, "g", "m"), parallel, parallelBefore);
    rejectedUnchanged(swapNodes(parallel, "sp", "m"), parallel, parallelBefore);
    auto wide = chain();
    wide.graph.nodes[1].channels = 2;
    const auto wideBefore = wide;
    rejectedUnchanged(swapNodes(wide, "g", "s"), wide, wideBefore);
}

BESSEL_TEST(graph_edit_insert_splits_exactly_one_connection, "graph_edit") {
    const auto p = chain();
    auto added = node("x", "gain");
    added.gain = 5;
    added.layoutSlot = -1;
    const auto inserted = insertNodeOnEdge(p, added, wire("s", "d"),
                                           AssetReference{"x", "/nonexistent/x", std::string(64, 'b')});
    CHECK(inserted);
    CHECK(inserted.value->graph.connections ==
          std::vector<Connection>({wire("i", "g"), wire("g", "s"), wire("s", "x"), wire("x", "d"),
                                   wire("d", "o")}));
    checkSignal(render(*inserted.value, {.25f, -.5f}), {3.75f, 15}); // 3 * 5 * (2x)^2
    // s resolves to slot 3; its preferred neighbour (5) is taken by d, so 6.
    CHECK(at(*inserted.value, "x").layoutSlot == 6);
    CHECK(at(*inserted.value, "g").layoutSlot == 1 && at(*inserted.value, "d").layoutSlot == 5);
    CHECK(inserted.value->assets.size() == 2 && inserted.value->controls == p.controls);
    auto placed = added;
    placed.layoutSlot = 12;
    const auto explicitSlot = insertNodeOnEdge(p, placed, wire("i", "g"));
    CHECK(explicitSlot && at(*explicitSlot.value, "x").layoutSlot == 12);
    const auto before = p;
    placed.layoutSlot = 3; // Occupied by s.
    rejectedUnchanged(insertNodeOnEdge(p, placed, wire("i", "g")), p, before);
    rejectedUnchanged(insertNodeOnEdge(p, added, wire("g", "d")), p, before);
    auto duplicate = added;
    duplicate.instanceId = "g";
    rejectedUnchanged(insertNodeOnEdge(p, duplicate, wire("s", "d")), p, before);
    auto split = node("x", "split");
    rejectedUnchanged(insertNodeOnEdge(p, split, wire("s", "d")), p, before);
    rejectedUnchanged(insertNodeOnEdge(p, added, wire("s", "d"),
                                       AssetReference{"g", "/x", std::string(64, 'c')}), p, before);
    CHECK(freshInstanceId(p.graph, "g") == "g2" && freshInstanceId(p.graph, "amp") == "amp");
}

// Catch a removal that leaves the path open, or that re-binds Host Slots.
BESSEL_TEST(graph_edit_remove_bridges_and_keeps_invalid_host_identity, "graph_edit") {
    const auto p = chain();
    const auto removed = removeNodeBridging(p, "s");
    CHECK(removed);
    CHECK(removed.value->graph.connections ==
          std::vector<Connection>({wire("i", "g"), wire("g", "d"), wire("d", "o")}));
    checkSignal(render(*removed.value, {.25f, -.5f}), {1.5f, -3});
    CHECK(removed.value->assets.empty());
    CHECK(removed.value->graph.nodes.size() == 4);
    const auto withoutGain = removeNodeBridging(p, "d");
    CHECK(withoutGain);
    CHECK(withoutGain.value->controls.baseValues ==
          std::vector<ParameterValue>({{{"g", "gain"}, 2}}));
    CHECK(withoutGain.value->controls.hostSlots == p.controls.hostSlots);
    const auto before = p;
    rejectedUnchanged(removeNodeBridging(p, "i"), p, before);
    rejectedUnchanged(removeNodeBridging(p, "missing"), p, before);
    auto open = p;
    open.graph.connections.pop_back();
    const auto openBefore = open;
    rejectedUnchanged(removeNodeBridging(open, "d"), open, openBefore);
    RigPreset parallel;
    parallel.graph = identity();
    parallel.graph.nodes.push_back(node("sp", "split"));
    parallel.graph.nodes.push_back(node("m", "merge"));
    parallel.graph.connections = {wire("i", "sp"), wire("sp", "m", "a", "a"),
                                  wire("sp", "m", "b", "b"), wire("m", "o")};
    const auto parallelBefore = parallel;
    rejectedUnchanged(removeNodeBridging(parallel, "sp"), parallel, parallelBefore);
    rejectedUnchanged(removeNodeBridging(parallel, "m"), parallel, parallelBefore);
}

BESSEL_TEST(graph_edit_place_moves_layout_only, "graph_edit") {
    const auto p = chain();
    const auto placed = placeNode(p, "s", 20);
    CHECK(placed && at(*placed.value, "s").layoutSlot == 20);
    CHECK(at(*placed.value, "g").layoutSlot == 1);
    CHECK(placed.value->graph.connections == p.graph.connections);
    checkSignal(render(*placed.value, {.25f, -.5f}), render(p, {.25f, -.5f}));
    const auto before = p;
    rejectedUnchanged(placeNode(p, "s", 1), p, before); // Occupied by g.
    rejectedUnchanged(placeNode(p, "s", 32), p, before);
    rejectedUnchanged(placeNode(p, "s", -1), p, before);
    rejectedUnchanged(placeNode(p, "o", 4), p, before);
}

// Catch bus renegotiation resetting a swapped order or dropping the adaptor.
BESSEL_TEST(graph_edit_adapt_main_bus_keeps_order_and_manages_adaptor, "graph_edit") {
    const auto swapped = swapNodes(chain(), "g", "s");
    CHECK(swapped);
    const auto &mono = *swapped.value;
    const auto monoStereo = adaptMainBus(mono, 1, 2);
    CHECK(monoStereo);
    CHECK(at(*monoStereo.value, "convert").typeId == "utility.mono_to_stereo");
    CHECK(at(*monoStereo.value, "o").channels == 2 && at(*monoStereo.value, "g").channels == 1);
    CHECK(monoStereo.value->graph.connections ==
          std::vector<Connection>({wire("i", "s"), wire("s", "g"), wire("g", "d"),
                                   wire("d", "convert"), wire("convert", "o")}));
    CHECK(signalOrder(monoStereo.value->graph) == std::vector<std::string>({"s", "g", "d"}));
    Engine e;
    e.prepare({});
    CHECK(e.loadRig(monoStereo.value->graph, {}, testRegistry()).empty());
    const auto out = run(e, {{.25f, -.5f}}, 2);
    checkSignal(out[0], {.375f, 1.5f});
    checkSignal(out[1], {.375f, 1.5f});
    const auto stereo = adaptMainBus(*monoStereo.value, 2, 2);
    CHECK(stereo);
    CHECK(stereo.value->graph.nodes.size() == mono.graph.nodes.size());
    for (const auto &n : stereo.value->graph.nodes) CHECK(n.channels == 2);
    CHECK(stereo.value->graph.connections == mono.graph.connections);
    const auto again = adaptMainBus(*stereo.value, 1, 1);
    CHECK(again && again.value->graph == mono.graph);
    CHECK(again.value->controls == mono.controls);
    const auto same = adaptMainBus(*monoStereo.value, 1, 2);
    CHECK(same && same.value->graph.nodes.size() == monoStereo.value->graph.nodes.size());
    const auto before = mono;
    rejectedUnchanged(adaptMainBus(mono, 2, 1), mono, before);
    rejectedUnchanged(adaptMainBus(mono, 0, 1), mono, before);
    rejectedUnchanged(adaptMainBus(mono, 1, 3), mono, before);
}

// chain(): in -> g(x2) -> s(x^2) -> d(x3) -> out. With input x the order shows
// in the result: g,s,d = 3(2x)^2; s,g,d = 6x^2; g,d,s = (6x)^2; d,g,s = (6x)^2.
BESSEL_TEST(graph_edit_order_by_layout_moves_one_module_and_keeps_everything_else, "graph_edit") {
    auto placed = chain();
    const auto cell = [&](RigPreset &p, const char *id, std::int32_t slot) {
        for (auto &n : p.graph.nodes) if (n.instanceId == id) n.layoutSlot = slot;
    };
    cell(placed, "g", 1); cell(placed, "s", 3); cell(placed, "d", 5);
    CHECK(render(placed, {1, .5f}) == std::vector<float>({12, 3}));
    // Already where its cell puts it: nothing changes.
    const auto same = orderByLayout(placed, "s");
    CHECK(same && same.value->graph.connections == placed.graph.connections);
    // s to column 0: first in the chain.
    auto early = placed; cell(early, "s", 16);
    const auto first = orderByLayout(early, "s");
    CHECK(first && signalOrder(first.value->graph) == std::vector<std::string>({"s", "g", "d"}));
    CHECK(render(*first.value, {1, .5f}) == std::vector<float>({6, 1.5f}));
    // s to column 7: last.
    auto late = placed; cell(late, "s", 15);
    const auto last = orderByLayout(late, "s");
    CHECK(last && signalOrder(last.value->graph) == std::vector<std::string>({"g", "d", "s"}));
    CHECK(render(*last.value, {1, .5f}) == std::vector<float>({36, 9}));
    // Same column as d: the upper row comes first.
    auto above = placed; cell(placed, "d", 13); above = placed; cell(above, "s", 5);
    const auto upper = orderByLayout(above, "s");
    CHECK(upper && signalOrder(upper.value->graph) == std::vector<std::string>({"g", "s", "d"}));
    auto below = placed; cell(below, "d", 5); cell(below, "s", 29);
    const auto lower = orderByLayout(below, "s");
    CHECK(lower && signalOrder(lower.value->graph) == std::vector<std::string>({"g", "d", "s"}));
    // Identity, cells, values, host slots and assets stay with their modules.
    for (const auto *result : {&first, &last}) {
        const auto &p = *result->value;
        CHECK(p.controls.baseValues == placed.controls.baseValues && p.controls.hostSlots.size() == 2);
        CHECK(p.assets == placed.assets && p.graph.nodes.size() == placed.graph.nodes.size());
        CHECK(at(p, "g").gain == 2 && at(p, "d").gain == 3 && at(p, "s").typeId == "test.square");
    }
    // Only the moved module is repositioned: others keep their order even
    // where their own cells disagree with it.
    auto mixed = placed; cell(mixed, "g", 6); cell(mixed, "d", 2); cell(mixed, "s", 4);
    const auto kept = orderByLayout(mixed, "s");
    CHECK(kept && signalOrder(kept.value->graph) == std::vector<std::string>({"s", "g", "d"}));
    // Endpoints and unknown modules are refused; a parallel graph is left alone.
    rejectedUnchanged(orderByLayout(placed, "i"), placed, placed);
    rejectedUnchanged(orderByLayout(placed, "missing"), placed, placed);
    auto parallel = placed;
    parallel.graph.connections.push_back(wire("g", "d"));
    cell(parallel, "s", 16);
    const auto untouched = orderByLayout(parallel, "s");
    CHECK(untouched && untouched.value->graph.connections == parallel.graph.connections);
}

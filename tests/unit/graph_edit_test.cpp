#include "bessel/application/graph_edit.hpp"
#include "support/test_modules.hpp"
#include "bessel/persistence/state_codec.hpp"

#include <algorithm>
#include <set>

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
    for (const auto &d : errors) std::fprintf(stderr, "render: %s %s %s\n", d.code.c_str(), d.nodeId.c_str(), d.message.c_str());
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
    rejectedUnchanged(placeNode(p, "s", gridSlots), p, before);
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

// chain(): in -> g(x2) -> s(x^2) -> d(x3) -> out. A parallel path around s
// adds the unprocessed signal to it: 3((2x)^2 + 2x).
BESSEL_TEST(graph_edit_parallel_path_adds_a_dry_branch_takes_modules_and_collapses, "graph_edit") {
    const auto base = normalizeLayout(chain());
    CHECK(render(base, {1, .5f}) == std::vector<float>({12, 3}));
    const auto forked = addParallelPath(base, "s");
    CHECK(forked);
    const auto &p = *forked.value;
    CHECK(render(p, {1, .5f}) == std::vector<float>({3 * (4 + 2), 3 * (1 + 1)}));
    CHECK(at(p, "split").typeId == "utility.split" && at(p, "merge").typeId == "utility.merge");
    CHECK(isJunctionNode(at(p, "split")) && !isJunctionNode(at(p, "s")));
    // Junctions take no cell and are not listed as modules; the layout stays.
    CHECK(signalOrder(p.graph) == std::vector<std::string>({"g", "s", "d"}));
    CHECK(resolveLayout(p.graph) == resolveLayout(base.graph));
    CHECK(p.controls.baseValues == base.controls.baseValues && p.assets == base.assets);
    rejectedUnchanged(placeNode(p, "split", 9), p, p);
    // A module on the new path: 3((2x)^2 + 5(2x)).
    NodeSpec five = node("five", "gain"); five.gain = 5; five.layoutSlot = 20;
    const auto filled = insertNodeOnEdge(p, five, {"split", "b", "merge", "b"});
    CHECK(filled && render(*filled.value, {1, .5f}) == std::vector<float>({3 * (4 + 10), 3 * (1 + 5)}));
    // Its cell orders it within its own path only: nothing else is rewired.
    const auto ordered = orderByLayout(*filled.value, "five");
    CHECK(ordered && ordered.value->graph.connections == filled.value->graph.connections);
    // Two modules on one path reorder among themselves: (5(2x))^2 against 5(2x)^2.
    NodeSpec square = node("sq", "gain"); square.typeId = "test.square"; square.layoutSlot = 22;
    const auto two = insertNodeOnEdge(*filled.value, square, {"five", "out", "merge", "b"});
    CHECK(two && render(*two.value, {1}) == std::vector<float>({3 * (4 + 100)}));
    auto moved = *two.value;
    for (auto &n : moved.graph.nodes) if (n.instanceId == "sq") n.layoutSlot = 17;
    const auto swapped = orderByLayout(moved, "sq");
    CHECK(swapped && render(*swapped.value, {1}) == std::vector<float>({3 * (4 + 20)}));
    // A second fork nests inside the first path.
    const auto nested = addParallelPath(p, "s");
    CHECK(nested && at(*nested.value, "split2").typeId == "utility.split");
    CHECK(render(*nested.value, {1}) == std::vector<float>({3 * (4 + 2 + 2)}));
    // Collapsing: allowed while one path is direct, from any handle.
    for (const auto *handle : {"s", "split", "merge"}) {
        const auto collapsed = removeParallelPath(p, handle);
        CHECK(collapsed && collapsed.value->graph.connections.size() == base.graph.connections.size());
        CHECK(render(*collapsed.value, {1, .5f}) == std::vector<float>({12, 3}));
        CHECK(collapsed.value->graph.nodes.size() == base.graph.nodes.size());
    }
    // The emptied main path gives way to the other one: 3 * 5(2x).
    const auto emptied = removeNodeBridging(*filled.value, "s");
    CHECK(emptied && render(*emptied.value, {1}) == std::vector<float>({3 * (2 + 10)}));
    const auto keptOther = removeParallelPath(*emptied.value, "five");
    CHECK(keptOther && render(*keptOther.value, {1}) == std::vector<float>({30}));
    CHECK(signalOrder(keptOther.value->graph) == std::vector<std::string>({"g", "five", "d"}));
    // Nothing is discarded implicitly, and there must be a fork to remove.
    rejectedUnchanged(removeParallelPath(*filled.value, "s"), *filled.value, *filled.value);
    rejectedUnchanged(removeParallelPath(base, "s"), base, base);
    rejectedUnchanged(addParallelPath(base, "i"), base, base);
    rejectedUnchanged(addParallelPath(base, "missing"), base, base);
}

// chain(): in -> g(x2) -> s(x^2) -> d(x3) -> out.
BESSEL_TEST(graph_edit_move_to_edge_changes_path_and_keeps_the_module, "graph_edit") {
    const auto forked = addParallelPath(normalizeLayout(chain()), "s");
    CHECK(forked);
    const auto &p = *forked.value;
    CHECK(render(p, {1}) == std::vector<float>({3 * (4 + 2)}));
    // d from behind the join onto the empty second path: (2x)^2 + 3(2x).
    const auto moved = moveNodeToEdge(p, "d", {"split", "b", "merge", "b"}, 20);
    CHECK(moved && render(*moved.value, {1, .5f}) == std::vector<float>({4 + 6, 1 + 3}));
    const auto &m = *moved.value;
    CHECK(at(m, "d").layoutSlot == 20 && at(m, "d").gain == 3);
    CHECK(m.controls.baseValues == p.controls.baseValues && m.controls.hostSlots.size() == p.controls.hostSlots.size());
    CHECK(m.assets == p.assets && m.graph.nodes.size() == p.graph.nodes.size());
    CHECK(m.graph.connections.size() == p.graph.connections.size());
    // And back out in front of the fork: ((3 * 2x)^2 + 3 * 2x) ... d before g: 2(3x), then squared plus dry.
    const auto back = moveNodeToEdge(m, "d", {"i", "out", "g", "in"}, 21);
    CHECK(back && render(*back.value, {1}) == std::vector<float>({36 + 6}));
    // Within one serial chain it is a reorder: s to the front gives 3 * 2 * x^2.
    const auto serial = normalizeLayout(chain());
    const auto reordered = moveNodeToEdge(serial, "s", {"i", "out", "g", "in"}, 22);
    CHECK(reordered && render(*reordered.value, {1, .5f}) == std::vector<float>({6, 1.5f}));
    // Refused: its own connections, junctions and endpoints, unknown
    // connections, an occupied cell.
    rejectedUnchanged(moveNodeToEdge(p, "s", {"split", "a", "s", "in"}, 20), p, p);
    rejectedUnchanged(moveNodeToEdge(p, "split", {"d", "out", "o", "in"}, 20), p, p);
    rejectedUnchanged(moveNodeToEdge(p, "i", {"d", "out", "o", "in"}, 20), p, p);
    rejectedUnchanged(moveNodeToEdge(p, "d", {"g", "out", "s", "in"}, 20), p, p);
    rejectedUnchanged(moveNodeToEdge(p, "d", {"split", "b", "merge", "b"}, at(p, "g").layoutSlot), p, p);
    rejectedUnchanged(moveNodeToEdge(p, "missing", {"split", "b", "merge", "b"}, 20), p, p);
}

// FM9-style grid cables: left to right, along the source's row through empty
// cells, stepping rows just before the destination; cells take and give
// several cables. Reference outputs follow from the wiring, not the code.
BESSEL_TEST(graph_edit_grid_cables_follow_the_fm9_rules, "graph_edit") {
    const auto at = [](RigPreset &p, std::string id, std::int32_t slot, float gain = 1) {
        auto n = node(std::move(id), "gain"); n.layoutSlot = slot; n.gain = gain;
        p.graph.nodes.push_back(n);
    };
    // A plain chain on row A (the legacy layout puts it in columns 2, 4, 6).
    CHECK(!gridCableProblem(chain().graph));
    // Two parallel paths (a dual amp): a feeds b on row A and b2 on row B; c
    // takes both. a x2, b x3, b2 x-1: c gets 2*3 - 2 = 4 times the input.
    RigPreset dual;
    dual.graph = identity();
    at(dual, "a", 0, 2); at(dual, "b", 1, 3); at(dual, "b2", 9, -1); at(dual, "c", 2);
    dual.graph.connections = {wire("i", "a"), wire("a", "b"), wire("a", "b2"), wire("b", "c"), wire("b2", "c"),
                              wire("c", "o")};
    CHECK(!gridCableProblem(dual.graph));
    checkSignal(render(dual, {1, -0.5f, 0.25f}), {4, -2, 1});
    // A dry path around a module lands on a shunt on the next row; straight
    // along row A it would cross the module.
    RigPreset dry;
    dry.graph = identity();
    at(dry, "a", 0); at(dry, "d", 1, 3); at(dry, "r", 2);
    auto shunt = node("s", "shunt"); shunt.layoutSlot = 9; dry.graph.nodes.push_back(shunt);
    dry.graph.connections = {wire("i", "a"), wire("a", "d"), wire("d", "r"), wire("a", "s"), wire("s", "r"),
                             wire("r", "o")};
    CHECK(!gridCableProblem(dry.graph));
    checkSignal(render(dry, {1, 0.5f}), {4, 2}); // 3x wet + 1x dry.
    auto across = dry;
    std::erase_if(across.graph.connections, [](const Connection &c) { return c.sourceId == "s" || c.destinationId == "s"; });
    across.graph.connections.push_back(wire("a", "r"));
    auto problem = gridCableProblem(across.graph);
    CHECK(problem && problem->cable == wire("a", "r") && problem->reason.find("empty cells") != std::string::npos);
    // Right to left along one row is refused (d -> r, back to another row, is allowed; s -> r
    // runs back along row B).
    auto backwards = dry;
    for (auto &n : backwards.graph.nodes) if (n.instanceId == "r") n.layoutSlot = 8; // Row B, column 1: left of d.
    problem = gridCableProblem(backwards.graph);
    CHECK(problem && problem->cable.destinationId == "r" && problem->cable.sourceId == "s" &&
          problem->reason.find("On one row") != std::string::npos);
    // One source's cables may share the empty cells they leave by; two
    // sources may not.
    RigPreset fan;
    fan.graph = identity();
    at(fan, "a", 0); at(fan, "b", 3); at(fan, "c", 10);
    fan.graph.connections = {wire("i", "a"), wire("a", "b"), wire("a", "c"), wire("b", "o"), wire("c", "o")};
    CHECK(!gridCableProblem(fan.graph));
    checkSignal(render(fan, {1}), {2});
    RigPreset shared;
    shared.graph = identity();
    auto trim = node("g", "gain"); trim.layoutSlot = offGridSlot; shared.graph.nodes.push_back(trim);
    at(shared, "x", 3); at(shared, "y", 2);
    shared.graph.connections = {wire("i", "g"), wire("g", "y"), wire("i", "x"), wire("y", "o"), wire("x", "o")};
    problem = gridCableProblem(shared.graph);
    CHECK(problem && problem->reason.find("same empty cell") != std::string::npos);
    // Leaving the grid, a cable crosses only empty cells after its source.
    auto blocked = dual;
    blocked.graph.connections.push_back(wire("a", "o"));
    problem = gridCableProblem(blocked.graph);
    CHECK(problem && problem->cable == wire("a", "o"));
    // An older Split / Merge parallel path is reported, not judged.
    RigPreset legacy;
    legacy.graph = identity();
    legacy.graph.nodes.push_back(node("sp", "split"));
    legacy.graph.nodes.push_back(node("mg", "merge"));
    legacy.graph.connections = {wire("i", "sp"), wire("sp", "mg", "a", "a"), wire("sp", "mg", "b", "b"), wire("mg", "o")};
    problem = gridCableProblem(legacy.graph);
    CHECK(problem && problem->reason.find("Split / Merge") != std::string::npos);
    // A cable from the input straight to the output runs along row A: only
    // while row A is empty.
    RigPreset bypass = dual;
    bypass.graph.connections.push_back(wire("i", "o"));
    problem = gridCableProblem(bypass.graph);
    CHECK(problem && problem->cable == wire("i", "o") && problem->reason.find("its IN's row") != std::string::npos);
    CHECK(!gridCableProblem(identity()));
    // A rig with a shunt is saved and opened like any other.
    auto encoded = encodePreset(dry);
    CHECK(encoded);
    auto decoded = decodePreset(*encoded.value);
    CHECK(decoded && decoded.value->graph == dry.graph);
    // Taking a module out where its neighbours already have a parallel cable
    // is refused instead of listing that cable twice.
    RigPreset parallel;
    parallel.graph = identity();
    at(parallel, "a", 0); at(parallel, "x", 1); at(parallel, "b", 2); auto s2 = node("s2", "shunt");
    s2.layoutSlot = 9; parallel.graph.nodes.push_back(s2);
    parallel.graph.connections = {wire("i", "a"), wire("a", "x"), wire("x", "b"), wire("a", "s2"), wire("s2", "b"),
                                  wire("b", "o")};
    CHECK(!gridCableProblem(parallel.graph));
    auto direct = parallel;
    std::erase_if(direct.graph.connections, [](const Connection &c) { return c.sourceId == "s2" || c.destinationId == "s2"; });
    direct.graph.connections.push_back(wire("a", "b"));
    rejectedUnchanged(removeNodeBridging(direct, "x"), direct, direct);
    rejectedUnchanged(moveNodeToEdge(direct, "x", wire("b", "o"), 6), direct, direct);
}

// Twelve columns: the cell numbers saved with the 8-column grid keep their
// row and column; the four new columns are numbered from 32.
BESSEL_TEST(graph_edit_twelve_columns_keep_saved_cells, "graph_edit") {
    CHECK(gridColumns == 12 && gridRows == 4 && gridSlots == 48);
    std::set<std::int32_t> seen;
    for (std::int32_t row = 0; row < gridRows; ++row)
        for (std::int32_t column = 0; column < gridColumns; ++column) {
            const auto slot = gridSlot(row, column);
            CHECK(slot >= 0 && slot < gridSlots && seen.insert(slot).second);
            CHECK(gridRow(slot) == row && gridColumn(slot) == column);
            if (column < 8) CHECK(slot == row * 8 + column); // As saved before.
        }
    CHECK(gridSlot(0, 8) == 32 && gridSlot(3, 11) == 47);
    // A saved layout: row B, column 2 (cell 9) and row D, column 8 (cell 31).
    auto p = chain();
    for (auto &n : p.graph.nodes) {
        if (n.instanceId == "g") n.layoutSlot = 9;
        if (n.instanceId == "s") n.layoutSlot = 31;
        if (n.instanceId == "d") n.layoutSlot = gridSlot(0, 11);
    }
    auto layout = resolveLayout(p.graph);
    CHECK(gridRow(layout["g"]) == 1 && gridColumn(layout["g"]) == 1);
    CHECK(gridRow(layout["s"]) == 3 && gridColumn(layout["s"]) == 7);
    CHECK(layout["d"] == 35);
    // A module can be moved to a new column, and a twelve-module chain fits on
    // one row in signal order.
    CHECK(placeNode(p, "g", gridSlot(2, 10)));
    RigPreset long12;
    long12.graph = identity();
    long12.graph.connections.clear();
    std::string previous = "i";
    for (int k = 0; k < 12; ++k) {
        const auto id = "m" + std::to_string(k);
        long12.graph.nodes.push_back(node(id, "gain"));
        long12.graph.connections.push_back(wire(previous, id));
        previous = id;
    }
    long12.graph.connections.push_back(wire(previous, "o"));
    layout = resolveLayout(long12.graph);
    for (int k = 0; k < 12; ++k) CHECK(layout["m" + std::to_string(k)] == gridSlot(0, k));
    CHECK(!gridCableProblem(long12.graph));
}

// Step 2: drawing and removing cables. A rig as the editor holds it: IN ->
// input trim g -> modules on the grid -> output trim -> OUT.
BESSEL_TEST(graph_edit_cables_are_drawn_and_removed_by_the_rules, "graph_edit") {
    RigPreset p;
    p.graph = identity();
    p.graph.connections.clear();
    const auto add = [&](std::string id, std::int32_t slot, float gain = 1) {
        auto n = node(std::move(id), "gain"); n.layoutSlot = slot; n.gain = gain;
        p.graph.nodes.push_back(n);
    };
    add("g", offGridSlot); add("level", offGridSlot); add("a", 0, 2); add("c", 2);
    p.graph.connections = {wire("i", "g"), wire("g", "a"), wire("a", "c"), wire("c", "level"), wire("level", "o")};
    p.controls.baseValues = {{{"a", "gain"}, 2}};
    CHECK(!gridCableProblem(p.graph));
    checkSignal(render(p, {1}), {2});
    // A second path from a: onto a new shunt in row B, column 2, then into c.
    // c takes both: 2 + 2 = 4 times the input.
    auto drawn = connectCable(p, "a", "", gridSlot(1, 1));
    CHECK(drawn);
    const auto shunt = drawn.value->graph.nodes.back();
    CHECK(shunt.typeId == "utility.shunt" && shunt.layoutSlot == gridSlot(1, 1) && shunt.instanceId == "shunt");
    drawn = connectCable(*drawn.value, "shunt", "c");
    CHECK(drawn);
    checkSignal(render(*drawn.value, {1, 0.5f}), {4, 2});
    // The shunt also feeds the OUT marker, taken as the output trim, through
    // shunts in the empty cells of row B: 4 + 2 = 6.
    auto toOut = connectCable(*drawn.value, "shunt", "o");
    CHECK(toOut && cableDrawn(*toOut.value, "shunt", "level") &&
          !cableDrawn(*drawn.value, "shunt", "level"));
    checkSignal(render(*toOut.value, {1}), {6});
    // From the IN marker (taken as the input trim) into a new shunt on row C.
    auto fromIn = connectCable(*drawn.value, "i", "", gridSlot(2, 0));
    CHECK(fromIn && std::count(fromIn.value->graph.connections.begin(), fromIn.value->graph.connections.end(),
                               wire("g", "shunt2")) == 1);
    // Refused, nothing changed: the same cable twice, right to left, and into
    // a taken cell.
    const auto refused = [](const CodecResult<RigPreset> &result, const RigPreset &before) {
        CHECK(!result && !result.diagnostics.empty());
        (void)before;
    };
    refused(connectCable(*drawn.value, "a", "c"), *drawn.value);
    refused(connectCable(*drawn.value, "c", "a"), *drawn.value);
    refused(connectCable(*drawn.value, "c", "", gridSlot(0, 0)), *drawn.value);
    // With a module in the way on row A, the run of shunts takes row B.
    auto around = connectCable(p, "g", "c");
    CHECK(around && cableDrawn(*around.value, "g", "c"));
    for (const auto column : {0, 1})
        CHECK(std::any_of(around.value->graph.nodes.begin(), around.value->graph.nodes.end(), [&](const NodeSpec &n) {
            return n.typeId == "utility.shunt" && n.layoutSlot == gridSlot(1, column);
        }));
    checkSignal(render(*around.value, {1}), {3}); // 2 through a, 1 around it.
    auto straight = connectCable(p, "i", "o"); // Twelve shunts along row B.
    CHECK(straight && std::count_if(straight.value->graph.nodes.begin(), straight.value->graph.nodes.end(),
                                    [](const NodeSpec &n) { return n.typeId == "utility.shunt"; }) == gridColumns);
    // The same gesture again removes the whole run.
    auto back = drawCable(*straight.value, "i", "o");
    CHECK(back && back.value->graph.nodes.size() == p.graph.nodes.size() &&
          back.value->graph.connections.size() == p.graph.connections.size());
    // Removing the cable into the shunt keeps it while it still feeds c;
    // removing that one too takes the shunt away.
    auto cut = disconnectCable(*drawn.value, "a", "shunt");
    CHECK(cut && std::any_of(cut.value->graph.nodes.begin(), cut.value->graph.nodes.end(),
                             [](const NodeSpec &n) { return n.instanceId == "shunt"; }));
    cut = disconnectCable(*cut.value, "shunt", "c");
    CHECK(cut && std::none_of(cut.value->graph.nodes.begin(), cut.value->graph.nodes.end(),
                              [](const NodeSpec &n) { return n.instanceId == "shunt"; }));
    CHECK(cut.value->graph.connections == p.graph.connections);
    CHECK(!disconnectCable(p, "a", "shunt"));
    // Removing a with both its cables leaves a shunt in its cell; both paths
    // carry on unchanged: 1 + 1 = 2 times the input. Its control goes.
    auto removed = removeKeepingCables(*drawn.value, "a");
    CHECK(removed && !gridCableProblem(removed.value->graph));
    CHECK(std::none_of(removed.value->graph.nodes.begin(), removed.value->graph.nodes.end(),
                       [](const NodeSpec &n) { return n.instanceId == "a"; }));
    CHECK(removed.value->controls.baseValues.empty());
    checkSignal(render(*removed.value, {1}), {2});
    // Removing a shunt takes its cables: only the row-A path is left.
    removed = removeKeepingCables(*drawn.value, "shunt");
    CHECK(removed && removed.value->graph.connections == p.graph.connections);
    // An older Split / Merge layout is refused with a reason.
    RigPreset legacy;
    legacy.graph = identity();
    legacy.graph.nodes.push_back(node("sp", "split"));
    legacy.graph.nodes.push_back(node("mg", "merge"));
    legacy.graph.connections = {wire("i", "sp"), wire("sp", "mg", "a", "a"), wire("sp", "mg", "b", "b"), wire("mg", "o")};
    auto old = connectCable(legacy, "sp", "", 0);
    CHECK(!old && old.diagnostics.front().message.find("layout") != std::string::npos);
}

// A fresh rig (IN -> input trim -> OUT, no output trim yet): a cable from the
// IN marker starts at the input trim, one to the OUT marker ends at the output
// (or at the mono -> stereo adaptor in front of it), never at the input trim.
BESSEL_TEST(graph_edit_cables_from_in_and_to_out_on_a_fresh_rig, "graph_edit") {
    RigPreset p;
    p.graph = identity();
    auto trim = node("g", "gain"); trim.layoutSlot = offGridSlot;
    p.graph.nodes.push_back(trim);
    p.graph.connections = {wire("i", "g"), wire("g", "o")};
    // On row B: the straight IN -> OUT cable keeps row A.
    auto drawn = connectCable(p, "i", "", gridSlot(1, 1));
    CHECK(drawn);
    const auto has = [](const RigPreset &r, const Connection &c) {
        return std::count(r.graph.connections.begin(), r.graph.connections.end(), c) == 1;
    };
    CHECK(cableDrawn(*drawn.value, "g", "shunt")); // Through a shunt in column 1.
    drawn = connectCable(*drawn.value, "shunt", "o");
    CHECK(drawn && cableDrawn(*drawn.value, "shunt", "o"));
    checkSignal(render(*drawn.value, {1}), {2}); // Straight through and through the shunt.
    // Anything placed on row A now blocks the straight cable.
    auto onA = connectCable(*drawn.value, "i", "", gridSlot(0, 3));
    CHECK(!onA && onA.diagnostics.front().message.find("its IN's row") != std::string::npos);
    // With the adaptor in front of the output, the cable ends at the adaptor.
    auto adapted = adaptMainBus(p, 1, 2);
    CHECK(adapted);
    drawn = connectCable(*adapted.value, "g", "", gridSlot(1, 1));
    CHECK(drawn);
    drawn = connectCable(*drawn.value, "shunt", "o");
    CHECK(drawn && cableDrawn(*drawn.value, "shunt", "convert"));
}

// Review cases for runs of shunts: a broken run is closed without listing a
// cable twice; a shunt fed by two sources belongs to neither one's cable, so
// the gesture never cuts the other path; a shunt with outputs but no input
// is not joined (that would feed its paths too); a module with no cable is
// removed without leaving a shunt.
BESSEL_TEST(graph_edit_shunt_runs_keep_other_paths, "graph_edit") {
    RigPreset p;
    p.graph = identity();
    p.graph.connections.clear();
    auto trim = node("g", "gain"); trim.layoutSlot = offGridSlot;
    p.graph.nodes.push_back(trim);
    p.graph.connections = {wire("i", "g")};
    auto run = connectCable(p, "i", "o");
    CHECK(run);
    std::string middle;
    for (const auto &n : run.value->graph.nodes)
        if (n.typeId == "utility.shunt" && n.layoutSlot == gridSlot(0, 5)) middle = n.instanceId;
    auto broken = removeKeepingCables(*run.value, middle);
    CHECK(broken && !cableDrawn(*broken.value, "i", "o"));
    auto closed = connectCable(*broken.value, "i", "o");
    CHECK(closed && cableDrawn(*closed.value, "i", "o"));
    checkSignal(render(*closed.value, {1}), {1});

    RigPreset m;
    m.graph = identity();
    m.graph.connections.clear();
    const auto add = [&](std::string id, std::int32_t slot, float gain, const char *type = "gain") {
        auto n = node(std::move(id), type); n.layoutSlot = slot; n.gain = gain;
        m.graph.nodes.push_back(n);
    };
    add("a", gridSlot(0, 0), 2); add("b", gridSlot(1, 0), 3); add("c", gridSlot(0, 2), 1);
    m.graph.nodes.push_back([] { NodeSpec s{"s", "utility.shunt", 1}; s.layoutSlot = gridSlot(0, 1); return s; }());
    m.graph.connections = {wire("i", "a"), wire("i", "b"), wire("a", "s"), wire("b", "s"), wire("s", "c"), wire("c", "o")};
    m.controls.baseValues = {{{"a", "gain"}, 2}, {{"b", "gain"}, 3}};
    CHECK(!gridCableProblem(m.graph));
    checkSignal(render(m, {1}), {5});
    CHECK(!cableDrawn(m, "a", "c"));
    auto drawn = drawCable(m, "a", "c"); // A second cable, around s: b's path stays.
    CHECK(drawn && std::count(drawn.value->graph.connections.begin(), drawn.value->graph.connections.end(),
                              wire("b", "s")) == 1);

    RigPreset q = m;
    std::erase(q.graph.connections, wire("a", "s"));
    std::erase(q.graph.connections, wire("b", "s"));
    add("d", gridSlot(1, 2), 1);
    q.graph.nodes.push_back(m.graph.nodes.back());
    auto joined = connectCable(q, "a", "d");
    CHECK(joined && std::count(joined.value->graph.connections.begin(), joined.value->graph.connections.end(),
                               wire("a", "s")) == 0);

    NodeSpec loose = node("e", "gain");
    loose.layoutSlot = gridSlot(3, 6);
    auto placed = placeUnconnected(m, loose);
    CHECK(placed && usesDrawnCables(placed.value->graph));
    auto gone = removeKeepingCables(*placed.value, "e");
    CHECK(gone && gone.value->graph.nodes.size() == m.graph.nodes.size());
}

// Extra interface pairs: each IN / OUT marker stands beside its own grid row,
// and every output endpoint gets its own bus adaptor.
BESSEL_TEST(graph_edit_extra_interfaces_use_their_rows, "graph_edit") {
    RigPreset p;
    NodeSpec in2{"in2", "utility.input", 1}, out2{"out2", "utility.output", 1};
    in2.interfaceChannel = 2;
    out2.interfaceChannel = 2;
    NodeSpec t2{"t2", "utility.gain", 1}, u2{"u2", "utility.gain", 1};
    t2.layoutSlot = u2.layoutSlot = offGridSlot;
    p.graph.nodes = {{"in", "utility.input", 1}, {"out", "utility.output", 1}, in2, t2, u2, out2};
    p.graph.connections = {{"in", "out", "out", "in"}, {"in2", "out", "t2", "in"}, {"u2", "out", "out2", "in"}};
    CHECK(markerRow(p.graph, "in2") == 1 && markerRow(p.graph, "t2") == 1 && markerRow(p.graph, "u2") == 1);
    CHECK(markerRow(p.graph, "in") == 0 && markerRow(p.graph, "nothing") == 0);
    CHECK(interfaceEndpointId(true, 0) == "in" && interfaceEndpointId(false, 3) == "out4");
    CHECK(interfaceAdaptorId(0) == "convert" && interfaceAdaptorId(1) == "convert2");
    // IN2 straight to OUT2 runs along row B: shunts there, row A untouched.
    const auto drawn = connectCable(p, "t2", "u2");
    CHECK(drawn);
    std::size_t rowB = 0;
    for (const auto &n : drawn.value->graph.nodes)
        if (n.typeId == "utility.shunt") {
            CHECK(gridRow(n.layoutSlot) == 1);
            ++rowB;
        }
    CHECK(rowB == static_cast<std::size_t>(gridColumns));
    // With a module in the way on row B, the cable takes the next free row.
    auto blocked = p;
    NodeSpec m{"m", "utility.gain", 1};
    m.layoutSlot = gridSlot(1, 4);
    blocked.graph.nodes.push_back(m);
    const auto around = connectCable(blocked, "t2", "u2");
    CHECK(around);
    for (const auto &n : around.value->graph.nodes)
        if (n.typeId == "utility.shunt") CHECK(gridRow(n.layoutSlot) == 0);
    // Mono in, stereo out: one adaptor per output endpoint; back again removes both.
    const auto wide = adaptMainBus(p, 1, 2);
    CHECK(wide);
    std::set<std::string> adaptors;
    for (const auto &n : wide.value->graph.nodes)
        if (n.typeId == "utility.mono_to_stereo") {
            CHECK(isInfrastructureNode(n));
            adaptors.insert(n.instanceId);
        }
    CHECK((adaptors == std::set<std::string>{"convert", "convert2"}));
    for (const auto &n : wide.value->graph.nodes)
        if (n.typeId == "utility.output") CHECK(n.channels == 2);
    const auto narrow = adaptMainBus(*wide.value, 1, 1);
    CHECK(narrow);
    for (const auto &n : narrow.value->graph.nodes) CHECK(n.typeId != "utility.mono_to_stereo");
    CHECK(narrow.value->graph.connections.size() == p.graph.connections.size());
}

// Step 9: a module with several ports is placed without cables and wired port by port. A
// crossover's two outputs each take their own cable: low into a (x2), high into c (x1); both
// reach the output, where they are summed. The same output twice is refused, another port is
// not; a port the module does not have is refused; removing one port's cable leaves the
// other. Removed, the crossover becomes a shunt keeping Low's cable (what its bypass passes).
// It cannot swap places with a single-path module.
BESSEL_TEST(graph_edit_cables_to_a_module_with_several_ports, "graph_edit") {
    RigPreset p;
    p.graph = identity();
    p.graph.connections.clear();
    const auto add = [&](std::string id, std::string type, std::int32_t slot, float gain = 1) {
        auto n = node(std::move(id), "gain"); n.typeId = std::move(type); n.layoutSlot = slot; n.gain = gain;
        p.graph.nodes.push_back(n);
    };
    add("g", "utility.gain", offGridSlot); add("level", "utility.gain", offGridSlot);
    add("a", "utility.gain", gridSlot(0, 2), 2); add("c", "utility.gain", gridSlot(1, 2));
    p.graph.connections = {wire("i", "g"), wire("level", "o")};
    NodeSpec x{"x", "routing.crossover", 1};
    x.layoutSlot = gridSlot(0, 0);
    auto placed = placeUnconnected(p, x);
    CHECK(placed);
    auto r = connectCable(*placed.value, "g", "x");
    CHECK(r);
    r = connectCable(*r.value, "x", "a", -1, "low");
    CHECK(r);
    r = connectCable(*r.value, "x", "c", -1, "high");
    CHECK(r);
    for (const auto *end : {"a", "c"}) { r = connectCable(*r.value, end, "o"); CHECK(r); }
    CHECK(cableDrawn(*r.value, "x", "a", "low") && !cableDrawn(*r.value, "x", "a", "high"));
    CHECK(cableDrawn(*r.value, "x", "c", "high"));
    CHECK(std::any_of(r.value->graph.connections.begin(), r.value->graph.connections.end(), [](const Connection &c) {
        return c.sourceId == "x" && c.sourcePort == "high";
    }));
    // A low tone goes the low way (x2), a high one the high way (x1).
    std::vector<float> low(48000), high(48000);
    for (std::size_t n = 0; n < low.size(); ++n) {
        low[n] = .1f * static_cast<float>(std::sin(2 * 3.14159265 * 30 * double(n) / 48000));
        high[n] = .1f * static_cast<float>(std::sin(2 * 3.14159265 * 5000 * double(n) / 48000));
    }
    const auto peak = [](const std::vector<float> &y) {
        float m = 0;
        for (std::size_t n = y.size() / 2; n < y.size(); ++n) m = std::max(m, std::abs(y[n]));
        return m;
    };
    CHECK(std::abs(peak(render(*r.value, low)) - .2f) < .01f);
    CHECK(std::abs(peak(render(*r.value, high)) - .1f) < .005f);
    // Refused, unchanged: low into a again; a port the crossover does not have.
    rejectedUnchanged(connectCable(*r.value, "x", "a", -1, "low"), *r.value, *r.value);
    rejectedUnchanged(connectCable(*r.value, "x", "c", -1, "middle"), *r.value, *r.value);
    // high into a too is another cable.
    auto both = connectCable(*r.value, "x", "a", -1, "high");
    CHECK(both && cableDrawn(*both.value, "x", "a", "low") && cableDrawn(*both.value, "x", "a", "high"));
    auto cut = disconnectCable(*both.value, "x", "a", "high");
    CHECK(cut && cableDrawn(*cut.value, "x", "a", "low") && !cableDrawn(*cut.value, "x", "a", "high"));
    // Removed: a shunt in its cell feeds a and c with the whole input.
    auto removed = removeKeepingCables(*r.value, "x");
    CHECK(removed);
    CHECK(std::none_of(removed.value->graph.nodes.begin(), removed.value->graph.nodes.end(),
                       [](const NodeSpec &n) { return n.instanceId == "x"; }));
    // Only Low's cable is kept (the crossover's bypass passes the input there): a at x2.
    CHECK(std::abs(peak(render(*removed.value, low)) - .2f) < .01f);
    CHECK(std::abs(peak(render(*removed.value, high)) - .2f) < .01f);
    CHECK(!swapNodes(*r.value, "x", "a"));
    // Only High cabled: removed, the shunt carries the input on High's cable (not silence).
    auto highOnly = disconnectCable(*r.value, "x", "a", "low");
    CHECK(highOnly);
    auto keptHigh = removeKeepingCables(*highOnly.value, "x");
    CHECK(keptHigh);
    CHECK(std::abs(peak(render(*keptHigh.value, low)) - .1f) < .005f); // Through c (x1).
    // Low and High may not run through the same empty cells (two signals): direct cables from
    // a crossover in row A to modules four columns on both cross row A's empty cells.
    RigPreset crossing = p;
    NodeSpec xa{"x", "routing.crossover", 1};
    xa.layoutSlot = gridSlot(0, 0);
    crossing.graph.nodes.push_back(xa);
    for (auto &n : crossing.graph.nodes) {
        if (n.instanceId == "a") n.layoutSlot = gridSlot(0, 4);
        if (n.instanceId == "c") n.layoutSlot = gridSlot(2, 4);
    }
    crossing.graph.connections = {wire("i", "g"), wire("level", "o"), {"g", "out", "x", "in", PortKind::audio},
                                  {"x", "low", "a", "in", PortKind::audio}, {"x", "high", "c", "in", PortKind::audio},
                                  wire("a", "level"), wire("c", "level")};
    const auto problem = gridCableProblem(crossing.graph);
    CHECK(problem && problem->reason.find("same empty cell") != std::string::npos);
    // Low alone along that row is fine.
    std::erase_if(crossing.graph.connections, [](const Connection &c) { return c.sourcePort == "high"; });
    CHECK(!gridCableProblem(crossing.graph));
}

// Removing a multiplexer keeps its first cabled input (its bypass: A), not the sum of all; a
// mixer's inputs are all kept, and two cables from one source to two of its inputs fold to one
// (the engine refuses the same cable twice): the rig still loads.
BESSEL_TEST(graph_edit_removing_multi_input_modules, "graph_edit") {
    RigPreset p;
    p.graph = identity();
    const auto add = [&](std::string id, std::string type, std::int32_t slot, float gain = 1) {
        auto n = node(std::move(id), "gain"); n.typeId = std::move(type); n.layoutSlot = slot; n.gain = gain;
        p.graph.nodes.push_back(n);
    };
    add("g", "utility.gain", offGridSlot); add("level", "utility.gain", offGridSlot);
    add("a", "utility.gain", gridSlot(0, 0), 2); add("c", "utility.gain", gridSlot(1, 0));
    NodeSpec m{"m", "routing.multiplexer", 1};
    m.layoutSlot = gridSlot(0, 1);
    p.graph.nodes.push_back(m);
    p.graph.connections = {wire("i", "g"), wire("g", "a"), wire("g", "c"), {"a", "out", "m", "a", PortKind::audio},
                           {"c", "out", "m", "b", PortKind::audio}, wire("m", "level"), wire("level", "o")};
    CHECK(!gridCableProblem(p.graph));
    std::vector<float> one(64, .1f);
    const auto last = [](const std::vector<float> &y) { return y.back(); };
    CHECK(std::abs(last(render(p, one)) - .2f) < 1e-5f); // A selected: a (x2).
    auto removed = removeKeepingCables(p, "m");
    CHECK(removed);
    CHECK(std::abs(last(render(*removed.value, one)) - .2f) < 1e-5f); // Still a alone.
    auto mixer = p;
    for (auto &n : mixer.graph.nodes) if (n.instanceId == "m") n.typeId = "routing.mixer";
    CHECK(std::abs(last(render(mixer, one)) - .3f) < 1e-5f);
    auto unmixed = removeKeepingCables(mixer, "m");
    CHECK(unmixed);
    CHECK(std::abs(last(render(*unmixed.value, one)) - .3f) < 1e-5f); // Its bypass: the sum.
    auto twice = mixer;
    for (auto &c : twice.graph.connections) if (c.sourceId == "c" && c.destinationId == "m") c.sourceId = "a";
    std::erase_if(twice.graph.connections, [](const Connection &c) { return c.sourceId == "g" && c.destinationId == "c"; });
    auto folded = removeKeepingCables(twice, "m");
    CHECK(folded);
    CHECK(std::abs(last(render(*folded.value, one)) - .2f) < 1e-5f); // Loads: one a -> shunt cable.
}

// Split and merge anywhere on a wire: a branch may leave from a shunt in the
// middle of a run and join another run's shunt; neither takes a cell of its
// own. A module can then take a branch shunt's cell, and the gesture on the
// branch removes only the branch.
BESSEL_TEST(graph_edit_split_and_merge_mid_wire, "graph_edit") {
    RigPreset p;
    p.graph = identity();
    auto trim = node("g", "gain"); trim.layoutSlot = offGridSlot;
    p.graph.nodes.push_back(trim);
    p.graph.connections = {wire("i", "g")};
    auto run = connectCable(p, "i", "o"); // Shunts along row A.
    CHECK(run);
    const auto at = [](const RigPreset &r, std::int32_t slot) {
        for (const auto &n : r.graph.nodes) if (n.layoutSlot == slot) return n.instanceId;
        return std::string{};
    };
    const auto split = at(*run.value, gridSlot(0, 3)), merge = at(*run.value, gridSlot(0, 8));
    CHECK(!split.empty() && !merge.empty());
    auto branch = connectCable(*run.value, split, "", gridSlot(1, 4)); // Split mid-wire.
    CHECK(branch);
    const auto first = at(*branch.value, gridSlot(1, 4));
    auto joined = connectCable(*branch.value, first, merge); // Merge mid-wire.
    CHECK(joined && !gridCableProblem(joined.value->graph));
    checkSignal(render(*joined.value, {1}), {2}); // Both paths summed.
    // A module takes the branch shunt's cell and keeps its cables.
    auto placed = replaceKeepingCables(*joined.value, first, node("m", "gain"));
    CHECK(placed && !gridCableProblem(placed.value->graph));
    CHECK(cableDrawn(*placed.value, split, "m") && cableDrawn(*placed.value, "m", merge));
    // The gesture on the branch's start removes only the branch.
    auto cut = drawCable(*placed.value, split, "m");
    CHECK(cut);
    CHECK(!cableDrawn(*cut.value, split, "m"));
    // The main run still carries the signal (the merge shunt, fed twice, belongs to neither cable).
    CHECK(!gridCableProblem(cut.value->graph));
    checkSignal(render(*cut.value, {1}), {1});
}

// Each IN / OUT may be drawn beside any row: assigning a pair to a row swaps it with the
// pair drawn there. A cable that would then break the grid rules refuses the change. The
// rows are saved from preset schema 9; older presets read as each pair on its own row.
BESSEL_TEST(graph_edit_interface_rows_swap_and_persist, "graph_edit") {
    RigPreset p;
    p.graph = identity();
    auto trim = node("g", "gain"); trim.layoutSlot = offGridSlot;
    p.graph.nodes.push_back(trim);
    p.graph.connections = {wire("i", "g")};
    const auto own = std::array<std::uint8_t, 4>{0, 1, 2, 3};
    CHECK(interfaceRow(p.graph, true, 2) == 2 && interfacePairAt(p.graph, true, 3) == 3);
    auto moved = assignInterfaceRow(p, true, 2, 0); // IN1 beside row C; IN3 takes row A.
    CHECK(moved);
    CHECK(interfaceRow(moved.value->graph, true, 0) == 2 && interfaceRow(moved.value->graph, true, 2) == 0);
    CHECK(moved.value->graph.outputRows == own);
    CHECK(!assignInterfaceRow(p, true, 4, 0) && !assignInterfaceRow(p, false, 0, 4));
    // A straight IN -> OUT cable runs along its IN's row, which must stay empty: with a
    // module placed on row C, IN1 cannot move there.
    auto q = p;
    auto m = node("m", "gain"); m.layoutSlot = gridSlot(2, 4);
    q.graph.nodes.push_back(m);
    q.graph.connections = {wire("i", "g"), wire("g", "o"), wire("m", "o")}; // m puts OUT after the grid.
    CHECK(!gridCableProblem(q.graph));
    const auto refused = assignInterfaceRow(q, true, 2, 0);
    CHECK(!refused && refused.diagnostics.front().message.find("grid rules") != std::string::npos);
    CHECK(assignInterfaceRow(q, true, 1, 0)); // Row B is empty.
    // Saved from schema 9, read back; an older writer has no rows and reads as its own.
    auto bytes = encodePreset(*moved.value);
    CHECK(bytes);
    auto opened = decodePreset(*bytes.value);
    CHECK(opened && opened.value->graph.inputRows == moved.value->graph.inputRows);
    CHECK(!encodePresetAsSchema(*moved.value, 8));
    auto eight = encodePresetAsSchema(p, 8);
    CHECK(eight);
    auto old = decodePreset(*eight.value);
    CHECK(old && old.value->graph.inputRows == own && old.value->graph.outputRows == own);
    // A host project (DAW state) likewise: rows kept from 9, older ones read as their own.
    DawState d;
    d.committed = *moved.value;
    d.applied.generation = 1;
    d.applied.document = moved.value->controls;
    auto host = encodeDawState(d);
    CHECK(host);
    auto reopened = decodeDawState(*host.value);
    CHECK(reopened && reopened.value->committed.graph.inputRows == moved.value->graph.inputRows);
    d.committed = p;
    d.applied.document = p.controls;
    auto oldHost = encodeDawStateAsSchema(d, 8);
    CHECK(oldHost);
    auto oldOpened = decodeDawState(*oldHost.value);
    CHECK(oldOpened && oldOpened.value->committed.graph.inputRows == own);
    // Rows that are not one per row are refused.
    auto bad = p;
    bad.graph.inputRows = {0, 0, 2, 3};
    CHECK(!encodePreset(bad));
}

// Split and Merge points (11-28 screenshot): row A carries the main path, IN -> m0 -> m2 ->
// m3 -> m5 -> OUT; row B a second path, p0 -> p1. Row B's Split dragged to the point right
// after IN and its Merge to the point after m5 run row B in parallel; dragging a point
// moves it, its old cable and the shunts left carrying nothing go. Only neighbouring rows,
// only where a signal of that row runs, never into a loop.
BESSEL_TEST(graph_edit_split_and_merge_points_join_neighbouring_rows, "graph_edit") {
    RigPreset p;
    p.graph = identity();
    auto trim = node("g", "gain"); trim.layoutSlot = offGridSlot;
    p.graph.nodes.push_back(trim);
    const auto place = [&](std::string id, std::int32_t row, std::int32_t column, float gain) {
        auto m = node(id, "gain");
        m.layoutSlot = gridSlot(row, column);
        m.gain = gain;
        p.graph.nodes.push_back(m);
    };
    place("m0", 0, 0, 2.f); place("m2", 0, 2, 7.f); place("m3", 0, 3, 1.f); place("m5", 0, 5, 3.f);
    place("p0", 1, 0, 5.f); place("p1", 1, 2, 1.f);
    p.graph.connections = {wire("i", "g"), wire("g", "m0"), wire("m0", "m2"), wire("m2", "m3"),
                           wire("m3", "m5"), wire("m5", "o")};
    auto linked = connectCable(p, "p0", "p1");
    CHECK(linked);
    const auto at = [](const RigPreset &r, std::int32_t slot) {
        for (const auto &n : r.graph.nodes) if (n.layoutSlot == slot) return n.instanceId;
        return std::string{};
    };
    const auto pathOf = [](const RigPreset &r, std::int32_t row) {
        for (const auto &path : gridPaths(r.graph)) if (path.row == row) return path;
        return GridPath{};
    };
    const auto refused = [](const CodecResult<RigPreset> &r, std::string_view why) {
        return !r && !r.diagnostics.empty() && r.diagnostics.front().message.find(why) != std::string::npos;
    };
    // Row A has a point in every gap its cables run through; row B's first and last nodes
    // are on its own row.
    const auto main = pathOf(*linked.value, 0);
    CHECK(main.points.size() == static_cast<std::size_t>(gridColumns + 1));
    const auto second = pathOf(*linked.value, 1);
    CHECK(second.first == 0 && second.last == 2 && !second.split && !second.merge);
    CHECK((second.points == std::vector<std::int32_t>{1, 2}));
    // Split to the point right after IN: p0 takes the input signal.
    auto split = joinPath(*linked.value, 1, true, 0, 0);
    CHECK(split && pathOf(*split.value, 1).split == (PathJoint{0, 0}));
    checkSignal(render(*split.value, {1}), {42}); // 2 x 7 x 3; row B goes nowhere yet.
    // Merge to the point after m5 (gap 6): a new shunt at (A, 6) on m5's cable to OUT,
    // shunts along row B up to it.
    auto merged = joinPath(*split.value, 1, false, 0, 6);
    CHECK(merged && !gridCableProblem(merged.value->graph));
    CHECK(merged && pathOf(*merged.value, 1).merge == (PathJoint{0, 6}));
    CHECK(merged && !at(*merged.value, gridSlot(0, 6)).empty() && !at(*merged.value, gridSlot(1, 5)).empty());
    checkSignal(render(*merged.value, {1}), {47}); // 42 + 5.
    // Moved to the point between m2 and m3: straight into m3, row B's shunts after p1 go.
    auto moved = joinPath(*merged.value, 1, false, 0, 3);
    CHECK(moved && pathOf(*moved.value, 1).merge == (PathJoint{0, 3}));
    for (std::int32_t column = 3; column <= 5; ++column)
        CHECK(moved && at(*moved.value, gridSlot(1, column)).empty());
    checkSignal(render(*moved.value, {1}), {57}); // (2 x 7 + 5) x 3.
    // Moved back to the point between m0 and m2: one cable back in the lane, onto a new
    // shunt at (A, 1).
    auto back = joinPath(*moved.value, 1, false, 0, 1);
    CHECK(back && pathOf(*back.value, 1).merge == (PathJoint{0, 1}));
    checkSignal(render(*back.value, {1}), {147}); // (2 + 5) x 7 x 3.
    // The same point again, a row two away, a row with nothing on it, or a loop: refused.
    CHECK(refused(joinPath(*back.value, 1, false, 0, 1), "already there"));
    CHECK(refused(joinPath(*back.value, 1, true, 3, 0), "neighbouring"));
    CHECK(refused(joinPath(*back.value, 1, true, 2, 3), "Nothing runs"));
    CHECK(refused(joinPath(*back.value, 1, true, 0, 4), "back into itself"));
    // Back to its own row (no IN there): row B's Split is unconnected again.
    auto home = joinPath(*back.value, 1, true, 1, 0);
    CHECK(home && !pathOf(*home.value, 1).split);
    checkSignal(render(*home.value, {1}), {42});
}

// Review cases: moving one row's Split or Merge keeps the other rows' joins on the same node,
// and an empty main row (IN straight to OUT) has points a Split and Merge can take.
BESSEL_TEST(graph_edit_path_ends_keep_other_rows_joins, "graph_edit") {
    RigPreset p;
    p.graph = identity();
    auto trim = node("g", "gain"); trim.layoutSlot = offGridSlot;
    p.graph.nodes.push_back(trim);
    const auto place = [](RigPreset &r, std::string id, std::int32_t row, std::int32_t column, float gain) {
        auto m = node(id, "gain");
        m.layoutSlot = gridSlot(row, column);
        m.gain = gain;
        r.graph.nodes.push_back(m);
    };
    const auto direct = [](const RigPreset &r, std::string from, std::string to) {
        return std::any_of(r.graph.connections.begin(), r.graph.connections.end(),
                           [&](const Connection &c) { return c.sourceId == from && c.destinationId == to; });
    };
    const auto pathOf = [](const RigPreset &r, std::int32_t row) {
        for (const auto &path : gridPaths(r.graph)) if (path.row == row) return path;
        return GridPath{};
    };
    auto rig = p;
    place(rig, "a", 0, 1, 2.f); place(rig, "b", 0, 3, 1.f); place(rig, "q", 1, 4, 5.f);
    rig.graph.connections = {wire("i", "g"), wire("g", "a"), wire("a", "b"), wire("b", "o")};
    // Row B fed from after b, sent on into OUT: b now feeds OUT and row B.
    auto split = joinPath(rig, 1, true, 0, 4);
    CHECK(split && direct(*split.value, "b", "q"));
    auto merged = joinPath(*split.value, 1, false, 0, gridColumns);
    CHECK(merged && pathOf(*merged.value, 1).merge == (PathJoint{0, gridColumns}));
    // Row A's Merge (b's cable to OUT) moved onto row B: b -> q, row B's Split, stays.
    auto rowA = joinPath(*merged.value, 0, false, 1, 6);
    CHECK(rowA && direct(*rowA.value, "b", "q") && pathOf(*rowA.value, 0).merge == (PathJoint{1, 6}));
    CHECK(rowA && pathOf(*rowA.value, 1).split == (PathJoint{0, 4}));
    if (rowA) checkSignal(render(*rowA.value, {1}), {12}); // 2 x 5 + 2.
    // Row B's Split moved: row A's Merge into row B stays.
    auto rowB = rowA ? joinPath(*rowA.value, 1, true, 0, 2) : rowA;
    CHECK(rowB && pathOf(*rowB.value, 1).split == (PathJoint{0, 2}) && pathOf(*rowB.value, 0).merge == (PathJoint{1, 6}));
    // An empty main row: IN straight to OUT has a point in every gap.
    auto empty = p;
    place(empty, "x", 1, 3, 3.f);
    empty.graph.connections = {wire("i", "g"), wire("g", "o")};
    CHECK(pathOf(empty, 0).points.size() == static_cast<std::size_t>(gridColumns + 1));
    auto in = joinPath(empty, 1, true, 0, 0);
    CHECK(in && pathOf(*in.value, 1).split == (PathJoint{0, 0}));
    auto out = in ? joinPath(*in.value, 1, false, 0, gridColumns) : in;
    CHECK(out && pathOf(*out.value, 1).merge == (PathJoint{0, gridColumns}));
    if (out) checkSignal(render(*out.value, {1}), {4}); // 1 + 3.
    // With an output level too (IN -> input level -> output level -> OUT): the Split takes
    // the signal before the output level, never after it.
    auto levels = p;
    auto outLevel = node("lo", "gain"); outLevel.layoutSlot = offGridSlot; outLevel.gain = 7.f;
    levels.graph.nodes.push_back(outLevel);
    place(levels, "x", 1, 3, 3.f);
    levels.graph.connections = {wire("i", "g"), wire("g", "lo"), wire("lo", "o")};
    CHECK(!gridCableProblem(levels.graph));
    auto tapped = joinPath(levels, 1, true, 0, 0);
    CHECK(tapped && cableDrawn(*tapped.value, "g", "x") && !cableDrawn(*tapped.value, "lo", "x"));
    CHECK(tapped && pathOf(*tapped.value, 1).split == (PathJoint{0, 0}));
    auto joined = tapped ? joinPath(*tapped.value, 1, false, 0, gridColumns) : tapped;
    CHECK(joined && cableDrawn(*joined.value, "x", "lo"));
    if (joined) checkSignal(render(*joined.value, {1}), {28}); // (1 + 3) x 7.
}

// The 11-27 evening screenshots. A cable drawn from the first of several loose modules on
// a row to the last runs through them all (chained in series), not around them; with
// 1 -> 2 already drawn, the cable from 1 carries on from 2. And cables may run back to an
// earlier column when they change rows: six effects on row B in parallel with Amp and
// Cab, fed from Amp's input (Drive's output, column 2) into column 1 and joining Cab's
// output (Delay's input, column 5) from column 6. Back along one row, or into a loop,
// stays refused.
BESSEL_TEST(graph_edit_chains_loose_modules_and_runs_back_between_rows, "graph_edit") {
    RigPreset p;
    p.graph = identity();
    auto trim = node("g", "gain"); trim.layoutSlot = offGridSlot;
    p.graph.nodes.push_back(trim);
    const auto place = [&](std::string id, std::int32_t row, std::int32_t column, float gain = 1.f) {
        auto m = node(id, "gain");
        m.layoutSlot = gridSlot(row, column);
        m.gain = gain;
        p.graph.nodes.push_back(m);
    };
    place("drive", 0, 2, 2.f); place("amp", 0, 3, 3.f); place("cab", 0, 4); place("delay", 0, 5);
    for (int i = 1; i <= 6; ++i) place("e" + std::to_string(i), 1, i, i == 1 ? 5.f : 1.f);
    place("y", 2, 2); place("z", 2, 5);
    place("a", 3, 1); place("b", 3, 2); place("c", 3, 3);
    p.graph.connections = {wire("i", "g"), wire("g", "drive"), wire("drive", "amp"), wire("amp", "cab"),
                           wire("cab", "delay"), wire("delay", "o")};
    CHECK(!gridCableProblem(p.graph));
    const auto nodes = p.graph.nodes.size();
    // First to sixth: chained through the four between, no shunt added.
    auto chained = connectCable(p, "e1", "e6");
    CHECK(chained && !gridCableProblem(chained.value->graph));
    CHECK(chained && chained.value->graph.nodes.size() == nodes);
    const auto direct = [](const RigPreset &r, std::string from, std::string to) {
        return std::any_of(r.graph.connections.begin(), r.graph.connections.end(),
                           [&](const Connection &c) { return c.sourceId == from && c.destinationId == to; });
    };
    for (int i = 1; i < 6; ++i)
        CHECK(chained && direct(*chained.value, "e" + std::to_string(i), "e" + std::to_string(i + 1)));
    // Row B's Split to the point before Amp: the branch leaves Drive's output and runs back
    // to column 1.
    auto branched = joinPath(*chained.value, 1, true, 0, 3);
    CHECK(branched && direct(*branched.value, "drive", "e1"));
    // Its Merge to the point after Cab: e6 joins Delay's input, back from column 6 to column 5.
    auto joined = joinPath(*branched.value, 1, false, 0, 5);
    CHECK(joined && direct(*joined.value, "e6", "delay") && !gridCableProblem(joined.value->graph));
    checkSignal(render(*joined.value, {1}), {16}); // 2 x 3 + 2 x 5.
    // Back along one row: refused, saying so.
    const auto row = connectCable(*joined.value, "z", "y");
    CHECK(!row && row.diagnostics.front().message.find("On one row") != std::string::npos);
    // e3 back into Drive, which feeds it: a loop, refused.
    const auto loop = connectCable(*joined.value, "e3", "drive");
    CHECK(!loop && loop.diagnostics.front().message.find("back into itself") != std::string::npos);
    // With a -> b drawn, a -> c carries on from b.
    auto first = connectCable(*joined.value, "a", "b");
    CHECK(first);
    auto on = connectCable(*first.value, "a", "c");
    CHECK(on && direct(*on.value, "b", "c") && !direct(*on.value, "a", "c"));
}

// Review cases for chaining: a module this cable feeds but that already sends its output on
// is never chained in, and a loose module is chained in only with both ends on its row, not
// when the cable merely passes along that row to a module on another.
BESSEL_TEST(graph_edit_chains_only_what_the_cable_crosses_on_its_own_row, "graph_edit") {
    RigPreset p;
    p.graph = identity();
    auto trim = node("g", "gain"); trim.layoutSlot = offGridSlot;
    p.graph.nodes.push_back(trim);
    const auto place = [&](RigPreset &r, std::string id, std::int32_t row, std::int32_t column, float gain = 1.f) {
        auto m = node(id, "gain");
        m.layoutSlot = gridSlot(row, column);
        m.gain = gain;
        r.graph.nodes.push_back(m);
    };
    // A module the cable passes that this signal feeds but that sends on elsewhere is never
    // chained in (the cable would carry its output): the cable takes another row.
    auto sending = p;
    place(sending, "s", 0, 1); place(sending, "m", 0, 3, 2.f); place(sending, "b", 1, 4);
    place(sending, "t", 0, 5, 5.f);
    sending.graph.connections = {wire("i", "g"), wire("g", "s"), wire("s", "m"), wire("m", "b"), wire("b", "o")};
    CHECK(!gridCableProblem(sending.graph));
    auto around = connectCable(sending, "s", "t");
    CHECK(around && std::none_of(around.value->graph.connections.begin(), around.value->graph.connections.end(),
                                 [](const Connection &c) { return c.sourceId == "m" && c.destinationId == "t"; }));
    auto toOut = around ? connectCable(*around.value, "t", "o") : around;
    CHECK(toOut);
    if (toOut) checkSignal(render(*toOut.value, {1}), {7}); // 1 x 2 + 1 x 5.
    // A chain drawn across loose modules, with the next row empty: drawing it again, or
    // extending 1 -> 2 -> 3 to 1 -> 5, adds no cable along the empty row beside it.
    auto row = p;
    for (int i = 1; i <= 5; ++i) place(row, "m" + std::to_string(i), 2, i);
    auto chain = connectCable(row, "m1", "m5");
    CHECK(chain);
    const auto again = connectCable(*chain.value, "m1", "m5");
    CHECK(!again && again.diagnostics.front().message.find("already connected") != std::string::npos);
    auto part = connectCable(row, "m1", "m3");
    CHECK(part);
    auto longer = connectCable(*part.value, "m1", "m5");
    CHECK(longer && longer.value->graph.nodes.size() == row.graph.nodes.size());
    CHECK(longer && longer.value->graph.connections.size() == row.graph.connections.size() + 4); // m1 -> ... -> m5.
    auto passing = p;
    place(passing, "a", 0, 0); place(passing, "l", 0, 3); place(passing, "e", 1, 6);
    passing.graph.connections = {wire("i", "g"), wire("g", "a")};
    CHECK(!gridCableProblem(passing.graph));
    auto drawn = connectCable(passing, "a", "e");
    CHECK(drawn && std::none_of(drawn.value->graph.connections.begin(), drawn.value->graph.connections.end(),
                                [](const Connection &c) { return c.sourceId == "l" || c.destinationId == "l"; }));
}

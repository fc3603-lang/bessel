#include "bessel/application/graph_edit.hpp"
#include "support/test_modules.hpp"
#include "bessel/persistence/state_codec.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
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
    const auto tracks = normalizeTracks(chain()); // The legacy all-zero layout, laid out on track A.
    CHECK(tracks);
    const auto swapped = swapNodes(*tracks.value, "g", "s");
    CHECK(swapped);
    const auto &mono = *swapped.value;
    const auto monoStereo = adaptMainBus(mono, 1, 2);
    CHECK(monoStereo);
    CHECK(at(*monoStereo.value, "convert").typeId == "utility.mono_to_stereo");
    CHECK(at(*monoStereo.value, "o").channels == 2 && at(*monoStereo.value, "g").channels == 1);
    const std::vector<Connection> expected{wire("i", "s"), wire("s", "g"), wire("g", "d"), wire("d", "convert"),
                                           wire("convert", "o")};
    CHECK(std::is_permutation(monoStereo.value->graph.connections.begin(), monoStereo.value->graph.connections.end(),
                              expected.begin(), expected.end()));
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
    CHECK(std::is_permutation(stereo.value->graph.connections.begin(), stereo.value->graph.connections.end(),
                              mono.graph.connections.begin(), mono.graph.connections.end()));
    const auto again = adaptMainBus(*stereo.value, 1, 1);
    CHECK(again && again.value->graph.nodes == mono.graph.nodes);
    CHECK(again.value->controls == mono.controls);
    const auto same = adaptMainBus(*monoStereo.value, 1, 2);
    CHECK(same && same.value->graph.nodes.size() == monoStereo.value->graph.nodes.size());
    const auto before = mono;
    rejectedUnchanged(adaptMainBus(mono, 2, 1), mono, before);
    rejectedUnchanged(adaptMainBus(mono, 0, 1), mono, before);
    rejectedUnchanged(adaptMainBus(mono, 1, 3), mono, before);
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
    // As tracks (the all-zero layout laid out from the wiring): all twelve on track A, in order.
    const auto onTracks = normalizeTracks(long12);
    CHECK(onTracks);
    for (int k = 0; k < 12; ++k) CHECK(at(*onTracks.value, "m" + std::to_string(k)).layoutSlot == gridSlot(0, k));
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
    // On tracks an input feeding a track is drawn beside it: moving IN1 away from track A, which
    // it feeds, is refused (choose inputs from a track's IN instead).
    auto q = p;
    q.graph.connections = {wire("i", "g"), wire("g", "o")};
    CHECK(trackLayout(q.graph));
    const auto refused = assignInterfaceRow(q, true, 2, 0);
    CHECK(!refused && refused.diagnostics.front().message.find("feeds another track") != std::string::npos);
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

// ---------------------------------------------------------------- Tracks (12-01)
namespace {
// The blank rig as the editor holds it: IN -> input trim g (off the grid) -> OUT, track A on.
// extraPairs adds IN / OUT endpoints for pairs 1.. (Standalone).
RigPreset blankTracks(std::int32_t extraPairs = 0) {
    RigPreset p;
    p.graph = identity();
    auto trim = node("g", "gain");
    trim.layoutSlot = offGridSlot;
    p.graph.nodes.insert(p.graph.nodes.begin() + 1, trim);
    p.graph.connections = {wire("i", "g"), wire("g", "o")};
    for (std::int32_t pair = 1; pair <= extraPairs; ++pair) {
        auto in = node(interfaceEndpointId(true, pair), "input");
        in.interfaceChannel = static_cast<std::uint32_t>(2 * pair);
        auto out = node(interfaceEndpointId(false, pair), "output");
        out.interfaceChannel = static_cast<std::uint32_t>(2 * pair);
        p.graph.nodes.push_back(in);
        p.graph.nodes.push_back(out);
    }
    return p;
}
NodeSpec cell(std::string id, std::string type, std::int32_t row, std::int32_t column, float gain = 1) {
    auto n = node(std::move(id), std::move(type));
    if (n.typeId == "utility.square") n.typeId = "test.square"; // node() prefixes "utility.".
    n.gain = gain;
    n.layoutSlot = gridSlot(row, column);
    return n;
}
RigPreset done(const CodecResult<RigPreset> &r) {
    if (!r) for (const auto &d : r.diagnostics) std::fprintf(stderr, "  refused: %s\n", d.message.c_str());
    CHECK(r);
    return *r.value;
}
std::vector<std::vector<float>> play(const RigPreset &p, std::vector<float> input, std::uint32_t outputs = 1) {
    Engine e;
    e.prepare({48000, 128, 8});
    const auto errors = e.loadRig(p.graph, {}, testRegistry());
    for (const auto &d : errors) std::fprintf(stderr, "play: %s %s\n", d.nodeId.c_str(), d.message.c_str());
    CHECK(errors.empty());
    std::vector<std::vector<float>> in{std::move(input)};
    for (std::uint32_t c = 1; c < outputs; ++c) in.push_back(std::vector<float>(in[0].size(), 0.f));
    return run(e, in, outputs);
}
std::vector<float> scaled(const std::vector<float> &x, float k) {
    std::vector<float> out;
    for (const float v : x) out.push_back(v * k);
    return out;
}
const std::vector<float> probe{.25f, -.5f, .125f};
bool hasShunt(const RigPreset &p) {
    return std::any_of(p.graph.nodes.begin(), p.graph.nodes.end(), [](const NodeSpec &n) { return n.typeId == "utility.shunt"; });
}
std::string idOf(const RigPreset &p, std::string_view type) {
    for (const auto &n : p.graph.nodes) if (n.typeId == type) return n.instanceId;
    return {};
}
} // namespace

// The blank rig: no shunt, track A from IN to OUT (it plays straight away), B-D off.
BESSEL_TEST(tracks_blank_rig_plays_and_reads_as_track_a, "graph_edit") {
    const auto p = blankTracks();
    CHECK(!hasShunt(p));
    const auto layout = trackLayout(p.graph);
    CHECK(layout);
    const auto &a = layout.value->rows[0];
    CHECK(a.source == TrackSource::input && a.inputPair == 0 && a.sink == TrackSink::output && a.outputPair == 0 && a.items.empty());
    for (std::size_t r = 1; r < gridRows; ++r) CHECK(!layout.value->rows[r].active() && layout.value->rows[r].items.empty());
    checkSignal(play(p, probe)[0], probe);
    // With an output level trim (off the grid, before OUT) as the editor adds one: a module goes
    // between the two trims, never behind the output one (the input side is the endpoint and its
    // one trim only).
    auto trimmed = p;
    auto level = node("level", "gain");
    level.layoutSlot = offGridSlot;
    level.gain = 3;
    trimmed.graph.nodes.push_back(level);
    trimmed.graph.connections = {wire("i", "g"), wire("g", "level"), wire("level", "o")};
    CHECK(trackLayout(trimmed.graph));
    trimmed = done(addToTrack(trimmed, cell("m", "gain", 0, 0, 2)));
    const std::vector<Connection> chain{wire("i", "g"), wire("g", "m"), wire("m", "level"), wire("level", "o")};
    CHECK(std::is_permutation(trimmed.graph.connections.begin(), trimmed.graph.connections.end(), chain.begin(), chain.end()));
    checkSignal(play(trimmed, probe)[0], scaled(probe, 6));
}

// Adding, moving, swapping and removing never leave the track open: each edit is checked by
// what it sounds like. A cell's column sets the order; a module moved to a track that is off is
// parked there (silent, its cells kept).
BESSEL_TEST(tracks_add_move_swap_and_remove_keep_the_track_closed, "graph_edit") {
    auto p = blankTracks();
    p = done(addToTrack(p, cell("sq", "square", 0, 2)));
    p = done(addToTrack(p, cell("two", "gain", 0, 5, 2)));
    p = done(addToTrack(p, cell("three", "gain", 0, 8, 3)));
    // sq, two, three: 3 * 2 * x^2.
    std::vector<float> expect;
    for (const float x : probe) expect.push_back(6 * x * x);
    checkSignal(play(p, probe)[0], expect);
    CHECK(!addToTrack(p, cell("taken", "gain", 0, 5))); // The cell is taken.
    // three moves to column 1: three, sq, two = 2 * (3x)^2.
    const auto before = p;
    p = done(moveOnTracks(p, "three", gridSlot(0, 1)));
    expect.clear();
    for (const float x : probe) expect.push_back(2 * (3 * x) * (3 * x));
    checkSignal(play(p, probe)[0], expect);
    CHECK(!moveOnTracks(p, "three", gridSlot(0, 2))); // Onto sq: swap instead.
    // Swapping three and two: two, sq, three = 3 * (2x)^2.
    p = done(swapNodes(p, "three", "two"));
    expect.clear();
    for (const float x : probe) expect.push_back(3 * (2 * x) * (2 * x));
    checkSignal(play(p, probe)[0], expect);
    // Removing sq closes the track: 3 * 2 x.
    p = done(removeFromTrack(p, "sq"));
    checkSignal(play(p, probe)[0], scaled(probe, 6));
    CHECK(!std::any_of(p.graph.nodes.begin(), p.graph.nodes.end(), [](const NodeSpec &n) { return n.instanceId == "sq"; }));
    // three moved to track B (off): parked, A plays 2x.
    p = done(moveOnTracks(p, "three", gridSlot(1, 4)));
    checkSignal(play(p, probe)[0], scaled(probe, 2));
    CHECK(!trackLayout(p.graph).value->rows[1].active() && trackLayout(p.graph).value->rows[1].items.size() == 1);
    CHECK(before.graph != p.graph);
}

// Track A runs on into track B (24 cells, in order), and back.
BESSEL_TEST(tracks_in_series_make_a_24_cell_chain, "graph_edit") {
    auto p = blankTracks();
    for (std::int32_t column = 0; column < gridColumns; ++column)
        p = done(addToTrack(p, cell("a" + std::to_string(column), "gain", 0, column, column == 11 ? 2.f : 1.f)));
    p = done(addToTrack(p, cell("b0", "square", 1, 0)));
    for (std::int32_t column = 1; column < gridColumns; ++column)
        p = done(addToTrack(p, cell("b" + std::to_string(column), "gain", 1, column)));
    checkSignal(play(p, probe)[0], scaled(probe, 2)); // B is off: A alone.
    p = done(setTrackOutput(p, 0, TrackSink::row)); // A's OUT 1 moves to the end of B.
    auto layout = trackLayout(p.graph);
    CHECK(layout && layout.value->rows[1].source == TrackSource::row && layout.value->rows[1].sink == TrackSink::output);
    std::vector<float> expect;
    for (const float x : probe) expect.push_back((2 * x) * (2 * x)); // A's x2, then B's square.
    checkSignal(play(p, probe)[0], expect);
    CHECK(trackLayout(p.graph).value->rows[1].outputPair == 0 && p.graph.outputRows[0] == 1);
    // Back: A to OUT 1 again; B goes off (parked).
    p = done(setTrackOutput(p, 0, TrackSink::output, 0));
    checkSignal(play(p, probe)[0], scaled(probe, 2));
    CHECK(!trackLayout(p.graph).value->rows[1].active());
    // An empty track in series passes the signal: A -> B (empty) -> OUT on B.
    auto q = blankTracks();
    q = done(setTrackOutput(q, 0, TrackSink::row));
    checkSignal(play(q, probe)[0], probe);
    CHECK(trackLayout(q.graph).value->rows[1].source == TrackSource::row);
}

// A Split in a gap sends its B down to the next track; its Merge sums them back. Its range
// moves (never a Merge left of its Split; the track below stays inside it). The track below
// may go to its own OUT instead: the Merge goes, and comes back with "Merge into the track above".
BESSEL_TEST(tracks_split_and_merge_add_move_and_two_outputs, "graph_edit") {
    auto p = blankTracks(1);
    p = done(addToTrack(p, cell("m1", "gain", 0, 1, 2)));
    p = done(addToTrack(p, cell("m2", "gain", 0, 5, 3)));
    p = done(addSplit(p, 0, 3));
    const auto split = idOf(p, "utility.split"), merge = idOf(p, "utility.merge");
    CHECK(!split.empty() && !merge.empty());
    auto layout = trackLayout(p.graph);
    CHECK(layout);
    CHECK(layout.value->rows[1].source == TrackSource::split && layout.value->rows[1].sink == TrackSink::merge);
    // Merge after the track's last module from the Split on (m2, column 5): gap 6.
    for (const auto &j : layout.value->junctions) {
        if (j.id == split) CHECK(j.split && j.row == 0 && j.gap == 3 && j.partner == merge);
        if (j.id == merge) CHECK(!j.split && j.gap == 6);
    }
    // A new Merge takes each path at half (0 dB, not +6): empty B, (A 3 * 2x + B 2x) / 2 = 4x.
    for (const auto &n : p.graph.nodes)
        if (n.instanceId == merge) CHECK(n.mixGains[0] == .5f && n.mixGains[1] == .5f);
    checkSignal(play(p, probe)[0], scaled(probe, 4));
    p = done(addToTrack(p, cell("m3", "gain", 1, 4, 5)));
    checkSignal(play(p, probe)[0], scaled(probe, 8)); // (6x + 5 * 2x) / 2.
    CHECK(!addToTrack(p, cell("outside", "gain", 1, 8))); // Right of the Merge: outside the range.
    CHECK(!moveJunction(p, merge, 2)); // Left of its Split.
    CHECK(!moveJunction(p, split, 5)); // m3 (column 4) would lie left of it.
    p = done(moveJunction(p, merge, gridColumns));
    checkSignal(play(p, probe)[0], scaled(probe, 8));
    p = done(moveJunction(p, split, 0)); // m1 now inside the range too: (3 * 2x + 5x) / 2.
    checkSignal(play(p, probe)[0], scaled(probe, 5.5f));
    // B to its own OUT 2: the Merge goes; OUT 1 gets 6x, OUT 2 gets 5x.
    p = done(setTrackOutput(p, 1, TrackSink::output, 1));
    CHECK(idOf(p, "utility.merge").empty());
    auto outs = play(p, probe, 3);
    checkSignal(outs[0], scaled(probe, 6));
    checkSignal(outs[2], scaled(probe, 5));
    p = done(setTrackOutput(p, 1, TrackSink::merge));
    CHECK(!idOf(p, "utility.merge").empty());
    checkSignal(play(p, probe)[0], scaled(probe, 5.5f));
    // The bottom track cannot split; a track that already splits cannot again.
    CHECK(!addSplit(p, 0, 8));
    CHECK(!addSplit(blankTracks(), 3, 2));
}

// Removing a Split with modules below is never silent: keep them (moved into the track after
// the parallel range, in order) or discard them; too few empty cells are refused.
BESSEL_TEST(tracks_remove_split_keeps_or_discards_the_track_below, "graph_edit") {
    auto p = blankTracks();
    p = done(addToTrack(p, cell("m1", "gain", 0, 1, 2)));
    p = done(addToTrack(p, cell("m2", "gain", 0, 5, 3)));
    p = done(addSplit(p, 0, 3));
    p = done(addToTrack(p, cell("m3", "gain", 1, 4, 5)));
    p = done(addToTrack(p, cell("m4", "gain", 1, 5, 7)));
    const auto merge = idOf(p, "utility.merge");
    const auto kept = done(removeSplit(p, merge, SplitRemoval::keepChildInParent)); // Named by its Merge.
    CHECK(idOf(kept, "utility.split").empty() && idOf(kept, "utility.merge").empty());
    checkSignal(play(kept, probe)[0], scaled(probe, 2 * 3 * 5 * 7));
    const auto keptLayout = trackLayout(kept.graph);
    CHECK(keptLayout && keptLayout.value->rows[0].items.size() == 4 && keptLayout.value->rows[1].items.empty());
    CHECK(keptLayout.value->rows[0].items[2].id == "m3" && keptLayout.value->rows[0].items[3].id == "m4");
    const auto dropped = done(removeSplit(p, idOf(p, "utility.split"), SplitRemoval::discardChild));
    checkSignal(play(dropped, probe)[0], scaled(probe, 6));
    CHECK(std::none_of(dropped.graph.nodes.begin(), dropped.graph.nodes.end(), [](const NodeSpec &n) { return n.instanceId == "m3"; }));
    // Track A full after the range: no room for m3 and m4.
    auto full = p;
    for (std::int32_t column = 6; column < gridColumns; ++column) full = done(addToTrack(full, cell("f" + std::to_string(column), "gain", 0, column)));
    const auto before = full;
    const auto refused = removeSplit(full, merge, SplitRemoval::keepChildInParent);
    CHECK(!refused && refused.diagnostics.front().message.find("empty cells") != std::string::npos);
    CHECK(full.graph == before.graph);
    // A track fed by a Split does not split again (no nesting).
    const auto nested = addSplit(p, 1, 4);
    CHECK(!nested && nested.diagnostics.front().message.find("does not split again") != std::string::npos);
    // The track below running on into the next: removing the Split would silence that one, so
    // the user chooses its OUT first; nothing changes.
    auto series = done(addSplit(blankTracks(1), 0, 0));
    series = done(addToTrack(series, cell("c", "gain", 1, 2, 5)));
    series = done(setTrackOutput(series, 1, TrackSink::output, 1)); // B to OUT 2, then on into C (OUT 2 with it).
    series = done(setTrackOutput(series, 1, TrackSink::row));
    CHECK(trackLayout(series.graph).value->rows[2].source == TrackSource::row);
    const auto runsOn = series;
    for (const auto how : {SplitRemoval::keepChildInParent, SplitRemoval::discardChild}) {
        const auto r = removeSplit(series, idOf(series, "utility.split"), how);
        CHECK(!r && r.diagnostics.front().message.find("choose its OUT first") != std::string::npos);
    }
    CHECK(series.graph == runsOn.graph);
}

// A second input is chosen, not drawn: from an input or a module's output, never into a loop.
BESSEL_TEST(tracks_aux_inputs_are_chosen_and_never_loop, "graph_edit") {
    auto p = blankTracks();
    p = done(addToTrack(p, cell("mix", "gain", 0, 2)));
    for (auto &n : p.graph.nodes) if (n.instanceId == "mix") n.typeId = "routing.mixer";
    p = normalizeLayout(p);
    // Retyped by hand: rebuild the track through it (its first input "a", output "out").
    for (auto &c : p.graph.connections) if (c.destinationId == "mix") c.destinationPort = "a";
    CHECK(trackLayout(p.graph));
    p = done(addToTrack(p, cell("after", "gain", 0, 6, 2)));
    p = done(setAuxInput(p, "mix", "b", "i"));
    auto layout = trackLayout(p.graph);
    CHECK(layout && layout.value->aux.size() == 1 && layout.value->aux[0].source == "g" && layout.value->aux[0].port == "b");
    const auto before = p;
    const auto loop = setAuxInput(p, "mix", "c", "after"); // after is fed by mix: a loop.
    CHECK(!loop && loop.diagnostics.front().message.find("back into itself") != std::string::npos);
    CHECK(p.graph == before.graph);
    CHECK(!setAuxInput(p, "mix", "a", "i"));   // The track's own input is not an aux input.
    CHECK(!setAuxInput(p, "mix", "b", "mix")); // Itself.
    p = done(setAuxInput(p, "mix", "b", {}));  // Disconnected.
    CHECK(trackLayout(p.graph).value->aux.empty());
}

// Tracks are read back from what is saved: series, an empty track in series, a track below a
// Split going to its own OUT, Split and Merge in one gap all survive a save and reopen.
BESSEL_TEST(tracks_read_back_the_same_after_saving, "graph_edit") {
    const auto same = [](const RigPreset &p) {
        const auto bytes = encodePreset(p);
        CHECK(bytes);
        const auto opened = decodePreset(*bytes.value);
        CHECK(opened);
        const auto a = trackLayout(p.graph), b = trackLayout(opened.value->graph);
        CHECK(a && b);
        for (std::size_t r = 0; r < gridRows; ++r) {
            CHECK(a.value->rows[r].source == b.value->rows[r].source && a.value->rows[r].sink == b.value->rows[r].sink);
            CHECK(a.value->rows[r].inputPair == b.value->rows[r].inputPair && a.value->rows[r].outputPair == b.value->rows[r].outputPair);
            CHECK(a.value->rows[r].items.size() == b.value->rows[r].items.size());
            for (std::size_t i = 0; i < std::min(a.value->rows[r].items.size(), b.value->rows[r].items.size()); ++i)
                CHECK(a.value->rows[r].items[i].id == b.value->rows[r].items[i].id && a.value->rows[r].items[i].at == b.value->rows[r].items[i].at);
        }
    };
    auto series = blankTracks();
    series = done(setTrackOutput(series, 0, TrackSink::row));
    series = done(setTrackOutput(series, 1, TrackSink::row));
    CHECK(trackLayout(series.graph).value->rows[2].sink == TrackSink::output);
    same(series);
    auto split = blankTracks(1);
    split = done(addSplit(split, 0, 4));
    same(split);
    split = done(moveJunction(split, idOf(split, "utility.merge"), 4)); // Split and Merge in one gap.
    same(split);
    split = done(setTrackOutput(split, 1, TrackSink::output, 1));
    same(split);
    auto parked = blankTracks();
    parked = done(addToTrack(parked, cell("p", "gain", 2, 7)));
    same(parked);
}

// The routing the 66e56cc build saved (tests/fixtures/v9-routing, written through its own edit
// paths before tracks: the blank preset's 12 shunts, modules put in place of shunts, free cables
// with a loose module, a shunt fed twice, Split / Merge points joining two rows, a back-line, the
// older hidden Split / Merge with Scenes and Merge B at 0.5, a chain past 12 cells, a second IN /
// OUT pair). As tracks each keeps exactly its cables, so it sounds the same; what does not fit
// stays as it is (played, its routing not editable).
BESSEL_TEST(tracks_take_older_routing_with_the_same_sound, "graph_edit") {
    const auto dir = std::filesystem::path(__FILE__).parent_path().parent_path() / "fixtures" / "v9-routing";
    const auto read = [](const std::filesystem::path &file) {
        std::ifstream in(file, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    const auto render = [](const RigDocument &g) {
        Engine e;
        e.prepare({48000, 128, 8});
        const auto errors = e.loadRig(g, {}, makeBuiltinRegistry());
        for (const auto &d : errors) std::fprintf(stderr, "render: %s %s\n", d.nodeId.c_str(), d.message.c_str());
        CHECK(errors.empty());
        std::vector<std::vector<float>> in(8, std::vector<float>(4096, 0.f));
        for (std::size_t n = 0; n < 4096; ++n) {
            const float x = n < 2048 ? .4f * static_cast<float>(std::sin(n * .03)) * std::exp(-static_cast<float>(n) / 900.f) : 0.f;
            in[0][n] = x; in[1][n] = -.5f * x; in[2][n] = .3f * x; in[3][n] = .2f * x;
        }
        return run(e, in, 8);
    };
    // free_cables: gain feeds gain2 directly and again through a shunt (gain2 sums the same signal
    // twice) and OUT too; shunt_two_inputs: a shunt fed by two modules. Both stay as they are.
    const std::set<std::string> fits{"blank_shunts", "blank_modules", "join_points", "back_line",
                                     "hidden_split_merge", "wrapped_chain", "second_pair"};
    const std::set<std::string> stay{"free_cables", "shunt_two_inputs"};
    std::size_t files = 0;
    for (const auto &entry : std::filesystem::directory_iterator(dir)) {
        if (entry.path().extension() != ".preset") continue;
        ++files;
        const auto name = entry.path().stem().string();
        const auto decoded = decodePreset(read(entry.path()));
        CHECK(decoded);
        const auto tracks = normalizeTracks(*decoded.value);
        std::printf("  %s: %s\n", name.c_str(), tracks ? "tracks" : tracks.diagnostics.front().message.c_str());
        if (fits.contains(name)) CHECK(tracks);
        if (stay.contains(name)) CHECK(!tracks);
        if (!tracks) continue;
        CHECK(trackLayout(tracks.value->graph));
        CHECK(!hasShunt(*tracks.value) || name == "shunt_two_inputs");
        const auto before = render(decoded.value->graph), after = render(tracks.value->graph);
        for (std::size_t c = 0; c < before.size(); ++c) CHECK(before[c] == after[c]);
        CHECK(tracks.value->controls == decoded.value->controls); // Only cables and places change.
        // Read back after saving: the same tracks.
        const auto bytes = encodePreset(*tracks.value);
        CHECK(bytes);
        const auto again = decodePreset(*bytes.value);
        CHECK(again && normalizeTracks(*again.value) && normalizeTracks(*again.value).value->graph == again.value->graph);
    }
    CHECK(files == 9);
}

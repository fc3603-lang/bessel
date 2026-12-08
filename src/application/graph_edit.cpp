#include "bessel/application/graph_edit.hpp"
#include "bessel/modules/effects.hpp"

#include <algorithm>
#include <functional>
#include <set>
#include <span>
#include <tuple>

namespace bessel {
namespace {
template <class T> CodecResult<T> fail(std::string node, std::string message) {
    return {std::nullopt, {{"graph_edit", std::move(node), {}, std::move(message)}}};
}
const NodeSpec *find(const RigDocument &g, std::string_view id) {
    const auto it = std::find_if(g.nodes.begin(), g.nodes.end(),
                                 [&](const NodeSpec &n) { return n.instanceId == id; });
    return it == g.nodes.end() ? nullptr : &*it;
}
NodeSpec *find(RigDocument &g, std::string_view id) {
    return const_cast<NodeSpec *>(find(std::as_const(g), id));
}
bool uniqueIds(const RigDocument &g) {
    std::set<std::string_view> ids;
    for (const auto &n : g.nodes)
        if (!ids.insert(n.instanceId).second) return false;
    return true;
}
// Port roles a module type can occupy. Types not listed are plain in/out.
enum class Ports { inOut, split, merge, source, sink, multi };
Ports portsOf(std::string_view type) {
    if (type == "utility.split") return Ports::split;
    if (type == "utility.merge") return Ports::merge;
    if (type == "utility.input") return Ports::source;
    if (type == "utility.output") return Ports::sink;
    return hasPlainPorts(type) ? Ports::inOut : Ports::multi; // Several ports (routing modules).
}
bool validSlot(std::int32_t slot) { return slot >= 0 && slot < gridSlots; }
// The first free cell from preferred to the end of its row, else the first
// free one row by row.
std::int32_t firstFree(const std::set<std::int32_t> &used, std::int32_t preferred) {
    if (validSlot(preferred))
        for (auto column = gridColumn(preferred); column < gridColumns; ++column)
            if (const auto slot = gridSlot(gridRow(preferred), column); !used.contains(slot)) return slot;
    for (std::int32_t row = 0; row < gridRows; ++row)
        for (std::int32_t column = 0; column < gridColumns; ++column)
            if (const auto slot = gridSlot(row, column); !used.contains(slot)) return slot;
    return -1;
}
} // namespace

bool isInfrastructureNode(const NodeSpec &n) {
    return n.typeId == "utility.input" || n.typeId == "utility.output" ||
           (n.instanceId.starts_with("convert") && n.typeId == "utility.mono_to_stereo");
}
std::string interfaceEndpointId(bool input, std::int32_t pair) {
    return std::string(input ? "in" : "out") + (pair > 0 ? std::to_string(pair + 1) : "");
}
std::string interfaceAdaptorId(std::int32_t pair) {
    return "convert" + (pair > 0 ? std::to_string(pair + 1) : std::string{});
}

bool isJunctionNode(const NodeSpec &n) {
    return n.typeId == "utility.split" || n.typeId == "utility.merge";
}
bool isOffGridNode(const NodeSpec &n) {
    return n.layoutSlot == offGridSlot && !isInfrastructureNode(n) && !isJunctionNode(n);
}
namespace {
// Neither endpoints nor junctions take a grid cell.
bool unplaced(const NodeSpec &n) {
    return isInfrastructureNode(n) || isJunctionNode(n) || isOffGridNode(n);
}
// Part of the chain a user sees as modules: off-grid modules count, endpoints
// and junctions do not.
bool listed(const NodeSpec &n) { return !isInfrastructureNode(n) && !isJunctionNode(n); }
}

std::vector<std::string> signalOrder(const RigDocument &g) {
    // Kahn's algorithm; the ready list is scanned in document order so equal
    // ranks are deterministic. Nodes on a (invalid) cycle follow in document order.
    std::map<std::string_view, std::size_t> pending;
    for (const auto &n : g.nodes) pending[n.instanceId] = 0;
    for (const auto &c : g.connections)
        if (pending.contains(c.sourceId) && pending.contains(c.destinationId))
            ++pending[c.destinationId];
    std::vector<std::string> order;
    std::set<std::string_view> done;
    for (bool progressed = true; progressed;) {
        progressed = false;
        for (const auto &n : g.nodes) {
            if (done.contains(n.instanceId) || pending[n.instanceId] != 0) continue;
            done.insert(n.instanceId);
            progressed = true;
            if (listed(n)) order.push_back(n.instanceId);
            for (const auto &c : g.connections)
                if (c.sourceId == n.instanceId && pending.contains(c.destinationId) &&
                    pending[c.destinationId] > 0)
                    --pending[c.destinationId];
            break; // Restart so document order breaks ties.
        }
    }
    for (const auto &n : g.nodes)
        if (!done.contains(n.instanceId) && listed(n))
            order.push_back(n.instanceId);
    return order;
}

std::int32_t interfaceRow(const RigDocument &g, bool input, std::int32_t pair) {
    if (pair < 0 || pair >= interfacePairs) return 0;
    return (input ? g.inputRows : g.outputRows)[static_cast<std::size_t>(pair)];
}
std::int32_t interfacePairAt(const RigDocument &g, bool input, std::int32_t row) {
    for (std::int32_t pair = 0; pair < interfacePairs; ++pair)
        if (interfaceRow(g, input, pair) == row) return pair;
    return row;
}
std::int32_t markerRow(const RigDocument &g, std::string_view id) {
    // Back to an input endpoint, else on to an output one, through unplaced
    // nodes joined by single cables.
    for (const bool up : {true, false}) {
        std::string at(id);
        for (int guard = 0; guard < 8; ++guard) {
            const auto *n = find(g, at);
            if (!n || !unplaced(*n)) break;
            if (n->typeId == (up ? "utility.input" : "utility.output"))
                return std::min<std::int32_t>(interfaceRow(g, up, static_cast<std::int32_t>(n->interfaceChannel / 2)),
                                              gridRows - 1);
            const Connection *only = nullptr;
            std::size_t count = 0;
            for (const auto &c : g.connections)
                if (c.kind == PortKind::audio && (up ? c.destinationId == at : c.sourceId == at)) {
                    only = &c;
                    ++count;
                }
            if (count != 1) break;
            at = up ? only->sourceId : only->destinationId;
        }
    }
    return 0;
}

namespace {
// Whether the cables (audio and sidechain) loop: a signal fed back into itself, which the
// engine refuses.
bool feedsBack(const RigDocument &g) {
    std::map<std::string_view, int> waiting;
    for (const auto &n : g.nodes) waiting[n.instanceId] = 0;
    for (const auto &c : g.connections) ++waiting[c.destinationId];
    std::vector<std::string_view> ready;
    for (const auto &[id, count] : waiting)
        if (count == 0) ready.push_back(id);
    std::size_t done = 0;
    while (!ready.empty()) {
        const auto id = ready.back();
        ready.pop_back();
        ++done;
        for (const auto &c : g.connections)
            if (c.sourceId == id && --waiting[c.destinationId] == 0)
                ready.push_back(c.destinationId);
    }
    return done < waiting.size();
}
} // namespace

std::map<std::string, std::int32_t> resolveLayout(const RigDocument &g) {
    std::map<std::string, std::int32_t> layout;
    std::set<std::int32_t> used;
    bool stored = true, anyNonZero = false;
    std::size_t count = 0;
    for (const auto &n : g.nodes) {
        if (unplaced(n)) continue;
        ++count;
        anyNonZero = anyNonZero || n.layoutSlot != 0;
        if (!validSlot(n.layoutSlot) || !used.insert(n.layoutSlot).second) stored = false;
    }
    // Presets written before grid placement existed carry zero everywhere.
    if (stored && anyNonZero) {
        for (const auto &n : g.nodes)
            if (!unplaced(n)) layout[n.instanceId] = n.layoutSlot;
        return layout;
    }
    std::vector<std::string> order;
    for (auto &id : signalOrder(g))
        if (const auto *n = find(g, id); n && !unplaced(*n)) order.push_back(std::move(id));
    for (std::size_t i = 0; i < order.size(); ++i) {
        std::int32_t slot;
        const auto n = static_cast<std::int32_t>(i);
        if (count <= 4) slot = gridSlot(0, 1 + 2 * n); // Columns 2, 4, 6, 8 of row A.
        else slot = n < gridSlots ? gridSlot(n / gridColumns, n % gridColumns) : -1;
        layout[order[i]] = validSlot(slot) ? slot : -1; // Beyond the grid: unplaced.
    }
    return layout;
}

RigPreset normalizeLayout(const RigPreset &p) {
    auto out = p;
    const auto layout = resolveLayout(p.graph);
    for (auto &n : out.graph.nodes)
        if (const auto it = layout.find(n.instanceId); it != layout.end()) n.layoutSlot = it->second;
    return out;
}

CodecResult<RigPreset> insertNodeOnEdge(const RigPreset &p, NodeSpec node, const Connection &edge,
                                        std::optional<AssetReference> asset) {
    if (!uniqueIds(p.graph)) return fail<RigPreset>({}, "Duplicate module identity");
    if (node.instanceId.empty() || find(p.graph, node.instanceId))
        return fail<RigPreset>(node.instanceId, "New module needs an unused identity");
    if (portsOf(node.typeId) != Ports::inOut)
        return fail<RigPreset>(node.instanceId, "Only single-path modules can be inserted on a connection");
    if (edge.kind != PortKind::audio ||
        std::count(p.graph.connections.begin(), p.graph.connections.end(), edge) != 1)
        return fail<RigPreset>(node.instanceId, "Connection to insert on was not found");
    if (asset && asset->nodeId != node.instanceId)
        return fail<RigPreset>(node.instanceId, "Asset belongs to another module");
    if (p.graph.nodes.size() >= maxStateItems)
        return fail<RigPreset>(node.instanceId, "Rig is full");
    auto out = normalizeLayout(p);
    std::set<std::int32_t> used;
    for (const auto &n : out.graph.nodes)
        if (!unplaced(n)) used.insert(n.layoutSlot);
    const bool offGrid = node.layoutSlot == offGridSlot;
    if (!offGrid && !validSlot(node.layoutSlot)) {
        const auto *source = find(out.graph, edge.sourceId);
        // Leave one empty column after the source so the wire stays visible.
        const auto preferred = source && !unplaced(*source) && validSlot(source->layoutSlot)
            ? gridSlot(gridRow(source->layoutSlot), std::min(gridColumn(source->layoutSlot) + 2, gridColumns - 1))
            : 1;
        node.layoutSlot = firstFree(used, preferred);
    }
    if (!offGrid && (!validSlot(node.layoutSlot) || used.contains(node.layoutSlot)))
        return fail<RigPreset>(node.instanceId, "No free grid position for the new module");
    const auto at = std::find(out.graph.connections.begin(), out.graph.connections.end(), edge);
    const Connection into{edge.sourceId, edge.sourcePort, node.instanceId, "in", PortKind::audio};
    const Connection from{node.instanceId, "out", edge.destinationId, edge.destinationPort,
                          PortKind::audio};
    *at = into;
    out.graph.connections.insert(at + 1, from);
    if (!out.modules.empty()) out.modules.push_back({node.instanceId, node.typeId});
    if (asset) out.assets.push_back(std::move(*asset));
    out.graph.nodes.push_back(std::move(node));
    return {std::move(out), {}};
}

namespace {
// Same ownership rules as deleteNode: parameter values and direct bindings go
// with the module; Host Slots keep their identity as invalid mappings.
void forgetControls(RigPreset &out, std::string_view id) {
    const auto erase = [&](auto &values) {
        std::erase_if(values, [&](const auto &v) { return v.address.instanceId == id; });
    };
    erase(out.controls.baseValues);
    for (auto &scene : out.controls.scenes) {
        erase(scene.values);
        std::erase_if(scene.bindings, [&](const ControlBinding &b) {
            return b.macroId.empty() && b.target.address.instanceId == id;
        });
    }
    for (auto &macro : out.controls.macros) erase(macro.targets);
    for (auto &stomp : out.controls.stomps) erase(stomp.onValues);
    // The Control Map, Modifier targets, Channels, Scene Channel choices and Scene Ignore go
    // too: a module added later may get the same ID.
    auto &c = out.controls;
    std::erase_if(c.bindings, [&](const ControlBinding &b) { return b.macroId.empty() && b.target.address.instanceId == id; });
    for (auto &modifier : c.modifiers) erase(modifier.targets);
    std::erase_if(c.channels, [&](const ChannelSet &set) { return set.instanceId == id; });
    for (auto &scene : c.scenes)
        std::erase_if(scene.channels, [&](const ChannelChoice &choice) { return choice.instanceId == id; });
    std::erase(c.sceneIgnore, id);
    std::erase_if(c.performance, [&](const PerformanceControl &p) { return p.address.instanceId == id; });
}
}

CodecResult<RigPreset> removeNodeBridging(const RigPreset &p, std::string_view id) {
    if (!uniqueIds(p.graph)) return fail<RigPreset>({}, "Duplicate module identity");
    const auto *node = find(p.graph, id);
    if (!node) return fail<RigPreset>(std::string(id), "Module not found");
    if (isInfrastructureNode(*node))
        return fail<RigPreset>(std::string(id), "Interface endpoints cannot be removed");
    const Connection *into = nullptr, *from = nullptr;
    for (const auto &c : p.graph.connections) {
        if (c.destinationId == id) {
            if (into || c.kind != PortKind::audio)
                return fail<RigPreset>(std::string(id), "Module has several inputs; reconnect it manually");
            into = &c;
        }
        if (c.sourceId == id) {
            if (from || c.kind != PortKind::audio)
                return fail<RigPreset>(std::string(id), "Module has several outputs; reconnect it manually");
            from = &c;
        }
    }
    if (!into || !from)
        return fail<RigPreset>(std::string(id), "Only a module inside a signal path can be bridged");
    const Connection bridge{into->sourceId, into->sourcePort, from->destinationId,
                            from->destinationPort, PortKind::audio};
    // With a parallel cable already there, bridging would list it twice.
    if (std::count(p.graph.connections.begin(), p.graph.connections.end(), bridge) != 0)
        return fail<RigPreset>(std::string(id), "Its neighbours are already connected; remove a cable first");
    const auto position = static_cast<std::size_t>(into - p.graph.connections.data());
    auto out = normalizeLayout(p);
    out.graph.connections[position] = bridge;
    std::erase_if(out.graph.connections,
                  [&](const Connection &c) { return c.sourceId == id || c.destinationId == id; });
    std::erase_if(out.graph.nodes, [&](const NodeSpec &n) { return n.instanceId == id; });
    std::erase_if(out.modules, [&](const ModuleIdentity &m) { return m.instanceId == id; });
    std::erase_if(out.assets, [&](const AssetReference &a) { return a.nodeId == id; });
    forgetControls(out, id);
    return {std::move(out), {}};
}

CodecResult<RigPreset> placeNode(const RigPreset &p, std::string_view id, std::int32_t slot) {
    const auto *node = find(p.graph, id);
    if (!node) return fail<RigPreset>(std::string(id), "Module not found");
    if (isInfrastructureNode(*node))
        return fail<RigPreset>(std::string(id), "Interface endpoints are not placed on the grid");
    if (isJunctionNode(*node))
        return fail<RigPreset>(std::string(id), "Split and Merge are not placed on the grid");
    if (isOffGridNode(*node))
        return fail<RigPreset>(std::string(id), "This module is not placed on the grid");
    if (!validSlot(slot)) return fail<RigPreset>(std::string(id), "Grid position out of range");
    auto out = normalizeLayout(p);
    for (const auto &n : out.graph.nodes)
        if (!unplaced(n) && n.instanceId != id && n.layoutSlot == slot)
            return fail<RigPreset>(std::string(id), "Grid position is occupied; swap instead");
    find(out.graph, id)->layoutSlot = slot;
    return {std::move(out), {}};
}

CodecResult<RigPreset> assignInterfaceRow(const RigPreset &p, bool input, std::int32_t row, std::int32_t pair) {
    if (row < 0 || row >= gridRows || pair < 0 || pair >= interfacePairs)
        return fail<RigPreset>({}, "No such row or interface");
    auto out = p;
    auto &rows = input ? out.graph.inputRows : out.graph.outputRows;
    const auto other = interfacePairAt(p.graph, input, row);
    if (other == pair) return fail<RigPreset>({}, "That interface is already drawn beside that row");
    std::swap(rows[static_cast<std::size_t>(pair)], rows[static_cast<std::size_t>(other)]);
    // Tracks keep reading as tracks (an interface feeding one is drawn beside it).
    if (trackLayout(p.graph) && !trackLayout(out.graph))
        return fail<RigPreset>({}, "That interface feeds another track: choose it from that track's IN / OUT");
    return {std::move(out), {}};
}

// ---------------------------------------------------------------- Tracks (12-01)
namespace {
bool isJunctionType(std::string_view type) { return type == "utility.split" || type == "utility.merge"; }
} // namespace
bool junctionPlace(std::int32_t slot, std::int32_t &row, std::int32_t &gap) {
    const auto offset = slot - junctionSlotBase;
    if (offset < 0 || offset >= gridRows * (gridColumns + 1)) return false;
    row = offset / (gridColumns + 1);
    gap = offset % (gridColumns + 1);
    return true;
}
std::vector<std::string> auxPorts(std::string_view typeId) {
    std::vector<std::string> out;
    if (isJunctionType(typeId)) return out;
    const auto inputs = effectPorts(typeId).inputs;
    for (std::size_t i = 1; i < inputs.size(); ++i) out.emplace_back(inputs[i]);
    return out;
}
bool Track::active() const { return source != TrackSource::none; }

namespace {
bool isJunctionId(const RigDocument &g, std::string_view id) {
    const auto *n = find(g, id);
    return n && isJunctionNode(*n);
}
// The port a row runs through: in / out on a module (its first ones), in / a on a Split, a / out
// on a Merge. A Split's b starts the row below; a Merge's b ends it.
std::string chainIn(const NodeSpec &n) {
    if (n.typeId == "utility.merge") return "a";
    if (n.typeId == "utility.split") return "in";
    return std::string(effectPorts(n.typeId).inputs.front());
}
std::string chainOut(const NodeSpec &n) {
    if (n.typeId == "utility.split") return "a";
    if (n.typeId == "utility.merge") return "out";
    return std::string(effectPorts(n.typeId).outputs.front());
}
// Where each interface pair's signal leaves its endpoint (the endpoint, or its level trim: the one
// off-grid node it feeds alone) and where a row's signal enters an output (the endpoint, its bus
// adaptor, or the level trim before that). A node the input side claims is never an output's.
struct InterfaceEnds {
    std::array<std::string, interfacePairs> in, out;
    std::set<std::string> plumbing; // Endpoints, trims and adaptors.
};
std::size_t audioInto(const RigDocument &g, std::string_view id) {
    return static_cast<std::size_t>(std::count_if(g.connections.begin(), g.connections.end(),
                                                  [&](const Connection &c) { return c.destinationId == id; }));
}
std::size_t audioFrom(const RigDocument &g, std::string_view id) {
    return static_cast<std::size_t>(std::count_if(g.connections.begin(), g.connections.end(),
                                                  [&](const Connection &c) { return c.sourceId == id; }));
}
InterfaceEnds interfaceEnds(const RigDocument &g) {
    InterfaceEnds e;
    std::set<std::string> claimed;
    for (const auto &n : g.nodes) {
        if (n.typeId != "utility.input" || n.interfaceChannel % 2 || n.interfaceChannel / 2 >= interfacePairs) continue;
        std::string end = n.instanceId;
        e.plumbing.insert(end);
        if (audioFrom(g, end) == 1) // One step: the trim right after the endpoint, never further.
            for (const auto &c : g.connections)
                if (c.sourceId == n.instanceId) {
                    if (const auto *t = find(g, c.destinationId); t && isOffGridNode(*t) && audioInto(g, t->instanceId) == 1) {
                        end = t->instanceId;
                        e.plumbing.insert(end);
                    }
                    break;
                }
        claimed.insert(end);
        e.in[n.interfaceChannel / 2] = end;
    }
    for (const auto &n : g.nodes) {
        if (n.typeId != "utility.output" || n.interfaceChannel % 2 || n.interfaceChannel / 2 >= interfacePairs) continue;
        std::string start = n.instanceId;
        e.plumbing.insert(start);
        for (int step = 0; step < 2; ++step) {
            if (audioInto(g, start) != 1) break;
            const Connection *into = nullptr;
            for (const auto &c : g.connections) if (c.destinationId == start) into = &c;
            const auto *t = find(g, into->sourceId);
            const bool adaptor = t && isInfrastructureNode(*t) && t->typeId == "utility.mono_to_stereo";
            const bool trim = t && isOffGridNode(*t) && audioFrom(g, t->instanceId) == 1;
            if (!t || claimed.contains(t->instanceId) || !(adaptor || trim) || (step == 1 && adaptor)) break;
            start = t->instanceId;
            e.plumbing.insert(start);
            if (trim) break;
        }
        e.out[n.interfaceChannel / 2] = start;
    }
    return e;
}
bool samePlumbing(const InterfaceEnds &e, const Connection &c) {
    // A connection inside one interface's chain (endpoint -> trim, trim -> adaptor -> endpoint).
    if (!e.plumbing.contains(c.sourceId) || !e.plumbing.contains(c.destinationId)) return false;
    for (std::int32_t p = 0; p < interfacePairs; ++p)
        if (c.sourceId == e.in[static_cast<std::size_t>(p)]) return false; // A row's start: never internal.
    return true;
}
struct Place {
    std::int32_t row{-1}, at{}; // Column, or gap for a junction.
    bool junction{}, split{};
    std::int32_t key() const { return junction ? 4 * at + (split ? 0 : 1) : 4 * at + 2; }
};
// Where a chain connection leaves (an exit) and enters (an entry), by row.
enum class End { item, input, splitB, output, mergeB, none };
struct Exit {
    End kind{End::none};
    std::int32_t row{-1}, pair{-1};
    std::string node;
};
} // namespace

CodecResult<TrackLayout> trackLayout(const RigDocument &g) {
    const auto problem = [](std::string reason) {
        return CodecResult<TrackLayout>{std::nullopt, {{"tracks", {}, {}, std::move(reason)}}};
    };
    if (!uniqueIds(g)) return problem("Duplicate module identity");
    TrackLayout layout;
    std::map<std::string, Place> place;
    std::set<std::int32_t> cells;
    for (const auto &n : g.nodes) {
        if (isJunctionNode(n)) {
            Place p{-1, 0, true, n.typeId == "utility.split"};
            if (!junctionPlace(n.layoutSlot, p.row, p.at))
                return problem("An older Split / Merge has no place on a track");
            place[n.instanceId] = p;
            continue;
        }
        if (unplaced(n)) continue;
        if (!validSlot(n.layoutSlot)) return problem("A module lies beyond the grid");
        if (!cells.insert(n.layoutSlot).second) return problem("Two modules share a cell");
        if (n.typeId == "utility.shunt") return problem("Cable points (shunts) belong to the older free cables");
        place[n.instanceId] = {gridRow(n.layoutSlot), gridColumn(n.layoutSlot)};
    }
    for (const auto &[id, p] : place) layout.rows[static_cast<std::size_t>(p.row)].items.push_back({id, p.junction, p.at});
    for (auto &track : layout.rows) {
        std::stable_sort(track.items.begin(), track.items.end(), [&](const TrackItem &a, const TrackItem &b) {
            return place.at(a.id).key() < place.at(b.id).key();
        });
        int splits = 0, merges = 0;
        for (const auto &item : track.items)
            if (item.junction) (place.at(item.id).split ? splits : merges)++;
        if (splits > 1 || merges > 1) return problem("A track holds one Split and one Merge at most");
    }
    const auto ends = interfaceEnds(g);
    // Chain entries: the first input of an item (a Merge's a), a Merge's b, an output's start.
    const auto exitOf = [&](const Connection &c) -> Exit {
        if (const auto it = place.find(c.sourceId); it != place.end()) {
            const auto *n = find(g, c.sourceId);
            if (it->second.split && c.sourcePort == "b") return {End::splitB, it->second.row + 1, -1, c.sourceId};
            if (c.sourcePort == chainOut(*n)) return {End::item, it->second.row, -1, c.sourceId};
            return {};
        }
        for (std::int32_t p = 0; p < interfacePairs; ++p)
            if (c.sourceId == ends.in[static_cast<std::size_t>(p)])
                return {End::input, interfaceRow(g, true, p), p, c.sourceId};
        return {};
    };
    const auto entryOf = [&](const Connection &c) -> Exit {
        if (const auto it = place.find(c.destinationId); it != place.end()) {
            const auto *n = find(g, c.destinationId);
            if (!it->second.split && it->second.junction && c.destinationPort == "b")
                return {End::mergeB, it->second.row + 1, -1, c.destinationId};
            if (c.destinationPort == chainIn(*n)) return {End::item, it->second.row, -1, c.destinationId};
            return {}; // An aux input.
        }
        for (std::int32_t p = 0; p < interfacePairs; ++p)
            if (c.destinationId == ends.out[static_cast<std::size_t>(p)] && !ends.out[static_cast<std::size_t>(p)].empty())
                return {End::output, interfaceRow(g, false, p), p, c.destinationId};
        return {};
    };
    const auto index = [&](std::int32_t row, std::string_view id) -> std::int32_t {
        const auto &items = layout.rows[static_cast<std::size_t>(row)].items;
        for (std::size_t i = 0; i < items.size(); ++i) if (items[i].id == id) return static_cast<std::int32_t>(i);
        return -1;
    };
    const auto rowEmpty = [&](std::int32_t row) { return layout.rows[static_cast<std::size_t>(row)].items.empty(); };
    std::array<bool, gridRows> sourced{}, sunk{};
    const auto setSource = [&](std::int32_t row, TrackSource s, std::int32_t pair) {
        auto &t = layout.rows[static_cast<std::size_t>(row)];
        if (sourced[static_cast<std::size_t>(row)]) return false;
        sourced[static_cast<std::size_t>(row)] = true;
        t.source = s;
        t.inputPair = pair;
        return true;
    };
    const auto setSink = [&](std::int32_t row, TrackSink s, std::int32_t pair) {
        auto &t = layout.rows[static_cast<std::size_t>(row)];
        if (sunk[static_cast<std::size_t>(row)]) return false;
        sunk[static_cast<std::size_t>(row)] = true;
        t.sink = s;
        t.outputPair = pair;
        return true;
    };
    std::set<std::pair<std::string, std::string>> fedEntries; // (node, port) of item entries fed.
    std::set<std::string> fedNext; // Items whose next item is fed from them.
    for (const auto &c : g.connections) {
        if (samePlumbing(ends, c)) continue;
        const auto to = entryOf(c);
        if (to.kind == End::none) {
            // An aux input: into a placed module's other input, from any module output or an input.
            const auto it = place.find(c.destinationId);
            const auto *n = find(g, c.destinationId);
            const auto aux = n ? auxPorts(n->typeId) : std::vector<std::string>{};
            if (it == place.end() || std::find(aux.begin(), aux.end(), c.destinationPort) == aux.end())
                return problem("A cable joins two places no track runs between");
            const bool fromModule = place.contains(c.sourceId) && !isJunctionId(g, c.sourceId);
            bool fromInput = false;
            for (const auto &end : ends.in) fromInput = fromInput || (!end.empty() && c.sourceId == end);
            if (!fromModule && !fromInput) return problem("An aux input comes from a module or an input");
            layout.aux.push_back({c.destinationId, c.destinationPort, c.sourceId, c.sourcePort});
            continue;
        }
        const auto from = exitOf(c);
        if (from.kind == End::none) return problem("A track runs only from a module's first output");
        if (to.kind == End::item && !fedEntries.insert({c.destinationId, c.destinationPort}).second)
            return problem("A module's first input takes one cable on a track");
        const std::int32_t a = from.row, b = to.row;
        if (a < 0 || b < 0 || a >= gridRows || b >= gridRows) return problem("A track would leave the grid");
        if (b < a) return problem("A track runs down the grid, never back up");
        if (from.kind == End::item && to.kind == End::item && a == b) {
            if (index(b, to.node) != index(a, from.node) + 1) return problem("On a track signal runs left to right through each module");
            if (!fedNext.insert(from.node).second) return problem("A module feeds its track once");
            continue;
        }
        // From the exit's row down to the entry's: every row in between is an empty pass.
        if (from.kind == End::item && index(a, from.node) + 1 != static_cast<std::int32_t>(layout.rows[static_cast<std::size_t>(a)].items.size()))
            return problem("Only the last module of a track sends it on");
        if (to.kind == End::item && index(b, to.node) != 0) return problem("Only the first module of a track takes it from elsewhere");
        if (from.kind != End::item && !rowEmpty(a) && !(a == b && to.kind == End::item))
            return problem("A track's start feeds its first module");
        for (auto row = a + 1; row < b; ++row)
            if (!rowEmpty(row)) return problem("A track passes only empty tracks on its way down");
        if (to.kind != End::item && !rowEmpty(b) && !(a == b && from.kind == End::item))
            return problem("A track's end takes its last module");
        bool ok = true;
        if (from.kind == End::input) ok = setSource(a, TrackSource::input, from.pair);
        if (from.kind == End::splitB) ok = setSource(a, TrackSource::split, -1);
        if (a < b) {
            ok = ok && setSink(a, TrackSink::row, -1);
            for (auto row = a + 1; row < b; ++row) ok = ok && setSource(row, TrackSource::row, -1) && setSink(row, TrackSink::row, -1);
            ok = ok && setSource(b, TrackSource::row, -1);
        }
        if (to.kind == End::output) ok = ok && setSink(b, TrackSink::output, to.pair);
        if (to.kind == End::mergeB) ok = ok && setSink(b, TrackSink::merge, -1);
        if (!ok) return problem("A track takes one signal in and sends one on");
    }
    // Junctions: a Split's child is the track below (fed by its b, or empty and silent); a Merge
    // belongs to the Split on its track, after it, and takes the child's end on its b.
    for (std::int32_t row = 0; row < gridRows; ++row) {
        const auto &items = layout.rows[static_cast<std::size_t>(row)].items;
        const TrackItem *split = nullptr, *merge = nullptr;
        for (const auto &item : items)
            if (item.junction) (place.at(item.id).split ? split : merge) = &item;
        if (merge && !split) return problem("A Merge needs the Split on its track");
        if (!split) continue;
        if (row + 1 >= gridRows) return problem("The bottom track cannot split");
        if (merge && merge->at < split->at) return problem("A Merge never lies left of its Split");
        auto &child = layout.rows[static_cast<std::size_t>(row + 1)];
        if (!sourced[static_cast<std::size_t>(row + 1)]) {
            if (!child.items.empty()) return problem("The track below a Split takes the Split's B");
            setSource(row + 1, TrackSource::split, -1);
        }
        if (child.source != TrackSource::split) return problem("The track below a Split takes the Split's B");
        if (merge && child.sink != TrackSink::merge) return problem("A Merge takes the end of the track below on B");
        if (!merge && child.sink == TrackSink::merge) return problem("A Merge needs the Split on its track");
        for (const auto &item : child.items)
            if (item.at < split->at || (merge && item.at >= merge->at))
                return problem("The track below a Split lies between its Split and Merge");
        TrackJunction s{split->id, merge ? merge->id : std::string{}, true, row, split->at};
        layout.junctions.push_back(s);
        if (merge) layout.junctions.push_back({merge->id, split->id, false, row, merge->at});
    }
    for (std::int32_t row = 0; row < gridRows; ++row) {
        const auto &track = layout.rows[static_cast<std::size_t>(row)];
        if (track.sink == TrackSink::merge && track.source != TrackSource::split)
            return problem("Only the track below a Split merges back into it");
        if (!track.active()) {
            if (track.sink != TrackSink::none) return problem("A track with no input sends nothing on");
            for (const auto &item : track.items) // Parked: no cable along the track.
                if (fedNext.contains(item.id) || fedEntries.contains({item.id, chainIn(*find(g, item.id))}))
                    return problem("Modules on a track with no input carry no cable along it");
            continue;
        }
        // Every module of an active track is fed by the one before it (or the track's start).
        for (std::size_t i = 0; i < track.items.size(); ++i) {
            const auto *n = find(g, track.items[i].id);
            if (!fedEntries.contains({n->instanceId, chainIn(*n)})) return problem("A track is broken between two modules");
            if (i + 1 < track.items.size() && !fedNext.contains(n->instanceId)) return problem("A track is broken between two modules");
        }
        if (track.source == TrackSource::input) {
            for (std::int32_t other = 0; other < row; ++other)
                if (layout.rows[static_cast<std::size_t>(other)].source == TrackSource::input &&
                    layout.rows[static_cast<std::size_t>(other)].inputPair == track.inputPair)
                    return problem("One input feeds one track");
        }
    }
    // A Split's a and a Merge's a are part of their track like any module (checked above). Every
    // module output other than its first feeds aux inputs only (checked as aux above).
    if (feedsBack(g)) return problem("The signal would feed back into itself");
    return {std::move(layout), {}};
}

namespace {
std::string channelsSource(const RigPreset &p, std::uint32_t &channels) {
    channels = 1;
    for (const auto &n : p.graph.nodes)
        if (n.typeId == "utility.input" && n.interfaceChannel == 0) { channels = n.channels; return n.instanceId; }
    for (const auto &n : p.graph.nodes) if (!isInfrastructureNode(n)) { channels = n.channels; break; }
    return {};
}
bool sameLayout(const TrackLayout &a, const TrackLayout &b) {
    for (std::size_t r = 0; r < a.rows.size(); ++r) {
        const auto &x = a.rows[r], &y = b.rows[r];
        if (x.source != y.source || x.sink != y.sink || x.inputPair != y.inputPair || x.outputPair != y.outputPair ||
            x.items.size() != y.items.size())
            return false;
        for (std::size_t i = 0; i < x.items.size(); ++i)
            if (x.items[i].id != y.items[i].id || x.items[i].at != y.items[i].at) return false;
    }
    return true;
}
} // namespace

// Writes a track layout into the rig: every module's and junction's place, and every cable
// along the tracks (aux inputs and the interfaces' own chains are kept). The result must read
// back as the same layout, without a loop.
CodecResult<RigPreset> buildTracks(const RigPreset &p, const TrackLayout &edited) {
    // An empty track that sends nothing anywhere carries no cable, so it reads as off: it is off
    // (and the track that ran on into it sends nothing on either).
    auto layout = edited;
    for (bool changed = true; changed;) {
        changed = false;
        for (std::int32_t row = 0; row < gridRows; ++row) {
            auto &t = layout.rows[static_cast<std::size_t>(row)];
            if (!t.active() || !t.items.empty() || t.sink != TrackSink::none || t.source == TrackSource::split) continue;
            if (t.source == TrackSource::row && row > 0) layout.rows[static_cast<std::size_t>(row - 1)].sink = TrackSink::none;
            t.source = TrackSource::none;
            t.inputPair = -1;
            changed = true;
        }
    }
    auto out = p;
    const auto ends = interfaceEnds(p.graph);
    // Positions.
    for (std::int32_t row = 0; row < gridRows; ++row)
        for (const auto &item : layout.rows[static_cast<std::size_t>(row)].items) {
            auto *n = find(out.graph, item.id);
            if (!n) return fail<RigPreset>(item.id, "Module not found");
            if (item.junction) {
                if (item.at < 0 || item.at > gridColumns) return fail<RigPreset>(item.id, "No such gap");
                n->layoutSlot = junctionSlot(row, item.at);
            } else {
                if (item.at < 0 || item.at >= gridColumns) return fail<RigPreset>(item.id, "No such cell");
                n->layoutSlot = gridSlot(row, item.at);
            }
        }
    // Cables: the interfaces' own chains and the aux inputs stay; the tracks are drawn again.
    std::vector<Connection> kept;
    for (const auto &c : p.graph.connections) {
        if (samePlumbing(ends, c)) { kept.push_back(c); continue; }
        const bool aux = std::any_of(layout.aux.begin(), layout.aux.end(), [&](const AuxInput &a) {
            return a.node == c.destinationId && a.port == c.destinationPort && a.source == c.sourceId && a.sourcePort == c.sourcePort;
        });
        if (aux) kept.push_back(c);
    }
    for (const auto &a : layout.aux)
        if (std::none_of(kept.begin(), kept.end(), [&](const Connection &c) {
                return a.node == c.destinationId && a.port == c.destinationPort && a.source == c.sourceId && a.sourcePort == c.sourcePort;
            }))
            kept.push_back({a.source, a.sourcePort, a.node, a.port, PortKind::audio});
    out.graph.connections = std::move(kept);
    std::array<std::pair<std::string, std::string>, gridRows> exits;
    const auto mergeOf = [&](std::int32_t row) -> const TrackItem * {
        for (const auto &item : layout.rows[static_cast<std::size_t>(row)].items) {
            const auto *n = find(out.graph, item.id);
            if (n && n->typeId == "utility.merge") return &item;
        }
        return nullptr;
    };
    const auto splitOf = [&](std::int32_t row) -> const TrackItem * {
        for (const auto &item : layout.rows[static_cast<std::size_t>(row)].items) {
            const auto *n = find(out.graph, item.id);
            if (n && n->typeId == "utility.split") return &item;
        }
        return nullptr;
    };
    for (std::int32_t row = 0; row < gridRows; ++row) {
        const auto &track = layout.rows[static_cast<std::size_t>(row)];
        if (!track.active()) continue;
        std::pair<std::string, std::string> cursor;
        if (track.source == TrackSource::input) {
            if (track.inputPair < 0 || track.inputPair >= interfacePairs || ends.in[static_cast<std::size_t>(track.inputPair)].empty())
                return fail<RigPreset>({}, "That input has no endpoint in this rig");
            cursor = {ends.in[static_cast<std::size_t>(track.inputPair)], "out"};
        } else if (track.source == TrackSource::row) {
            if (row == 0 || exits[static_cast<std::size_t>(row - 1)].first.empty())
                return fail<RigPreset>({}, "The track above sends nothing on");
            cursor = exits[static_cast<std::size_t>(row - 1)];
        } else {
            const auto *split = row > 0 ? splitOf(row - 1) : nullptr;
            if (!split) return fail<RigPreset>({}, "The track above has no Split");
            cursor = {split->id, "b"};
        }
        for (const auto &item : track.items) {
            const auto *n = find(out.graph, item.id);
            out.graph.connections.push_back({cursor.first, cursor.second, item.id, chainIn(*n), PortKind::audio});
            cursor = {item.id, chainOut(*n)};
        }
        exits[static_cast<std::size_t>(row)] = cursor;
        if (track.sink == TrackSink::output) {
            if (track.outputPair < 0 || track.outputPair >= interfacePairs || ends.out[static_cast<std::size_t>(track.outputPair)].empty())
                return fail<RigPreset>({}, "That output has no endpoint in this rig");
            out.graph.connections.push_back({cursor.first, cursor.second, ends.out[static_cast<std::size_t>(track.outputPair)], "in", PortKind::audio});
        } else if (track.sink == TrackSink::merge) {
            const auto *merge = row > 0 ? mergeOf(row - 1) : nullptr;
            if (!merge) return fail<RigPreset>({}, "The track above has no Merge");
            out.graph.connections.push_back({cursor.first, cursor.second, merge->id, "b", PortKind::audio});
        }
    }
    // Each interface pair is drawn beside the track it feeds (or is fed by).
    for (std::int32_t row = 0; row < gridRows; ++row) {
        const auto &track = layout.rows[static_cast<std::size_t>(row)];
        for (const bool input : {true, false}) {
            const auto pair = input ? (track.source == TrackSource::input ? track.inputPair : -1)
                                    : (track.sink == TrackSink::output ? track.outputPair : -1);
            if (pair < 0) continue;
            auto &rows = input ? out.graph.inputRows : out.graph.outputRows;
            const auto other = interfacePairAt(out.graph, input, row);
            std::swap(rows[static_cast<std::size_t>(pair)], rows[static_cast<std::size_t>(other)]);
        }
    }
    const auto check = trackLayout(out.graph);
    if (!check) return {std::nullopt, check.diagnostics};
    if (!sameLayout(*check.value, layout)) return fail<RigPreset>({}, "The tracks would not read back as edited");
    return {std::move(out), {}};
}

namespace {
CodecResult<TrackLayout> layoutOf(const RigPreset &p) { return trackLayout(p.graph); }
Track &trackOf(TrackLayout &l, std::string_view id, std::size_t *position = nullptr) {
    for (auto &track : l.rows)
        for (std::size_t i = 0; i < track.items.size(); ++i)
            if (track.items[i].id == id) {
                if (position) *position = i;
                return track;
            }
    static Track none;
    none = {};
    return none;
}
std::int32_t rowIndex(const TrackLayout &l, const Track &t) {
    for (std::size_t r = 0; r < l.rows.size(); ++r)
        if (&l.rows[r] == &t) return static_cast<std::int32_t>(r);
    return -1;
}
void insertItem(Track &track, TrackItem item, const RigDocument &g) {
    // Before the first item further right (a junction in the same gap as a cell comes before it).
    const auto key = [&](const TrackItem &i) {
        const auto *n = find(g, i.id);
        const bool split = n && n->typeId == "utility.split";
        return i.junction ? 4 * i.at + (split ? 0 : 1) : 4 * i.at + 2;
    };
    auto it = std::find_if(track.items.begin(), track.items.end(), [&](const TrackItem &x) { return key(x) > key(item); });
    track.items.insert(it, std::move(item));
}
bool cellFree(const TrackLayout &l, std::int32_t row, std::int32_t column) {
    const auto &items = l.rows[static_cast<std::size_t>(row)].items;
    return std::none_of(items.begin(), items.end(), [&](const TrackItem &i) { return !i.junction && i.at == column; });
}
// A track no longer fed (its source went): it and every track it fed in series go quiet; their
// modules stay (parked).
void silence(TrackLayout &l, std::int32_t row) {
    for (; row >= 0 && row < gridRows; ++row) {
        auto &track = l.rows[static_cast<std::size_t>(row)];
        const bool series = track.sink == TrackSink::row;
        track.source = TrackSource::none;
        track.inputPair = -1;
        track.sink = TrackSink::none;
        track.outputPair = -1;
        if (!series) break;
    }
}
void dropNode(RigPreset &out, TrackLayout &l, std::string_view id) {
    for (auto &track : l.rows)
        std::erase_if(track.items, [&](const TrackItem &i) { return i.id == id; });
    std::erase_if(l.aux, [&](const AuxInput &a) { return a.node == id || a.source == id; });
    std::erase_if(out.graph.connections, [&](const Connection &c) { return c.sourceId == id || c.destinationId == id; });
    std::erase_if(out.graph.nodes, [&](const NodeSpec &n) { return n.instanceId == id; });
    std::erase_if(out.modules, [&](const ModuleIdentity &m) { return m.instanceId == id; });
    std::erase_if(out.assets, [&](const AssetReference &a) { return a.nodeId == id; });
    forgetControls(out, id);
}
CodecResult<RigPreset> refused(std::string_view id, std::string reason) { return fail<RigPreset>(std::string(id), std::move(reason)); }
} // namespace

CodecResult<RigPreset> addToTrack(const RigPreset &p, NodeSpec node, std::optional<AssetReference> asset) {
    auto layout = layoutOf(p);
    if (!layout) return {std::nullopt, layout.diagnostics};
    if (node.instanceId.empty() || find(p.graph, node.instanceId)) return refused(node.instanceId, "New module needs an unused identity");
    if (isJunctionType(node.typeId) || node.typeId == "utility.shunt" || isInfrastructureNode(node))
        return refused(node.instanceId, "Only an effect module goes in a cell");
    if (!validSlot(node.layoutSlot)) return refused(node.instanceId, "Choose a cell for the module");
    const auto row = gridRow(node.layoutSlot), column = gridColumn(node.layoutSlot);
    if (!cellFree(*layout.value, row, column)) return refused(node.instanceId, "That cell is taken");
    if (asset && asset->nodeId != node.instanceId) return refused(node.instanceId, "Asset belongs to another module");
    if (p.graph.nodes.size() >= maxStateItems) return refused(node.instanceId, "Rig is full");
    auto out = p;
    if (!out.modules.empty()) out.modules.push_back({node.instanceId, node.typeId});
    if (asset) out.assets.push_back(std::move(*asset));
    out.graph.nodes.push_back(node);
    insertItem(layout.value->rows[static_cast<std::size_t>(row)], {node.instanceId, false, column}, out.graph);
    return buildTracks(out, *layout.value);
}

CodecResult<RigPreset> moveOnTracks(const RigPreset &p, std::string_view id, std::int32_t slot) {
    auto layout = layoutOf(p);
    if (!layout) return {std::nullopt, layout.diagnostics};
    const auto *node = find(p.graph, id);
    if (!node || unplaced(*node)) return refused(id, "Only a module in a cell moves");
    if (!validSlot(slot)) return refused(id, "Grid position out of range");
    auto &from = trackOf(*layout.value, id);
    const auto row = gridRow(slot), column = gridColumn(slot);
    if (!cellFree(*layout.value, row, column) && node->layoutSlot != slot) return refused(id, "That cell is taken; drop on a module to swap");
    std::erase_if(from.items, [&](const TrackItem &i) { return i.id == id; });
    insertItem(layout.value->rows[static_cast<std::size_t>(row)], {std::string(id), false, column}, p.graph);
    return buildTracks(p, *layout.value);
}

CodecResult<RigPreset> swapNodes(const RigPreset &p, std::string_view first, std::string_view second) {
    if (first == second) return refused(first, "Choose two different modules");
    auto layout = layoutOf(p);
    if (!layout) return {std::nullopt, layout.diagnostics};
    const auto *a = find(p.graph, first), *b = find(p.graph, second);
    if (!a || !b || unplaced(*a) || unplaced(*b)) return refused(first, "Only modules in cells swap");
    std::size_t i = 0, j = 0;
    auto &ta = trackOf(*layout.value, first, &i);
    auto &tb = trackOf(*layout.value, second, &j);
    std::swap(ta.items[i].id, tb.items[j].id);
    return buildTracks(p, *layout.value);
}

CodecResult<RigPreset> removeFromTrack(const RigPreset &p, std::string_view id) {
    auto layout = layoutOf(p);
    if (!layout) return {std::nullopt, layout.diagnostics};
    const auto *node = find(p.graph, id);
    if (!node || unplaced(*node)) return refused(id, "Only a module in a cell is removed this way");
    auto out = p;
    dropNode(out, *layout.value, id);
    return buildTracks(out, *layout.value);
}

CodecResult<RigPreset> replaceOnTrack(const RigPreset &p, std::string_view id, NodeSpec node,
                                      std::optional<AssetReference> asset) {
    auto layout = layoutOf(p);
    if (!layout) return {std::nullopt, layout.diagnostics};
    const auto *old = find(p.graph, id);
    if (!old || unplaced(*old)) return refused(id, "Only a module in a cell is replaced");
    if (node.instanceId.empty() || (node.instanceId != id && find(p.graph, node.instanceId)))
        return refused(node.instanceId, "The new module needs a fresh identity");
    if (isJunctionType(node.typeId) || node.typeId == "utility.shunt") return refused(node.instanceId, "Only an effect module goes in a cell");
    std::size_t position = 0;
    auto &track = trackOf(*layout.value, id, &position);
    const auto keep = auxPorts(node.typeId);
    auto aux = layout.value->aux;
    auto out = p;
    const std::string oldId(id);
    const auto at = track.items[position].at;
    dropNode(out, *layout.value, oldId);
    // Aux inputs the new module also has stay (same port name); the module it fed stays fed.
    for (const auto &a : aux) {
        if (a.node == oldId && std::find(keep.begin(), keep.end(), a.port) != keep.end())
            layout.value->aux.push_back({node.instanceId, a.port, a.source, a.sourcePort});
        if (a.source == oldId && a.sourcePort == chainOut(*old))
            layout.value->aux.push_back({a.node, a.port, node.instanceId, chainOut(node)});
    }
    node.layoutSlot = gridSlot(rowIndex(*layout.value, track), at);
    if (!out.modules.empty()) out.modules.push_back({node.instanceId, node.typeId});
    if (asset) {
        asset->nodeId = node.instanceId;
        out.assets.push_back(std::move(*asset));
    }
    out.graph.nodes.push_back(node);
    insertItem(track, {node.instanceId, false, at}, out.graph);
    return buildTracks(out, *layout.value);
}

CodecResult<RigPreset> setTrackInput(const RigPreset &p, std::int32_t row, TrackSource source, std::int32_t pair) {
    if (row < 0 || row >= gridRows) return refused({}, "No such track");
    auto layout = layoutOf(p);
    if (!layout) return {std::nullopt, layout.diagnostics};
    auto &l = *layout.value;
    auto &track = l.rows[static_cast<std::size_t>(row)];
    if (track.source == TrackSource::split) return refused({}, "This track is the Split's B: remove the Split first");
    const auto freeAbove = [&] {
        if (row > 0 && l.rows[static_cast<std::size_t>(row - 1)].sink == TrackSink::row) {
            l.rows[static_cast<std::size_t>(row - 1)].sink = TrackSink::none;
        }
    };
    switch (source) {
    case TrackSource::none:
        freeAbove();
        silence(l, row);
        break;
    case TrackSource::input:
        if (pair < 0 || pair >= interfacePairs) return refused({}, "No such input");
        for (std::int32_t other = 0; other < gridRows; ++other)
            if (other != row && l.rows[static_cast<std::size_t>(other)].source == TrackSource::input &&
                l.rows[static_cast<std::size_t>(other)].inputPair == pair)
                return refused({}, "IN " + std::to_string(pair + 1) + " already feeds track " + std::string(1, static_cast<char>('A' + other)));
        freeAbove();
        track.source = TrackSource::input;
        track.inputPair = pair;
        // An empty track with no end yet takes the OUT of the same number when it is free (an
        // empty track sending nowhere would read as off).
        if (track.items.empty() && track.sink == TrackSink::none) {
            const auto ends = interfaceEnds(p.graph);
            const bool taken = std::any_of(l.rows.begin(), l.rows.end(), [&](const Track &t) {
                return t.sink == TrackSink::output && t.outputPair == pair;
            });
            if (!taken && !ends.out[static_cast<std::size_t>(pair)].empty()) {
                track.sink = TrackSink::output;
                track.outputPair = pair;
            }
        }
        break;
    case TrackSource::row: {
        if (row == 0) return refused({}, "The top track has no track above it");
        auto &above = l.rows[static_cast<std::size_t>(row - 1)];
        if (!above.active()) return refused({}, "The track above has no input");
        for (const auto &j : l.junctions)
            if (j.split && j.row == row - 1) return refused({}, "The track above splits into this one");
        if (above.sink == TrackSink::output && track.sink == TrackSink::none) { // Its OUT moves down too.
            track.sink = TrackSink::output;
            track.outputPair = above.outputPair;
        } else if (above.sink == TrackSink::row) {
            return refused({}, "The track above already runs on");
        }
        above.sink = TrackSink::row;
        above.outputPair = -1;
        track.source = TrackSource::row;
        track.inputPair = -1;
        break;
    }
    case TrackSource::split:
        return refused({}, "A track takes a Split's B by adding the Split");
    }
    return buildTracks(p, l);
}

namespace {
NodeSpec junctionNode(const RigPreset &p, const RigDocument &g, bool split) {
    std::uint32_t channels = 1;
    channelsSource(p, channels);
    NodeSpec n{freshInstanceId(g, split ? "split" : "merge"), split ? "utility.split" : "utility.merge", channels};
    // A Merge a command adds sums two copies of one Split: each at half, so the level stays where
    // it was (0 dB, not +6). The parameters' own defaults stay at unity, as older rigs sound.
    if (!split) n.mixGains = {.5f, .5f};
    return n;
}
std::int32_t defaultMergeGap(const RigDocument &g, const Track &parent, std::int32_t splitGap) {
    // After the track's last module from the Split on; with none there, the track's end.
    std::int32_t last = -1;
    for (const auto &item : parent.items)
        if (!item.junction && item.at >= splitGap) last = std::max(last, item.at);
    (void)g;
    return last >= 0 ? last + 1 : gridColumns;
}
} // namespace

CodecResult<RigPreset> setTrackOutput(const RigPreset &p, std::int32_t row, TrackSink sink, std::int32_t pair) {
    if (row < 0 || row >= gridRows) return refused({}, "No such track");
    auto layout = layoutOf(p);
    if (!layout) return {std::nullopt, layout.diagnostics};
    auto &l = *layout.value;
    auto &track = l.rows[static_cast<std::size_t>(row)];
    if (!track.active()) return refused({}, "Choose this track's input first");
    auto out = p;
    const auto leaveSeries = [&] {
        if (track.sink == TrackSink::row && row + 1 < gridRows) silence(l, row + 1);
    };
    const auto leaveMerge = [&] {
        if (track.sink != TrackSink::merge) return;
        for (const auto &j : l.junctions)
            if (!j.split && j.row == row - 1) {
                dropNode(out, l, j.id);
                break;
            }
    };
    switch (sink) {
    case TrackSink::none:
        leaveSeries();
        leaveMerge();
        track.sink = TrackSink::none;
        track.outputPair = -1;
        break;
    case TrackSink::output: {
        if (pair < 0 || pair >= interfacePairs) return refused({}, "No such output");
        // The tracks this one runs on into in series are its own: their OUT is free to take back.
        std::set<std::int32_t> own{row};
        for (auto r = row; r + 1 < gridRows && l.rows[static_cast<std::size_t>(r)].sink == TrackSink::row; ++r) own.insert(r + 1);
        for (std::int32_t other = 0; other < gridRows; ++other)
            if (!own.contains(other) && l.rows[static_cast<std::size_t>(other)].sink == TrackSink::output &&
                l.rows[static_cast<std::size_t>(other)].outputPair == pair)
                return refused({}, "OUT " + std::to_string(pair + 1) + " already takes track " + std::string(1, static_cast<char>('A' + other)));
        leaveSeries();
        leaveMerge();
        track.sink = TrackSink::output;
        track.outputPair = pair;
        break;
    }
    case TrackSink::row: {
        if (row + 1 >= gridRows) return refused({}, "The bottom track has no track below it");
        for (const auto &j : l.junctions)
            if (j.split && j.row == row) return refused({}, "This track splits into the one below");
        auto &below = l.rows[static_cast<std::size_t>(row + 1)];
        if (below.active()) return refused({}, "The track below already has an input");
        leaveMerge();
        // The track's OUT moves to the end of the series (the signal keeps reaching it).
        if (track.sink == TrackSink::output) {
            below.sink = TrackSink::output;
            below.outputPair = track.outputPair;
        }
        track.sink = TrackSink::row;
        track.outputPair = -1;
        below.source = TrackSource::row;
        below.inputPair = -1;
        break;
    }
    case TrackSink::merge: {
        if (track.source != TrackSource::split) return refused({}, "Only the track below a Split merges back into it");
        if (track.sink == TrackSink::merge) return refused({}, "It already merges back");
        leaveSeries();
        const TrackJunction *split = nullptr;
        for (const auto &j : l.junctions) if (j.split && j.row == row - 1) split = &j;
        if (!split) return refused({}, "The track above has no Split");
        auto &parent = l.rows[static_cast<std::size_t>(row - 1)];
        std::int32_t gap = defaultMergeGap(out.graph, parent, split->gap);
        for (const auto &item : track.items) gap = std::max(gap, item.at + 1);
        auto merge = junctionNode(out, out.graph, false);
        const auto id = merge.instanceId;
        if (!out.modules.empty()) out.modules.push_back({id, merge.typeId});
        out.graph.nodes.push_back(std::move(merge));
        insertItem(parent, {id, true, std::min(gap, gridColumns)}, out.graph);
        track.sink = TrackSink::merge;
        track.outputPair = -1;
        break;
    }
    }
    return buildTracks(out, l);
}

CodecResult<RigPreset> addSplit(const RigPreset &p, std::int32_t row, std::int32_t gap) {
    if (row < 0 || row + 1 >= gridRows) return refused({}, "A Split goes to the track below: not from the bottom track");
    if (gap < 0 || gap > gridColumns) return refused({}, "No such gap");
    auto layout = layoutOf(p);
    if (!layout) return {std::nullopt, layout.diagnostics};
    auto &l = *layout.value;
    auto &parent = l.rows[static_cast<std::size_t>(row)];
    auto &child = l.rows[static_cast<std::size_t>(row + 1)];
    if (!parent.active()) return refused({}, "Choose this track's input first");
    if (parent.source == TrackSource::split) return refused({}, "A track fed by a Split does not split again");
    for (const auto &j : l.junctions)
        if (j.split && j.row == row) return refused({}, "This track already splits");
    if (child.active()) return refused({}, "The track below is in use");
    if (parent.sink == TrackSink::row) return refused({}, "This track runs on into the one below");
    const auto mergeGap = defaultMergeGap(p.graph, parent, gap);
    for (const auto &item : child.items)
        if (item.at < gap || item.at >= mergeGap)
            return refused({}, "The track below holds modules outside the new parallel range: move them first");
    auto out = p;
    auto split = junctionNode(out, out.graph, true);
    const auto splitId = split.instanceId;
    out.graph.nodes.push_back(split);
    auto merge = junctionNode(out, out.graph, false);
    const auto mergeId = merge.instanceId;
    out.graph.nodes.push_back(merge);
    if (!out.modules.empty()) {
        out.modules.push_back({splitId, "utility.split"});
        out.modules.push_back({mergeId, "utility.merge"});
    }
    insertItem(parent, {splitId, true, gap}, out.graph);
    insertItem(parent, {mergeId, true, mergeGap}, out.graph);
    child.source = TrackSource::split;
    child.sink = TrackSink::merge;
    return buildTracks(out, l);
}

CodecResult<RigPreset> moveJunction(const RigPreset &p, std::string_view id, std::int32_t gap) {
    if (gap < 0 || gap > gridColumns) return refused(id, "No such gap");
    auto layout = layoutOf(p);
    if (!layout) return {std::nullopt, layout.diagnostics};
    const auto *n = find(p.graph, id);
    if (!n || !isJunctionNode(*n)) return refused(id, "Not a Split or Merge");
    std::size_t position = 0;
    auto &track = trackOf(*layout.value, id, &position);
    for (const auto &j : layout.value->junctions)
        if (j.id == id && !j.partner.empty()) {
            const auto *partner = find(p.graph, j.partner);
            std::int32_t partnerGap = 0, partnerRow = 0;
            junctionPlace(partner->layoutSlot, partnerRow, partnerGap);
            if (j.split ? gap > partnerGap : gap < partnerGap)
                return refused(id, "A Merge never lies left of its Split");
        }
    auto item = track.items[position];
    track.items.erase(track.items.begin() + static_cast<std::ptrdiff_t>(position));
    item.at = gap;
    insertItem(track, item, p.graph);
    return buildTracks(p, *layout.value);
}

CodecResult<RigPreset> removeSplit(const RigPreset &p, std::string_view id, SplitRemoval how) {
    auto layout = layoutOf(p);
    if (!layout) return {std::nullopt, layout.diagnostics};
    auto &l = *layout.value;
    const TrackJunction *split = nullptr;
    for (const auto &j : l.junctions)
        if (j.id == id) {
            if (j.split) split = &j;
            else
                for (const auto &k : l.junctions) if (k.id == j.partner) split = &k;
        }
    if (!split) return refused(id, "Not a Split or Merge");
    const auto row = split->row;
    const auto splitId = split->id, mergeId = split->partner;
    const auto splitGap = split->gap;
    auto &parent = l.rows[static_cast<std::size_t>(row)];
    auto &child = l.rows[static_cast<std::size_t>(row + 1)];
    // Never a silent change of sound: what the track below leads on to is the user's choice first.
    for (const auto &item : child.items)
        if (item.junction) return refused(id, "Remove the Split on track " + std::string(1, static_cast<char>('B' + row)) + " first");
    if (child.sink == TrackSink::row)
        return refused(id, "Track " + std::string(1, static_cast<char>('B' + row)) + " runs on into track " +
                               std::string(1, static_cast<char>('C' + row)) + ": choose its OUT first");
    auto out = p;
    std::vector<std::string> modules;
    for (const auto &item : child.items) modules.push_back(item.id);
    if (!modules.empty() && how == SplitRemoval::keepChildInParent) {
        // Into the parent track's empty cells after the parallel range's modules (before the
        // modules after the Merge), in their order.
        std::int32_t from = splitGap, to = gridColumns;
        bool inside = false;
        for (const auto &item : parent.items) {
            if (item.id == splitId) inside = true;
            else if (item.id == mergeId) { inside = false; }
            else if (!item.junction && inside) from = std::max(from, item.at + 1);
            else if (!item.junction && !inside && item.at >= splitGap) { to = std::min(to, item.at); }
        }
        std::vector<std::int32_t> free;
        for (auto column = from; column < to; ++column)
            if (cellFree(l, row, column)) free.push_back(column);
        if (free.size() < modules.size())
            return refused(id, "Track " + std::string(1, static_cast<char>('A' + row)) + " has " + std::to_string(free.size()) +
                                   " empty cells there for the " + std::to_string(modules.size()) + " modules below: make room or discard them");
        child.items.clear();
        for (std::size_t i = 0; i < modules.size(); ++i) insertItem(parent, {modules[i], false, free[i]}, out.graph);
    } else {
        for (const auto &m : modules) dropNode(out, l, m);
    }
    dropNode(out, l, splitId);
    if (!mergeId.empty()) dropNode(out, l, mergeId);
    child = Track{};
    return buildTracks(out, l);
}

CodecResult<RigPreset> setAuxInput(const RigPreset &p, std::string_view id, std::string_view port, std::string_view source,
                                   std::string_view sourcePort) {
    auto layout = layoutOf(p);
    if (!layout) return {std::nullopt, layout.diagnostics};
    const auto *node = find(p.graph, id);
    if (!node || unplaced(*node)) return refused(id, "Module not found");
    const auto aux = auxPorts(node->typeId);
    if (std::find(aux.begin(), aux.end(), port) == aux.end()) return refused(id, "This module has no such second input");
    auto &l = *layout.value;
    std::erase_if(l.aux, [&](const AuxInput &a) { return a.node == id && a.port == port; });
    auto out = p;
    std::erase_if(out.graph.connections, [&](const Connection &c) { return c.destinationId == id && c.destinationPort == port; });
    if (!source.empty()) {
        const auto ends = interfaceEnds(p.graph);
        std::string from(source), fromPort(sourcePort);
        // An input endpoint stands for its pair's start (its level trim).
        for (const auto &n : p.graph.nodes)
            if (n.instanceId == source && n.typeId == "utility.input" && n.interfaceChannel / 2 < interfacePairs) {
                from = ends.in[n.interfaceChannel / 2];
                fromPort = "out";
            }
        const auto *s = find(p.graph, from);
        if (!s) return refused(source, "No such source");
        const bool input = std::find(ends.in.begin(), ends.in.end(), from) != ends.in.end();
        if (!input && (unplaced(*s) || isJunctionNode(*s))) return refused(source, "An aux input comes from an input or a module");
        if (fromPort.empty()) fromPort = input ? "out" : chainOut(*s);
        const auto outs = effectPorts(s->typeId).outputs;
        if (!input && std::find(outs.begin(), outs.end(), fromPort) == outs.end()) return refused(source, "No such output");
        if (from == id) return refused(id, "A module cannot feed itself");
        l.aux.push_back({std::string(id), std::string(port), from, fromPort});
        out.graph.connections.push_back({from, fromPort, std::string(id), std::string(port), PortKind::audio});
        if (feedsBack(out.graph)) return refused(id, "That would feed the signal back into itself");
    }
    return buildTracks(out, l);
}

// ---------------------------------------------------------------- Older rigs to tracks
namespace {
// Splices out every shunt with exactly one cable in: its cables out start where it was fed, in
// their places (so a summing input keeps its order). A shunt fed by nothing goes with its cables.
void spliceShunts(RigPreset &p) {
    for (bool changed = true; changed;) {
        changed = false;
        for (const auto &n : p.graph.nodes) {
            if (n.typeId != "utility.shunt") continue;
            const auto into = audioInto(p.graph, n.instanceId);
            if (into > 1) continue;
            const std::string id = n.instanceId;
            const Connection *feed = nullptr;
            for (const auto &c : p.graph.connections) if (c.destinationId == id) feed = &c;
            const auto source = feed ? feed->sourceId : std::string{};
            const auto sourcePort = feed ? feed->sourcePort : std::string{};
            std::vector<Connection> wires;
            for (const auto &c : p.graph.connections) {
                if (c.destinationId == id) continue;
                if (c.sourceId == id) {
                    if (feed) wires.push_back({source, sourcePort, c.destinationId, c.destinationPort, c.kind});
                    continue;
                }
                wires.push_back(c);
            }
            p.graph.connections = std::move(wires);
            std::erase_if(p.graph.nodes, [&](const NodeSpec &x) { return x.instanceId == id; });
            std::erase_if(p.modules, [&](const ModuleIdentity &m) { return m.instanceId == id; });
            changed = true;
            break;
        }
    }
}
// Two cables from one output (a fan-out) become a Split there, and two cables into one input (a
// fan-in) a Merge: the same signal (a copy, a sum at unity). More than two: left alone.
bool makeJunctions(RigPreset &p) {
    std::uint32_t channels = 1;
    channelsSource(p, channels);
    bool ok = true;
    for (bool changed = true; changed;) {
        changed = false;
        std::map<std::pair<std::string, std::string>, std::vector<std::size_t>> from, into;
        for (std::size_t i = 0; i < p.graph.connections.size(); ++i) {
            const auto &c = p.graph.connections[i];
            from[{c.sourceId, c.sourcePort}].push_back(i);
            into[{c.destinationId, c.destinationPort}].push_back(i);
        }
        for (const auto &[end, list] : into) {
            const auto *n = find(p.graph, end.first);
            if (list.size() < 2 || (n && isJunctionNode(*n))) continue;
            if (list.size() > 2) { ok = false; continue; }
            NodeSpec merge{freshInstanceId(p.graph, "merge"), "utility.merge", n ? n->channels : channels};
            const auto a = p.graph.connections[list[0]], b = p.graph.connections[list[1]];
            p.graph.connections[list[0]] = {a.sourceId, a.sourcePort, merge.instanceId, "a", PortKind::audio};
            p.graph.connections[list[1]] = {b.sourceId, b.sourcePort, merge.instanceId, "b", PortKind::audio};
            p.graph.connections.push_back({merge.instanceId, "out", end.first, end.second, PortKind::audio});
            if (!p.modules.empty()) p.modules.push_back({merge.instanceId, merge.typeId});
            p.graph.nodes.push_back(std::move(merge));
            changed = true;
            break;
        }
        if (changed) continue;
        for (const auto &[end, list] : from) {
            const auto *n = find(p.graph, end.first);
            if (list.size() < 2 || (n && isJunctionNode(*n))) continue;
            // Only along tracks: a fan-out feeding aux inputs too is left to the aux rules.
            std::vector<std::size_t> chain;
            for (const auto i : list) {
                const auto &c = p.graph.connections[i];
                const auto *d = find(p.graph, c.destinationId);
                const auto aux = d ? auxPorts(d->typeId) : std::vector<std::string>{};
                if (std::find(aux.begin(), aux.end(), c.destinationPort) == aux.end()) chain.push_back(i);
            }
            if (chain.size() < 2) continue;
            if (chain.size() > 2) { ok = false; continue; }
            NodeSpec split{freshInstanceId(p.graph, "split"), "utility.split", n ? n->channels : channels};
            const auto a = p.graph.connections[chain[0]], b = p.graph.connections[chain[1]];
            p.graph.connections[chain[0]] = {split.instanceId, "a", a.destinationId, a.destinationPort, PortKind::audio};
            p.graph.connections[chain[1]] = {split.instanceId, "b", b.destinationId, b.destinationPort, PortKind::audio};
            p.graph.connections.push_back({end.first, end.second, split.instanceId, "in", PortKind::audio});
            if (!p.modules.empty()) p.modules.push_back({split.instanceId, split.typeId});
            p.graph.nodes.push_back(std::move(split));
            changed = true;
            break;
        }
    }
    return ok;
}
// Lays the rig out on tracks from its wiring alone: each input's signal on a track (pair 0
// first), a Split's B on the track below between the Split and its Merge, a run past twelve cells
// on into the next free track; modules with no cable parked on free tracks. Empty when the wiring
// does not fit.
std::optional<TrackLayout> layoutFromWiring(const RigPreset &p) {
    const auto &g = p.graph;
    const auto ends = interfaceEnds(g);
    std::map<std::pair<std::string, std::string>, const Connection *> next;
    std::set<std::string> fed;
    for (const auto &c : g.connections) {
        if (samePlumbing(ends, c)) continue;
        const auto *d = find(g, c.destinationId);
        const auto aux = d ? auxPorts(d->typeId) : std::vector<std::string>{};
        if (std::find(aux.begin(), aux.end(), c.destinationPort) != aux.end()) continue;
        if (!next.emplace(std::pair{c.sourceId, c.sourcePort}, &c).second) return std::nullopt;
        fed.insert(c.destinationId);
    }
    TrackLayout l;
    std::array<bool, gridRows> used{};
    std::set<std::string> placed;
    std::map<std::string, std::int32_t> mergeChildEnd; // A Merge's child: the column after its last module.
    const auto outputPair = [&](std::string_view id) -> std::int32_t {
        for (std::int32_t q = 0; q < interfacePairs; ++q) if (ends.out[static_cast<std::size_t>(q)] == id) return q;
        return -1;
    };
    // Runs a track from (node, port) on row, from column; returns the column after it, or -1.
    std::function<std::int32_t(std::pair<std::string, std::string>, std::int32_t, std::int32_t, bool)> run =
        [&](std::pair<std::string, std::string> at, std::int32_t row, std::int32_t column, bool child) -> std::int32_t {
        bool open = false; // A Split on this track whose Merge is still to come.
        for (std::size_t guard = 0; guard < 4 * maxStateItems; ++guard) {
            const auto it = next.find(at);
            auto &track = l.rows[static_cast<std::size_t>(row)];
            if (it == next.end()) return column; // The track ends here (sink none).
            const auto &c = *it->second;
            if (const auto q = outputPair(c.destinationId); q >= 0) {
                track.sink = TrackSink::output;
                track.outputPair = q;
                return column;
            }
            const auto *n = find(g, c.destinationId);
            if (!n || placed.contains(n->instanceId)) return -1;
            if (n->typeId == "utility.merge") {
                if (c.destinationPort == "b") {
                    if (!child) return -1;
                    track.sink = TrackSink::merge;
                    mergeChildEnd[n->instanceId] = column;
                    return column;
                }
                const auto childEnd = mergeChildEnd.find(n->instanceId);
                if (childEnd == mergeChildEnd.end()) return -1; // Its B is not from the track below.
                const auto gap = std::max(column, childEnd->second);
                if (gap > gridColumns) return -1;
                track.items.push_back({n->instanceId, true, gap});
                placed.insert(n->instanceId);
                open = false;
                column = gap;
                at = {n->instanceId, "out"};
                continue;
            }
            if (n->typeId == "utility.split") {
                if (open || row + 1 >= gridRows || used[static_cast<std::size_t>(row + 1)] || column > gridColumns) return -1;
                track.items.push_back({n->instanceId, true, column});
                placed.insert(n->instanceId);
                used[static_cast<std::size_t>(row + 1)] = true;
                l.rows[static_cast<std::size_t>(row + 1)].source = TrackSource::split;
                if (run({n->instanceId, "b"}, row + 1, column, true) < 0) return -1;
                open = l.rows[static_cast<std::size_t>(row + 1)].sink == TrackSink::merge;
                at = {n->instanceId, "a"};
                continue;
            }
            if (unplaced(*n)) return -1; // Another interface's own chain in the middle of a track.
            if (column >= gridColumns) { // On into the next free track.
                if (open || child || row + 1 >= gridRows || used[static_cast<std::size_t>(row + 1)]) return -1;
                track.sink = TrackSink::row;
                ++row;
                used[static_cast<std::size_t>(row)] = true;
                l.rows[static_cast<std::size_t>(row)].source = TrackSource::row;
                column = 0;
                continue; // The same cable, from the new track.
            }
            track.items.push_back({n->instanceId, false, column});
            placed.insert(n->instanceId);
            ++column;
            at = {n->instanceId, chainOut(*n)};
        }
        return -1;
    };
    for (std::int32_t pair = 0; pair < interfacePairs; ++pair) {
        const auto &start = ends.in[static_cast<std::size_t>(pair)];
        if (start.empty() || !next.contains({start, "out"})) continue;
        auto row = interfaceRow(g, true, pair);
        if (used[static_cast<std::size_t>(row)]) {
            row = -1;
            for (std::int32_t r = 0; r < gridRows && row < 0; ++r) if (!used[static_cast<std::size_t>(r)]) row = r;
            if (row < 0) return std::nullopt;
        }
        used[static_cast<std::size_t>(row)] = true;
        l.rows[static_cast<std::size_t>(row)].source = TrackSource::input;
        l.rows[static_cast<std::size_t>(row)].inputPair = pair;
        if (run({start, "out"}, row, 0, false) < 0) return std::nullopt;
    }
    // Everything else on the grid is unfed: parked on free tracks, in document order.
    std::int32_t row = 0, column = 0;
    for (const auto &n : g.nodes) {
        if (unplaced(n) || isJunctionNode(n) || placed.contains(n.instanceId)) continue;
        if (fed.contains(n.instanceId) || next.contains({n.instanceId, chainOut(n)})) return std::nullopt; // Wired, but not from an input.
        while (row < gridRows && (used[static_cast<std::size_t>(row)] || column >= gridColumns)) { ++row; column = 0; }
        if (row >= gridRows) return std::nullopt;
        l.rows[static_cast<std::size_t>(row)].items.push_back({n.instanceId, false, column++});
        placed.insert(n.instanceId);
    }
    for (const auto &n : g.nodes)
        if (isJunctionNode(n) && !placed.contains(n.instanceId)) return std::nullopt;
    for (const auto &c : g.connections) {
        const auto *d = find(g, c.destinationId);
        const auto aux = d ? auxPorts(d->typeId) : std::vector<std::string>{};
        if (std::find(aux.begin(), aux.end(), c.destinationPort) != aux.end())
            l.aux.push_back({c.destinationId, c.destinationPort, c.sourceId, c.sourcePort});
    }
    return l;
}
std::multiset<std::tuple<std::string, std::string, std::string, std::string>> wiring(const RigDocument &g) {
    std::multiset<std::tuple<std::string, std::string, std::string, std::string>> out;
    for (const auto &c : g.connections) out.insert({c.sourceId, c.sourcePort, c.destinationId, c.destinationPort});
    return out;
}
} // namespace

CodecResult<RigPreset> normalizeTracks(const RigPreset &p) {
    if (trackLayout(p.graph)) return {p, {}};
    auto work = p;
    spliceShunts(work);
    if (trackLayout(work.graph)) return {std::move(work), {}};
    if (!makeJunctions(work)) return fail<RigPreset>({}, "Three or more cables meet at one point: these older free cables stay as they are");
    const auto layout = layoutFromWiring(work);
    if (!layout) return fail<RigPreset>({}, "These older free cables do not fit on four tracks: they play as they are");
    auto built = buildTracks(work, *layout);
    if (!built) return built;
    // The same cables (the rows only drawn anew): the same sound.
    if (wiring(built.value->graph) != wiring(work.graph))
        return fail<RigPreset>({}, "These older free cables do not fit on four tracks: they play as they are");
    return built;
}

CodecResult<RigPreset> adaptMainBus(const RigPreset &p, std::uint32_t inputs,
                                    std::uint32_t outputs) {
    if (!uniqueIds(p.graph)) return fail<RigPreset>({}, "Duplicate module identity");
    if (inputs < 1 || inputs > 2 || outputs < inputs || outputs > 2)
        return fail<RigPreset>({}, "Unsupported main bus widths");
    // Every output endpoint has its own adaptor, named after its pair.
    std::vector<std::pair<std::string, std::string>> sinks; // Endpoint, adaptor.
    bool main = false;
    for (const auto &n : p.graph.nodes)
        if (n.typeId == "utility.output") {
            if (n.interfaceChannel % 2 != 0 || n.interfaceChannel / 2 >= interfacePairs)
                return fail<RigPreset>(n.instanceId, "Output endpoint is not on an interface pair; adapt manually");
            const auto pair = static_cast<std::int32_t>(n.interfaceChannel / 2);
            for (const auto &[endpoint, adaptor] : sinks)
                if (adaptor == interfaceAdaptorId(pair))
                    return fail<RigPreset>(n.instanceId, "Several output endpoints on one pair; adapt manually");
            main = main || pair == 0;
            sinks.emplace_back(n.instanceId, interfaceAdaptorId(pair));
        }
    if (!main) return fail<RigPreset>({}, "Rig has no output endpoint");
    for (const auto &[endpoint, adaptor] : sinks)
        if (const auto *existing = find(p.graph, adaptor); existing && !isInfrastructureNode(*existing))
            return fail<RigPreset>(adaptor, "Reserved adaptor identity is used by another module");
    auto out = p;
    const bool needAdaptor = inputs != outputs;
    for (const auto &[sinkId, adaptor] : sinks) {
        if (find(out.graph, adaptor)) {
            // Bypass the old adaptor: everything feeding it feeds the output again.
            for (auto &c : out.graph.connections)
                if (c.destinationId == adaptor) {
                    c.destinationId = sinkId;
                    c.destinationPort = "in";
                }
            std::erase_if(out.graph.connections, [&](const Connection &c) { return c.sourceId == adaptor; });
            std::erase_if(out.graph.nodes, [&](const NodeSpec &n) { return n.instanceId == adaptor; });
            std::erase_if(out.modules, [&](const ModuleIdentity &m) { return m.instanceId == adaptor; });
        }
    }
    for (auto &n : out.graph.nodes) n.channels = n.typeId == "utility.output" ? outputs : inputs;
    if (needAdaptor)
        for (const auto &[sinkId, adaptor] : sinks) {
            std::size_t feeding = 0;
            for (const auto &c : out.graph.connections)
                if (c.destinationId == sinkId) ++feeding;
            if (feeding == 0) {
                if (adaptor != interfaceAdaptorId(0)) continue; // An unused extra output: silent.
                return fail<RigPreset>(sinkId, "Output endpoint needs a source to adapt the bus");
            }
            // Several cables into the output are summed there; they are summed in
            // the adaptor instead.
            for (auto &c : out.graph.connections)
                if (c.destinationId == sinkId) {
                    c.destinationId = adaptor;
                    c.destinationPort = "in";
                }
            out.graph.nodes.push_back({adaptor, "utility.mono_to_stereo"});
            out.graph.connections.push_back({adaptor, "out", sinkId, "in", PortKind::audio});
            if (!out.modules.empty()) out.modules.push_back({adaptor, "utility.mono_to_stereo"});
        }
    return {std::move(out), {}};
}

std::string freshInstanceId(const RigDocument &g, std::string_view prefix) {
    std::string candidate(prefix);
    for (unsigned serial = 2; find(g, candidate); ++serial)
        candidate = std::string(prefix) + std::to_string(serial);
    return candidate;
}

} // namespace bessel

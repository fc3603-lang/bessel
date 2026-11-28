#include "bessel/application/graph_edit.hpp"
#include "bessel/modules/effects.hpp"

#include <algorithm>
#include <set>
#include <span>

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
// The audio port a cable leaves (output) or enters: the one named, else the type's first.
std::optional<std::string> portOf(const NodeSpec &n, std::string_view named, bool output) {
    if (portsOf(n.typeId) != Ports::multi) {
        const std::string_view plain = output ? "out" : "in";
        return named.empty() || named == plain ? std::optional<std::string>(plain) : std::nullopt;
    }
    const auto ports = output ? effectPorts(n.typeId).outputs : effectPorts(n.typeId).inputs;
    if (named.empty()) return std::string(ports.front());
    for (const auto port : ports)
        if (port == named) return std::string(port);
    return std::nullopt;
}
// Same port lists: two modules that can take each other's cables.
bool samePorts(std::string_view a, std::string_view b) {
    if (portsOf(a) != portsOf(b)) return false;
    if (portsOf(a) != Ports::multi) return true;
    const auto x = effectPorts(a), y = effectPorts(b);
    return std::equal(x.inputs.begin(), x.inputs.end(), y.inputs.begin(), y.inputs.end()) &&
           std::equal(x.outputs.begin(), x.outputs.end(), y.outputs.begin(), y.outputs.end());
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
constexpr const char *backAlongRow =
    "On one row signal runs left to right: a cable back to the same or an earlier column ends on another row";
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
constexpr const char *loopRefusal = "The cable would feed the signal back into itself";
} // namespace

std::optional<GridCableProblem> gridCableProblem(const RigDocument &g) {
    const auto layout = resolveLayout(g);
    std::map<std::string_view, std::int32_t> cell;
    for (const auto &[id, slot] : layout) cell[id] = slot;
    // Nodes without a cell lie after the grid when a grid node feeds them.
    std::set<std::string_view> after;
    for (bool grew = true; grew;) {
        grew = false;
        for (const auto &c : g.connections)
            if ((cell.contains(c.sourceId) || after.contains(c.sourceId)) && !cell.contains(c.destinationId) &&
                after.insert(c.destinationId).second)
                grew = true;
    }
    const auto column = [&](std::string_view id) -> std::int32_t {
        if (const auto it = cell.find(id); it != cell.end()) return gridColumn(it->second);
        return after.contains(id) ? gridColumns : -1;
    };
    // Empty cell -> the source (and its port: a crossover's Low and High are two signals) whose
    // cable crosses it.
    std::map<std::int32_t, std::pair<std::string_view, std::string_view>> crossing;
    for (const auto &c : g.connections) {
        const auto problem = [&](std::string reason) { return GridCableProblem{c, std::move(reason)}; };
        const auto *source = find(g, c.sourceId), *destination = find(g, c.destinationId);
        if (!source || !destination) return problem("The cable joins a module that is not there");
        if (isJunctionNode(*source) || isJunctionNode(*destination))
            return problem("An older parallel path (Split / Merge) is drawn its own way");
        for (const auto *n : {source, destination})
            if (!unplaced(*n) && layout.at(n->instanceId) < 0) return problem("A module lies beyond the grid");
        const bool fromCell = cell.contains(c.sourceId), toCell = cell.contains(c.destinationId);
        if (!fromCell && !toCell) {
            // From before the grid straight to after it: it runs along the
            // row of its IN marker, so that row must be empty.
            if (column(c.sourceId) < 0 && column(c.destinationId) == gridColumns)
                for (std::int32_t col = 0; col < gridColumns; ++col) {
                    const auto slot = gridSlot(markerRow(g, c.sourceId), col);
                    if (std::any_of(cell.begin(), cell.end(), [&](const auto &e) { return e.second == slot; }))
                        return problem("A cable straight from IN to OUT runs along its IN's row, which must be empty "
                                       "(remove that cable, or use another row)");
                    const auto [it, added] = crossing.try_emplace(slot, std::pair{std::string_view(c.sourceId), std::string_view(c.sourcePort)});
                    if (!added && it->second != std::pair{std::string_view(c.sourceId), std::string_view(c.sourcePort)})
                        return problem("Two cables would run through the same empty cell");
                }
            continue; // Before or after the grid only.
        }
        const auto from = column(c.sourceId), to = column(c.destinationId);
        if (to <= from) {
            // Back to the same or an earlier column: only from one row to another, as one cable
            // in the lane between the rows (it crosses no cell).
            if (fromCell && toCell && gridRow(cell.at(c.sourceId)) != gridRow(cell.at(c.destinationId))) continue;
            return problem(backAlongRow);
        }
        // The row the cable runs along: the source cell's, or from before the
        // grid, the destination's.
        const auto row = gridRow(fromCell ? cell.at(c.sourceId) : cell.at(c.destinationId));
        for (auto col = from + 1; col < to; ++col) {
            const auto slot = gridSlot(row, col);
            if (std::any_of(cell.begin(), cell.end(), [&](const auto &e) { return e.second == slot; }))
                return problem("A cable crosses only empty cells on its row");
            const auto [it, added] = crossing.try_emplace(slot, std::pair{std::string_view(c.sourceId), std::string_view(c.sourcePort)});
            if (!added && it->second != std::pair{std::string_view(c.sourceId), std::string_view(c.sourcePort)})
                return problem("Two cables would run through the same empty cell");
        }
    }
    return std::nullopt;
}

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

CodecResult<RigPreset> swapNodes(const RigPreset &p, std::string_view first,
                                 std::string_view second) {
    if (!uniqueIds(p.graph)) return fail<RigPreset>({}, "Duplicate module identity");
    if (first == second) return fail<RigPreset>(std::string(first), "Choose two different modules");
    const auto *a = find(p.graph, first), *b = find(p.graph, second);
    if (!a) return fail<RigPreset>(std::string(first), "Module not found");
    if (!b) return fail<RigPreset>(std::string(second), "Module not found");
    if (isInfrastructureNode(*a) || isInfrastructureNode(*b))
        return fail<RigPreset>(std::string(isInfrastructureNode(*a) ? first : second),
                               "Interface endpoints cannot be swapped");
    if (!samePorts(a->typeId, b->typeId))
        return fail<RigPreset>(std::string(first),
                               "Split/Merge and single-path modules cannot take each other's place");
    if (a->channels != b->channels)
        return fail<RigPreset>(std::string(first), "Modules have different channel widths");
    auto out = normalizeLayout(p);
    const auto exchange = [&](std::string &id) {
        if (id == first) id = second;
        else if (id == second) id = first;
    };
    for (auto &c : out.graph.connections) {
        exchange(c.sourceId);
        exchange(c.destinationId);
    }
    // Adjacent modules would otherwise leave a self-connection impossible;
    // the bijection maps a->b onto b->a, so only genuine self-loops are invalid.
    for (const auto &c : out.graph.connections)
        if (c.sourceId == c.destinationId)
            return fail<RigPreset>(c.sourceId, "Swap would connect a module to itself");
    std::swap(find(out.graph, first)->layoutSlot, find(out.graph, second)->layoutSlot);
    return {std::move(out), {}};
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

namespace {
bool isShunt(const NodeSpec &n) { return n.typeId == "utility.shunt"; }
// The node a cable to / from a marker attaches to. From the input endpoint:
// the trim after it (stopping there). From the output endpoint: back through
// the adaptor to the output trim, but never to a trim the input endpoint
// feeds (the input trim, while no output trim is there): then the output
// itself.
std::string cableEnd(const RigDocument &g, std::string_view id, bool output) {
    std::string at(id);
    for (int guard = 0; guard < 8; ++guard) {
        const auto *here = find(g, at);
        if (!here || !isInfrastructureNode(*here)) break; // A module or a trim: the end.
        const Connection *only = nullptr;
        std::size_t count = 0;
        for (const auto &c : g.connections)
            if (c.kind == PortKind::audio && (output ? c.destinationId == at : c.sourceId == at)) {
                only = &c;
                ++count;
            }
        const auto *next = count == 1 ? find(g, output ? only->sourceId : only->destinationId) : nullptr;
        if (!next || !(isInfrastructureNode(*next) || isOffGridNode(*next))) break;
        if (output && isOffGridNode(*next) &&
            std::any_of(g.connections.begin(), g.connections.end(), [&](const Connection &c) {
                const auto *from = find(g, c.sourceId);
                return c.destinationId == next->instanceId && from && from->typeId == "utility.input";
            }))
            break;
        at = next->instanceId;
    }
    return at;
}
std::optional<std::string> cableRulesBroken(const RigDocument &g) {
    if (const auto problem = gridCableProblem(g))
        return "This rig's layout does not take drawn cables yet (" + problem->reason + ")";
    return std::nullopt;
}
bool plainEnds(const NodeSpec &n) {
    const auto ports = portsOf(n.typeId);
    return ports == Ports::inOut || ports == Ports::source || ports == Ports::sink || ports == Ports::multi;
}
} // namespace

namespace {
const NodeSpec *nodeAt(const RigDocument &g, std::int32_t slot) {
    for (const auto &n : g.nodes)
        if (!unplaced(n) && n.layoutSlot == slot) return &n;
    return nullptr;
}
// The (source, port) pairs feeding a node.
std::vector<std::pair<std::string_view, std::string_view>> audioSources(const RigDocument &g, std::string_view id) {
    std::vector<std::pair<std::string_view, std::string_view>> sources;
    for (const auto &c : g.connections)
        if (c.kind == PortKind::audio && c.destinationId == id) sources.push_back({c.sourceId, c.sourcePort});
    return sources;
}
bool hasOutput(const RigDocument &g, std::string_view id) {
    return std::any_of(g.connections.begin(), g.connections.end(),
                       [&](const Connection &c) { return c.kind == PortKind::audio && c.sourceId == id; });
}
void removeShunt(RigPreset &p, std::string_view id) {
    const std::string gone(id);
    std::erase_if(p.graph.connections, [&](const Connection &c) { return c.sourceId == gone || c.destinationId == gone; });
    std::erase_if(p.graph.nodes, [&](const NodeSpec &n) { return n.instanceId == gone; });
    std::erase_if(p.modules, [&](const ModuleIdentity &m) { return m.instanceId == gone; });
}
// The drawn cable from -> to (already mapped by cableEnd), leaving from's port fromPort and
// entering to's port toPort: the direct one, or the shortest run of cables through shunts.
// Empty when there is none.
std::vector<Connection> cableRoute(const RigDocument &g, const std::string &from, std::string_view fromPort,
                                   const std::string &to, std::string_view toPort) {
    std::map<std::string, Connection> reachedBy; // Node -> the cable it was first reached by.
    std::vector<std::string> queue{from};
    for (std::size_t i = 0; i < queue.size(); ++i) {
        const auto at = queue[i];
        for (const auto &c : g.connections) {
            if (c.kind != PortKind::audio || c.sourceId != at || c.destinationId == from ||
                reachedBy.contains(c.destinationId) || (at == from && c.sourcePort != fromPort) ||
                (c.destinationId == to && c.destinationPort != toPort))
                continue;
            // Only through shunts that carry this signal alone: one fed from
            // elsewhere too is another path's.
            const auto *next = find(g, c.destinationId);
            if (c.destinationId != to && !(next && isShunt(*next) && audioSources(g, c.destinationId).size() == 1))
                continue;
            reachedBy.emplace(c.destinationId, c);
            if (c.destinationId == to) {
                std::vector<Connection> route;
                for (std::string end = to; end != from; end = reachedBy.at(end).sourceId)
                    route.insert(route.begin(), reachedBy.at(end));
                return route;
            }
            queue.push_back(c.destinationId);
        }
    }
    return {};
}
} // namespace

CodecResult<RigPreset> connectCable(const RigPreset &p, std::string_view fromId, std::string_view toId,
                                    std::int32_t shuntSlot, std::string_view fromPortName,
                                    std::string_view toPortName) {
    if (!uniqueIds(p.graph)) return fail<RigPreset>({}, "Duplicate module identity");
    if (const auto broken = cableRulesBroken(p.graph)) return fail<RigPreset>(std::string(fromId), *broken);
    auto base = normalizeLayout(p);
    const auto from = cableEnd(base.graph, fromId, false);
    const auto *source = find(base.graph, from);
    if (!source || !plainEnds(*source) || portsOf(source->typeId) == Ports::sink)
        return fail<RigPreset>(std::string(fromId), "A cable starts at a module or the input");
    const auto fromPort = portOf(*source, fromPortName, true);
    if (!fromPort) return fail<RigPreset>(std::string(fromId), "That module has no such output");
    const auto channels = source->channels;
    const auto placedCell = [](const NodeSpec &n) { return unplaced(n) ? std::nullopt : std::optional{n.layoutSlot}; };
    const auto fromCell = placedCell(*source);
    // The end: a module or the output, or a new shunt in the empty cell shuntSlot.
    std::string to, toPort = "in";
    std::optional<std::int32_t> toCell;
    if (toId.empty()) {
        if (!validSlot(shuntSlot)) return fail<RigPreset>({}, "Choose an empty cell for the cable");
        if (const auto *taken = nodeAt(base.graph, shuntSlot)) return fail<RigPreset>(taken->instanceId, "That cell is taken");
        to = freshInstanceId(base.graph, "shunt");
        toCell = shuntSlot;
    } else {
        to = cableEnd(base.graph, toId, true);
        const auto *destination = find(base.graph, to);
        if (!destination || !plainEnds(*destination) || portsOf(destination->typeId) == Ports::source)
            return fail<RigPreset>(std::string(toId), "A cable ends at a module or the output");
        if (destination->channels != channels)
            return fail<RigPreset>(to, "The two ends carry different channel counts");
        const auto port = portOf(*destination, toPortName, false);
        if (!port) return fail<RigPreset>(to, "That module has no such input");
        toPort = *port;
        toCell = placedCell(*destination);
        if (!cableRoute(base.graph, from, *fromPort, to, toPort).empty())
            return fail<RigPreset>(to, "These two are already connected");
    }
    for (const auto cell : {fromCell, toCell})
        if (cell && !validSlot(*cell)) return fail<RigPreset>(to, "A module lies beyond the grid");
    // The input side lies before the grid, the output side after it.
    const auto fromColumn = fromCell ? gridColumn(*fromCell) : -1;
    const auto toColumn = toCell ? gridColumn(*toCell) : gridColumns;
    if (toColumn <= fromColumn) {
        // Back to the same or an earlier column: one cable to another row, drawn in the lane
        // between the rows.
        if (!fromCell || !toCell || gridRow(*fromCell) == gridRow(*toCell)) return fail<RigPreset>(to, backAlongRow);
        auto out = base;
        if (toId.empty()) {
            NodeSpec shunt{to, "utility.shunt", channels};
            shunt.layoutSlot = shuntSlot;
            if (!out.modules.empty()) out.modules.push_back({shunt.instanceId, shunt.typeId});
            out.graph.nodes.push_back(std::move(shunt));
        }
        out.graph.connections.push_back({from, *fromPort, to, toPort, PortKind::audio});
        if (feedsBack(out.graph)) return fail<RigPreset>(to, loopRefusal);
        if (const auto problem = gridCableProblem(out.graph)) return fail<RigPreset>(to, problem->reason);
        return {std::move(out), {}};
    }
    // FM9-style: a cable joins neighbouring columns only, so the empty cells
    // between the two ends take shunts. The run goes along the start's row,
    // else the end's, else another; it may follow shunts that already carry
    // the same signal, never ones that carry another.
    std::vector<std::int32_t> rows;
    const auto addRow = [&](std::int32_t row) { if (std::find(rows.begin(), rows.end(), row) == rows.end()) rows.push_back(row); };
    if (fromCell) addRow(gridRow(*fromCell));
    if (toCell) addRow(gridRow(*toCell));
    // An end beside the grid: the row of its IN / OUT marker.
    if (!fromCell) addRow(markerRow(base.graph, from));
    if (!toCell && !toId.empty()) addRow(markerRow(base.graph, to));
    const auto near = rows.front();
    for (std::int32_t step = 0; step < gridRows; ++step)
        for (const auto row : {near - step, near + step})
            if (row >= 0 && row < gridRows) addRow(row);
    std::optional<std::string> refusal;
    for (const auto row : rows) {
        auto out = base;
        const auto addShunt = [&](std::string id, std::int32_t slot) {
            NodeSpec shunt{std::move(id), "utility.shunt", channels};
            shunt.layoutSlot = slot;
            if (!out.modules.empty()) out.modules.push_back({shunt.instanceId, shunt.typeId});
            out.graph.nodes.push_back(std::move(shunt));
        };
        if (toId.empty()) addShunt(to, shuntSlot);
        std::string previous = from, previousPort = *fromPort;
        bool added = false;
        std::optional<std::string> why;
        for (auto column = fromColumn + 1; column < toColumn && !why; ++column) {
            const auto slot = gridSlot(row, column);
            const auto *at = nodeAt(out.graph, slot);
            if (!at) {
                const auto id = freshInstanceId(out.graph, "shunt");
                addShunt(id, slot);
                out.graph.connections.push_back({previous, previousPort, id, "in", PortKind::audio});
                previous = id;
                previousPort = "out";
                added = true;
            } else if (!isShunt(*at)) {
                // Both ends on this row: a module the cable crosses is chained in (a line drawn
                // across modules runs through them): one with no cable yet, or one this cable
                // already feeds that sends nothing on, or only on along this row to its right-hand
                // neighbour (a chain drawn before, followed; else the cable would carry its
                // output). Any other is in the way, as is every module on a row the cable only
                // passes.
                const auto sources = audioSources(out.graph, at->instanceId);
                const auto *right = column + 1 == toColumn && toCell && *toCell == gridSlot(row, column + 1)
                    ? find(out.graph, to) : column + 1 < toColumn ? nodeAt(out.graph, gridSlot(row, column + 1)) : nullptr;
                const bool sends = std::any_of(out.graph.connections.begin(), out.graph.connections.end(),
                    [&](const Connection &c) {
                        return c.kind == PortKind::audio && c.sourceId == at->instanceId &&
                               (!right || c.destinationId != right->instanceId);
                    });
                const bool loose = sources.empty() && !hasOutput(out.graph, at->instanceId);
                const bool fed = sources.size() == 1 && sources.front().first == previous &&
                                 sources.front().second == previousPort && !sends;
                const bool ownRow = fromCell && toCell && row == gridRow(*fromCell) && row == gridRow(*toCell);
                if (ownRow && portsOf(at->typeId) == Ports::inOut && at->channels == channels && (loose || fed)) {
                    if (loose) {
                        out.graph.connections.push_back({previous, previousPort, at->instanceId, "in", PortKind::audio});
                        added = true;
                    }
                    previous = at->instanceId;
                    previousPort = "out";
                } else {
                    why = "A module is in the way; place it elsewhere or draw the cable along another row";
                }
            } else if (const auto sources = audioSources(out.graph, at->instanceId);
                       sources.size() == 1 && sources.front().first == previous && sources.front().second == previousPort) {
                previous = at->instanceId; // Already carries this signal.
                previousPort = "out";
            } else if (sources.empty() && !hasOutput(out.graph, at->instanceId)) {
                out.graph.connections.push_back({previous, previousPort, at->instanceId, "in", PortKind::audio});
                previous = at->instanceId;
                previousPort = "out";
                added = true;
            } else {
                why = "The cable would join another path at a shunt";
            }
        }
        if (!why) {
            const Connection last{previous, previousPort, to, toPort, PortKind::audio};
            if (std::count(out.graph.connections.begin(), out.graph.connections.end(), last) == 0)
                out.graph.connections.push_back(last);
            else if (!added) // Else the new shunts close a broken run. Already drawn: no other row.
                return fail<RigPreset>(to, "These two are already connected");
        }
        if (!why && feedsBack(out.graph)) why = loopRefusal;
        if (!why)
            if (const auto problem = gridCableProblem(out.graph)) why = problem->reason;
        if (!why) return {std::move(out), {}};
        if (!refusal) refusal = std::move(why);
    }
    return fail<RigPreset>(to, *refusal);
}

namespace {
// The ports a cable between two nodes (already mapped by cableEnd) leaves and enters.
std::optional<std::pair<std::string, std::string>> cablePorts(const RigDocument &g, const std::string &from,
                                                              std::string_view fromPort, const std::string &to,
                                                              std::string_view toPort) {
    const auto *a = find(g, from), *b = find(g, to);
    if (!a || !b) return std::nullopt;
    const auto out = portOf(*a, fromPort, true), in = portOf(*b, toPort, false);
    if (!out || !in) return std::nullopt;
    return std::pair{*out, *in};
}
} // namespace

bool cableDrawn(const RigPreset &p, std::string_view fromId, std::string_view toId, std::string_view fromPort,
                std::string_view toPort) {
    const auto g = normalizeLayout(p).graph;
    const auto from = cableEnd(g, fromId, false), to = cableEnd(g, toId, true);
    const auto ports = cablePorts(g, from, fromPort, to, toPort);
    return ports && !cableRoute(g, from, ports->first, to, ports->second).empty();
}

CodecResult<RigPreset> disconnectCable(const RigPreset &p, std::string_view fromId, std::string_view toId,
                                       std::string_view fromPort, std::string_view toPort) {
    if (const auto broken = cableRulesBroken(p.graph)) return fail<RigPreset>(std::string(fromId), *broken);
    auto out = normalizeLayout(p);
    const auto from = cableEnd(out.graph, fromId, false), to = cableEnd(out.graph, toId, true);
    const auto ports = cablePorts(out.graph, from, fromPort, to, toPort);
    if (!ports) return fail<RigPreset>(std::string(fromId), "No such cable");
    const auto route = cableRoute(out.graph, from, ports->first, to, ports->second);
    if (route.empty()) return fail<RigPreset>(std::string(fromId), "No such cable");
    std::erase(out.graph.connections, route.back());
    // Shunts of the run that now lead nowhere go too, back to where it
    // parts from a path that carries on.
    for (auto i = route.size() - 1; i-- > 0;) {
        const auto &id = route[i].destinationId;
        if (hasOutput(out.graph, id)) break;
        removeShunt(out, id);
    }
    for (const auto &end : {from, to}) {
        const auto *n = find(out.graph, end);
        const bool loose = n && isShunt(*n) &&
            std::none_of(out.graph.connections.begin(), out.graph.connections.end(),
                         [&](const Connection &c) { return c.sourceId == end || c.destinationId == end; });
        if (loose) removeShunt(out, end);
    }
    return {std::move(out), {}};
}

CodecResult<RigPreset> drawCable(const RigPreset &p, std::string_view from, std::string_view to,
                                 std::int32_t shuntSlot, std::string_view fromPort, std::string_view toPort) {
    if (!to.empty() && cableDrawn(p, from, to, fromPort, toPort)) return disconnectCable(p, from, to, fromPort, toPort);
    return connectCable(p, from, to, shuntSlot, fromPort, toPort);
}

namespace {
// Columns and rows of cable ends as the grid rules see them: a cell's, or before (-1) /
// after (gridColumns) the grid on its IN / OUT marker's row.
struct Places {
    const RigDocument &g;
    std::map<std::string_view, std::int32_t> cell;
    std::set<std::string_view> after;
    explicit Places(const RigDocument &doc) : g(doc) {
        // Where the editor draws them (resolveLayout), not raw stored cells.
        const auto layout = resolveLayout(g);
        for (const auto &n : g.nodes)
            if (const auto it = layout.find(n.instanceId); !unplaced(n) && it != layout.end() && validSlot(it->second))
                cell[n.instanceId] = it->second;
        // The output side: what grid nodes feed, and always the outputs and what leads into them
        // off the grid (adaptor, output level), back to but not including the node the input
        // feeds (the input level), so IN straight to OUT on an empty row runs across it.
        for (const auto &n : g.nodes) {
            if (n.typeId != "utility.output") continue;
            std::string at = n.instanceId;
            for (int guard = 0; guard < 8; ++guard) {
                after.insert(find(g, at)->instanceId);
                const Connection *only = nullptr;
                std::size_t count = 0;
                for (const auto &c : g.connections)
                    if (c.kind == PortKind::audio && c.destinationId == at) { only = &c; ++count; }
                const auto *from = count == 1 ? find(g, only->sourceId) : nullptr;
                if (!from || !unplaced(*from) || from->typeId == "utility.input") break;
                const bool inputLevel = std::any_of(g.connections.begin(), g.connections.end(), [&](const Connection &c) {
                    const auto *source = find(g, c.sourceId);
                    return c.destinationId == from->instanceId && source && source->typeId == "utility.input";
                });
                if (inputLevel) break;
                at = from->instanceId;
            }
        }
        for (bool grew = true; grew;) {
            grew = false;
            for (const auto &c : g.connections)
                if ((cell.contains(c.sourceId) || after.contains(c.sourceId)) && !cell.contains(c.destinationId) &&
                    after.insert(c.destinationId).second)
                    grew = true;
        }
    }
    std::int32_t slot(const NodeSpec &n) const { return cell.at(n.instanceId); }
    std::int32_t column(std::string_view id) const {
        if (const auto it = cell.find(id); it != cell.end()) return gridColumn(it->second);
        return after.contains(id) ? gridColumns : -1;
    }
    std::int32_t row(std::string_view id) const {
        if (const auto it = cell.find(id); it != cell.end()) return gridRow(it->second);
        return markerRow(g, id);
    }
    // The row a cable runs along (from IN, its destination's; IN straight to OUT, IN's).
    std::int32_t runRow(const Connection &c) const {
        return cell.contains(c.sourceId) || !cell.contains(c.destinationId) ? row(c.sourceId) : row(c.destinationId);
    }
    // Whether the cable runs left to right along row through gap (between column gap - 1
    // and gap): its own row's cables only, not one that steps onto row from another.
    bool crosses(const Connection &c, std::int32_t row, std::int32_t gap) const {
        if (c.kind != PortKind::audio) return false;
        const auto from = column(c.sourceId), to = column(c.destinationId);
        if (to <= from || runRow(c) != row || gap <= from || gap > to) return false;
        return gap < to || this->row(c.destinationId) == row;
    }
    // The first (or last) placed node of row, by column.
    const NodeSpec *end(std::int32_t row, bool first) const {
        const NodeSpec *best = nullptr;
        for (const auto &n : g.nodes) {
            const auto it = cell.find(n.instanceId);
            if (it == cell.end() || gridRow(it->second) != row) continue;
            if (!best || (first ? gridColumn(it->second) < gridColumn(slot(*best))
                                : gridColumn(it->second) > gridColumn(slot(*best))))
                best = &n;
        }
        return best;
    }
    // The cables of row's Split (into its first node's first input) or Merge (out of its last
    // node's first output). Another row's Merge into this first node (or Split from this last
    // node) is that row's, not this one's, unless it is the only cable there.
    std::vector<Connection> endCables(std::int32_t row, bool split) const {
        const auto *n = end(row, split);
        if (!n) return {};
        const auto port = portOf(*n, {}, !split);
        std::vector<Connection> all, own;
        for (const auto &c : g.connections)
            if (c.kind == PortKind::audio && port &&
                (split ? c.destinationId == n->instanceId && c.destinationPort == *port
                       : c.sourceId == n->instanceId && c.sourcePort == *port))
                all.push_back(c);
        for (const auto &c : all) {
            const auto &other = split ? c.sourceId : c.destinationId;
            const auto *o = find(g, other);
            const bool othersEnd = o && cell.contains(other) && gridRow(cell.at(other)) != row &&
                                   end(gridRow(cell.at(other)), !split) == o;
            if (!othersEnd) own.push_back(c);
        }
        return own.empty() && all.size() == 1 ? all : own;
    }
    std::optional<PathJoint> joint(std::int32_t row, bool split) const {
        const auto cables = endCables(row, split);
        if (cables.size() != 1) return std::nullopt;
        const auto *n = end(row, split);
        const auto &other = split ? cables.front().sourceId : cables.front().destinationId;
        const auto otherRow = this->row(other);
        if (otherRow == row) return std::nullopt;
        // Where the cable leaves (joins) the other row: a forward cable steps rows in the gap
        // before the path's node (into OUT, after the last column); one back to an earlier
        // column leaves its source on the right, or enters its destination from the left.
        const auto own = gridColumn(slot(*n)), at = column(other);
        return PathJoint{otherRow, split ? (at < 0 ? 0 : std::max(at + 1, own)) : at};
    }
};
} // namespace

std::vector<GridPath> gridPaths(const RigDocument &g) {
    if (gridCableProblem(g)) return {};
    const Places places(g);
    std::vector<GridPath> paths;
    for (std::int32_t row = 0; row < gridRows; ++row) {
        GridPath path;
        path.row = row;
        for (std::int32_t gap = 0; gap <= gridColumns; ++gap)
            if (std::any_of(g.connections.begin(), g.connections.end(),
                            [&](const Connection &c) { return places.crosses(c, row, gap); }))
                path.points.push_back(gap);
        if (const auto *first = places.end(row, true)) {
            path.first = gridColumn(places.slot(*first));
            path.last = gridColumn(places.slot(*places.end(row, false)));
            path.split = places.joint(row, true);
            path.merge = places.joint(row, false);
        }
        if (path.first >= 0 || !path.points.empty()) paths.push_back(std::move(path));
    }
    return paths;
}

CodecResult<RigPreset> joinPath(const RigPreset &p, std::int32_t row, bool split, std::int32_t targetRow,
                                std::int32_t gap) {
    if (!uniqueIds(p.graph)) return fail<RigPreset>({}, "Duplicate module identity");
    if (const auto broken = cableRulesBroken(p.graph)) return fail<RigPreset>({}, *broken);
    if (row < 0 || row >= gridRows || targetRow < 0 || targetRow >= gridRows || gap < 0 || gap > gridColumns)
        return fail<RigPreset>({}, "No such row or point");
    if (std::abs(targetRow - row) > 1)
        return fail<RigPreset>({}, "Split and Merge join neighbouring rows only");
    auto out = normalizeLayout(p);
    {
        const Places before(out.graph);
        if (!before.end(row, true)) return fail<RigPreset>({}, "This row holds no module");
        const auto joint = before.joint(row, split);
        if (targetRow != row && joint && joint->row == targetRow && joint->gap == gap)
            return fail<RigPreset>({}, split ? "The Split is already there" : "The Merge is already there");
    }
    const auto audioInto = [&](std::string_view id) {
        return std::any_of(out.graph.connections.begin(), out.graph.connections.end(),
                           [&](const Connection &c) { return c.kind == PortKind::audio && c.destinationId == id; });
    };
    const auto shuntAt = [&](const NodeSpec *n) { return n && isShunt(*n); };
    // The path's old cable at this end goes (only its own: another row's Split or Merge on
    // the same node stays), with the shunts that then carry nothing: back (on) along the old
    // cable, and the unfed (unused) shunts before the path's first module (after its last).
    {
        const auto gone = Places(out.graph).endCables(row, split);
        if (gone.size() > 1)
            return fail<RigPreset>({}, split ? "This row's first module takes several cables; remove the extra ones first"
                                             : "This row's last module sends several cables; remove the extra ones first");
        std::vector<std::string> others;
        for (const auto &c : gone) {
            others.push_back(split ? c.sourceId : c.destinationId);
            std::erase(out.graph.connections, c);
        }
        for (std::size_t i = 0; i < others.size(); ++i) {
            const auto other = others[i];
            if (!shuntAt(find(out.graph, other)) || (split ? hasOutput(out.graph, other) : audioInto(other))) continue;
            for (const auto &c : out.graph.connections)
                if (c.kind == PortKind::audio && (split ? c.destinationId : c.sourceId) == other)
                    others.push_back(split ? c.sourceId : c.destinationId);
            removeShunt(out, other);
        }
        for (int guard = 0; guard < gridColumns; ++guard) {
            const auto *n = Places(out.graph).end(row, split);
            if (!shuntAt(n) || (split ? audioInto(n->instanceId) : hasOutput(out.graph, n->instanceId))) break;
            std::size_t links = 0;
            for (const auto &c : out.graph.connections)
                if (c.kind == PortKind::audio && (split ? c.sourceId : c.destinationId) == n->instanceId) ++links;
            if (links > 1) break;
            removeShunt(out, n->instanceId);
        }
    }
    const auto finish = [&](RigPreset done) -> CodecResult<RigPreset> {
        if (feedsBack(done.graph)) return fail<RigPreset>({}, "That would feed the signal back into itself");
        if (const auto problem = gridCableProblem(done.graph))
            return fail<RigPreset>(problem->cable.sourceId, "That point cannot take it (" + problem->reason + ")");
        return {std::move(done), {}};
    };
    const Places places(out.graph);
    const auto *end = places.end(row, split);
    if (!end) return fail<RigPreset>({}, "This row holds no module");
    const std::string endId = end->instanceId;
    const auto endColumn = gridColumn(end->layoutSlot);
    const auto channels = end->channels;
    const auto endPort = portOf(*end, {}, !split);
    if (!endPort) return fail<RigPreset>(endId, split ? "This row's first module takes no input" : "This row's last module has no output");
    if (targetRow == row) {
        // Back to the row's own IN (OUT) marker, where that row has one; else unconnected.
        const auto marker = std::find_if(out.graph.nodes.begin(), out.graph.nodes.end(), [&](const NodeSpec &n) {
            return n.typeId == (split ? "utility.input" : "utility.output") &&
                   interfaceRow(out.graph, split, static_cast<std::int32_t>(n.interfaceChannel / 2)) == row;
        });
        if (marker != out.graph.nodes.end()) {
            const auto endpoint = marker->instanceId;
            auto joined = split ? connectCable(out, endpoint, endId) : connectCable(out, endId, endpoint);
            if (!joined) return joined;
            return finish(std::move(*joined.value));
        }
        return finish(std::move(out));
    }
    // The other row's own cable at the point.
    const Connection *through = nullptr;
    for (const auto &c : out.graph.connections)
        if (places.crosses(c, targetRow, gap)) {
            if (through && (through->sourceId != c.sourceId || through->sourcePort != c.sourcePort))
                return fail<RigPreset>({}, "Several signals run through that point");
            if (!through || places.row(c.destinationId) == targetRow) through = &c;
        }
    if (!through) return fail<RigPreset>({}, "Nothing runs through that point on that row");
    const auto edge = *through;
    const auto *signal = find(out.graph, edge.sourceId);
    if (!signal || signal->channels != channels) return fail<RigPreset>(endId, "The two rows carry different channel counts");
    const auto place = [&](std::int32_t onRow, std::int32_t column) {
        NodeSpec shunt{freshInstanceId(out.graph, "shunt"), "utility.shunt", channels};
        shunt.layoutSlot = gridSlot(onRow, column);
        const auto id = shunt.instanceId;
        if (!out.modules.empty()) out.modules.push_back({id, shunt.typeId});
        out.graph.nodes.push_back(std::move(shunt));
        return id;
    };
    // The node on the other row right before the point (Split) or right after it (Merge):
    // the cable's own end there, else a new shunt in the crossed cell, so the joining
    // cable leaves (meets) that row exactly at the point.
    const auto from = places.column(edge.sourceId), to = places.column(edge.destinationId);
    std::string at = split ? edge.sourceId : edge.destinationId, atPort = split ? edge.sourcePort : edge.destinationPort;
    if (split ? from < gap - 1 : gap < to) {
        const auto id = place(targetRow, split ? gap - 1 : gap);
        std::erase(out.graph.connections, edge);
        out.graph.connections.push_back({edge.sourceId, edge.sourcePort, id, "in", PortKind::audio});
        out.graph.connections.push_back({id, "out", edge.destinationId, edge.destinationPort, PortKind::audio});
        at = id;
        atPort = split ? "out" : "in";
    }
    // On this row the empty cells between the point and the path's end take shunts. A
    // Split point past the first module, or a Merge point before the last, is one cable
    // back in the lane between the rows.
    std::string previous = split ? at : endId, previousPort = split ? atPort : *endPort;
    const auto link = [&](const std::string &next, const std::string &nextPort) {
        out.graph.connections.push_back({previous, previousPort, next, nextPort, PortKind::audio});
        previous = next;
        previousPort = "out";
    };
    if (split) {
        for (auto column = gap; column < endColumn; ++column) link(place(row, column), "in");
        link(endId, *endPort);
    } else {
        for (auto column = endColumn + 1; column < gap; ++column) link(place(row, column), "in");
        link(at, atPort);
    }
    return finish(std::move(out));
}

CodecResult<RigPreset> assignInterfaceRow(const RigPreset &p, bool input, std::int32_t row, std::int32_t pair) {
    if (row < 0 || row >= gridRows || pair < 0 || pair >= interfacePairs)
        return fail<RigPreset>({}, "No such row or interface");
    auto out = p;
    auto &rows = input ? out.graph.inputRows : out.graph.outputRows;
    const auto other = interfacePairAt(p.graph, input, row);
    if (other == pair) return fail<RigPreset>({}, "That interface is already drawn beside that row");
    std::swap(rows[static_cast<std::size_t>(pair)], rows[static_cast<std::size_t>(other)]);
    // A rig whose cables follow the grid rules keeps following them.
    if (!gridCableProblem(p.graph))
        if (const auto problem = gridCableProblem(out.graph))
            return fail<RigPreset>(problem->cable.sourceId, "On that row a cable would break the grid rules: " + problem->reason);
    return {std::move(out), {}};
}

CodecResult<RigPreset> placeUnconnected(const RigPreset &p, NodeSpec node, std::optional<AssetReference> asset) {
    if (!uniqueIds(p.graph)) return fail<RigPreset>({}, "Duplicate module identity");
    if (const auto broken = cableRulesBroken(p.graph)) return fail<RigPreset>(node.instanceId, *broken);
    // Modules with several ports (routing) are placed this way too, then wired by drawing.
    if (node.instanceId.empty() || find(p.graph, node.instanceId) ||
        (portsOf(node.typeId) != Ports::inOut && portsOf(node.typeId) != Ports::multi))
        return fail<RigPreset>(node.instanceId, "The new module needs a fresh identity and plain ports");
    if (!validSlot(node.layoutSlot)) return fail<RigPreset>(node.instanceId, "Grid position out of range");
    auto out = normalizeLayout(p);
    if (const auto *taken = nodeAt(out.graph, node.layoutSlot)) return fail<RigPreset>(taken->instanceId, "That cell is taken");
    if (!out.modules.empty()) out.modules.push_back({node.instanceId, node.typeId});
    if (asset) {
        asset->nodeId = node.instanceId;
        out.assets.push_back(std::move(*asset));
    }
    out.graph.nodes.push_back(std::move(node));
    if (const auto problem = gridCableProblem(out.graph)) return fail<RigPreset>(problem->cable.destinationId, problem->reason);
    return {std::move(out), {}};
}

CodecResult<RigPreset> replaceKeepingCables(const RigPreset &p, std::string_view id, NodeSpec replacement,
                                            std::optional<AssetReference> asset) {
    if (const auto broken = cableRulesBroken(p.graph)) return fail<RigPreset>(std::string(id), *broken);
    const auto *node = find(p.graph, id);
    if (!node) return fail<RigPreset>(std::string(id), "Module not found");
    if (unplaced(*node)) return fail<RigPreset>(std::string(id), "Only a module on the grid can be replaced this way");
    const bool keep = !replacement.typeId.empty();
    // A module with the same ports takes every cable as it is; a shunt (removing a module with
    // several ports) takes them all on its one input and output, as the signal they carry.
    const bool sameShape = keep && samePorts(node->typeId, replacement.typeId);
    const bool toShunt = keep && isShunt(replacement);
    for (const auto &c : p.graph.connections)
        if ((c.sourceId == id && (c.kind != PortKind::audio || (c.sourcePort != "out" && !sameShape && !toShunt))) ||
            (c.destinationId == id && (c.kind != PortKind::audio || (c.destinationPort != "in" && !sameShape && !toShunt))))
            return fail<RigPreset>(std::string(id), "Module has other ports; reconnect it manually");
    if (keep && (replacement.instanceId.empty() ||
                 (replacement.instanceId != id && find(p.graph, replacement.instanceId)) ||
                 (portsOf(replacement.typeId) != Ports::inOut && !sameShape)))
        return fail<RigPreset>(replacement.instanceId, "The new module needs a fresh identity and plain ports");
    auto out = normalizeLayout(p);
    replacement.layoutSlot = find(out.graph, id)->layoutSlot;
    const std::string old(id); // id may name the replacement too.
    // A shunt taking a module with several ports carries what its bypass passes, so the rig
    // keeps its level: the cables of its first cabled output (a crossover's Low, else High),
    // and of its first cabled input (a multiplexer's A, else the next) or, for a mixer, all
    // its inputs. The others' cables go, with the shunt runs that then lead nowhere.
    if (toShunt && portsOf(node->typeId) == Ports::multi) {
        const auto firstCabled = [&](std::span<const std::string_view> ports, bool output) -> std::string {
            for (const auto port : ports)
                for (const auto &c : out.graph.connections)
                    if (output ? c.sourceId == old && c.sourcePort == port : c.destinationId == old && c.destinationPort == port)
                        return std::string(port);
            return {};
        };
        const auto ports = effectPorts(node->typeId);
        const auto keepOut = firstCabled(ports.outputs, true);
        const auto keepIn = sumsInputsWhenRemoved(node->typeId) ? std::string{} : firstCabled(ports.inputs, false);
        std::erase_if(out.graph.connections, [&](const Connection &c) {
            return !keepIn.empty() && c.destinationId == old && c.destinationPort != keepIn;
        });
        std::vector<std::string> ends;
        for (const auto &c : out.graph.connections)
            if (c.sourceId == old && c.sourcePort != keepOut) ends.push_back(c.destinationId);
        std::erase_if(out.graph.connections, [&](const Connection &c) { return c.sourceId == old && c.sourcePort != keepOut; });
        for (std::size_t i = 0; i < ends.size(); ++i) {
            const auto *n = find(out.graph, ends[i]);
            if (!n || !isShunt(*n) || !audioSources(out.graph, ends[i]).empty()) continue;
            for (const auto &c : out.graph.connections)
                if (c.sourceId == ends[i]) ends.push_back(c.destinationId);
            removeShunt(out, ends[i]);
        }
    }
    for (auto &c : out.graph.connections) {
        if (c.sourceId == old) { c.sourceId = replacement.instanceId; if (toShunt) c.sourcePort = "out"; }
        if (c.destinationId == old) { c.destinationId = replacement.instanceId; if (toShunt) c.destinationPort = "in"; }
    }
    std::erase_if(out.graph.connections, [](const Connection &c) { return c.sourceId.empty() || c.destinationId.empty(); });
    // Ports folded onto a shunt can make the same cable twice: keep one.
    for (std::size_t i = 0; i < out.graph.connections.size(); ++i)
        for (std::size_t j = out.graph.connections.size(); j-- > i + 1;)
            if (out.graph.connections[j] == out.graph.connections[i])
                out.graph.connections.erase(out.graph.connections.begin() + static_cast<std::ptrdiff_t>(j));
    std::erase_if(out.graph.nodes, [&](const NodeSpec &n) { return n.instanceId == old; });
    std::erase_if(out.modules, [&](const ModuleIdentity &m) { return m.instanceId == id; });
    std::erase_if(out.assets, [&](const AssetReference &a) { return a.nodeId == id; });
    forgetControls(out, id);
    if (keep) {
        if (!out.modules.empty()) out.modules.push_back({replacement.instanceId, replacement.typeId});
        if (asset) {
            asset->nodeId = replacement.instanceId;
            out.assets.push_back(std::move(*asset));
        }
        out.graph.nodes.push_back(std::move(replacement));
    }
    return {std::move(out), {}};
}

CodecResult<RigPreset> removeKeepingCables(const RigPreset &p, std::string_view id) {
    const auto *node = find(p.graph, id);
    const bool cabled = std::any_of(p.graph.connections.begin(), p.graph.connections.end(),
                                    [&](const Connection &c) { return c.sourceId == id || c.destinationId == id; });
    // A shunt goes with its cables; a module with no cable leaves the cell empty.
    if (node && (isShunt(*node) || !cabled)) return replaceKeepingCables(p, id, NodeSpec{});
    NodeSpec shunt{freshInstanceId(p.graph, "shunt"), "utility.shunt", node ? node->channels : 1};
    return replaceKeepingCables(p, id, std::move(shunt));
}

bool usesDrawnCables(const RigDocument &g) {
    std::map<std::string_view, int> in, out;
    for (const auto &c : g.connections)
        if (c.kind == PortKind::audio) {
            ++out[c.sourceId];
            ++in[c.destinationId];
        }
    return std::any_of(g.nodes.begin(), g.nodes.end(), [&](const NodeSpec &n) {
        // A module with no cable at all was placed on its own, FM9-style.
        const bool loose = !unplaced(n) && in[n.instanceId] == 0 && out[n.instanceId] == 0;
        return isShunt(n) || loose || (!isJunctionNode(n) && (in[n.instanceId] > 1 || out[n.instanceId] > 1));
    });
}

std::optional<std::string> cablesBroken(const RigDocument &before, const RigDocument &after) {
    if (!usesDrawnCables(before) && !usesDrawnCables(after)) return std::nullopt; // A plain chain.
    if (gridCableProblem(before)) return std::nullopt; // An older layout: its own rules.
    if (const auto problem = gridCableProblem(after)) return problem->reason;
    return std::nullopt;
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

namespace {
// The single audio connection into / out of a node, or null when it has none
// or several (or a non-audio one).
struct Links {
    const Connection *into{}, *from{};
    bool plain{true};
};
Links linksOf(const RigDocument &g, std::string_view id) {
    Links links;
    for (const auto &c : g.connections) {
        if (c.destinationId == id) {
            if (links.into || c.kind != PortKind::audio) links.plain = false;
            links.into = &c;
        }
        if (c.sourceId == id) {
            if (links.from || c.kind != PortKind::audio) links.plain = false;
            links.from = &c;
        }
    }
    if (!links.into || !links.from) links.plain = false;
    return links;
}
// The serial run holding a module: consecutive plain modules between two
// junctions or endpoints, in signal order. Empty when the module is not in one.
std::vector<std::string> runOf(const RigDocument &g, std::string_view id) {
    const auto plainModule = [&](std::string_view node) {
        const auto *n = find(g, node);
        return n && !unplaced(*n) && linksOf(g, node).plain;
    };
    if (!plainModule(id)) return {};
    std::string head(id);
    for (std::size_t guard = 0; guard < g.nodes.size(); ++guard) {
        const auto &previous = linksOf(g, head).into->sourceId;
        if (!plainModule(previous) || previous == id) break;
        head = previous;
    }
    std::vector<std::string> run{head};
    while (run.size() <= g.nodes.size()) {
        const auto &next = linksOf(g, run.back()).from->destinationId;
        if (!plainModule(next) || std::find(run.begin(), run.end(), next) != run.end()) break;
        run.push_back(next);
    }
    return run;
}
}

CodecResult<RigPreset> orderByLayout(const RigPreset &p, std::string_view id) {
    if (!uniqueIds(p.graph)) return fail<RigPreset>({}, "Duplicate module identity");
    const auto *moved = find(p.graph, id);
    if (!moved) return fail<RigPreset>(std::string(id), "Module not found");
    if (unplaced(*moved))
        return fail<RigPreset>(std::string(id), "Interface endpoints are not placed on the grid");
    auto out = normalizeLayout(p);
    const auto chain = runOf(out.graph, id);
    if (chain.empty()) return {std::move(out), {}};
    const auto key = [&](std::string_view node) {
        const auto slot = find(out.graph, node)->layoutSlot;
        return validSlot(slot) ? std::pair{gridColumn(slot), gridRow(slot)}
                               : std::pair{gridColumns, gridRows}; // Unplaced: last.
    };
    std::vector<std::string> order;
    for (const auto &node : chain)
        if (node != id) order.push_back(node);
    auto position = order.begin();
    while (position != order.end() && !(key(id) < key(*position))) ++position;
    order.insert(position, std::string(id));
    if (order == chain) return {std::move(out), {}};
    // Rewire: the run's outer ends stay, each module keeps its own ports.
    const auto first = *linksOf(out.graph, chain.front()).into;
    const auto last = *linksOf(out.graph, chain.back()).from;
    std::map<std::string, std::pair<std::string, std::string>, std::less<>> ports; // in, out
    for (const auto &node : chain) {
        const auto links = linksOf(out.graph, node);
        ports[node] = {links.into->destinationPort, links.from->sourcePort};
    }
    std::erase_if(out.graph.connections, [&](const Connection &c) {
        return ports.contains(c.destinationId) || ports.contains(c.sourceId);
    });
    out.graph.connections.push_back({first.sourceId, first.sourcePort, order.front(),
                                     ports[order.front()].first, PortKind::audio});
    for (std::size_t i = 1; i < order.size(); ++i)
        out.graph.connections.push_back({order[i - 1], ports[order[i - 1]].second, order[i],
                                         ports[order[i]].first, PortKind::audio});
    out.graph.connections.push_back({order.back(), ports[order.back()].second, last.destinationId,
                                     last.destinationPort, PortKind::audio});
    return {std::move(out), {}};
}

CodecResult<RigPreset> moveNodeToEdge(const RigPreset &p, std::string_view id, const Connection &edge,
                                      std::int32_t slot) {
    if (!uniqueIds(p.graph)) return fail<RigPreset>({}, "Duplicate module identity");
    const auto *module = find(p.graph, id);
    if (!module) return fail<RigPreset>(std::string(id), "Module not found");
    const auto links = linksOf(p.graph, id);
    if (unplaced(*module) || !links.plain)
        return fail<RigPreset>(std::string(id), "Only a module inside a signal path can be moved to another");
    if (edge.kind != PortKind::audio ||
        std::count(p.graph.connections.begin(), p.graph.connections.end(), edge) != 1)
        return fail<RigPreset>(std::string(id), "Connection to move onto was not found");
    if (edge.sourceId == id || edge.destinationId == id)
        return fail<RigPreset>(std::string(id), "The module is already on that connection");
    auto placed = placeNode(p, id, slot); // Validates the cell; layout only.
    if (!placed) return placed;
    auto out = std::move(*placed.value);
    const Connection into = *links.into, from = *links.from;
    const Connection bridge{into.sourceId, into.sourcePort, from.destinationId, from.destinationPort,
                            PortKind::audio};
    if (std::count(p.graph.connections.begin(), p.graph.connections.end(), bridge) != 0)
        return fail<RigPreset>(std::string(id), "Its neighbours are already connected; remove a cable first");
    std::erase_if(out.graph.connections, [&](const Connection &c) { return c == into || c == from; });
    out.graph.connections.push_back({into.sourceId, into.sourcePort, from.destinationId,
                                     from.destinationPort, PortKind::audio});
    std::erase_if(out.graph.connections, [&](const Connection &c) { return c == edge; });
    out.graph.connections.push_back({edge.sourceId, edge.sourcePort, std::string(id),
                                     into.destinationPort, PortKind::audio});
    out.graph.connections.push_back({std::string(id), from.sourcePort, edge.destinationId,
                                     edge.destinationPort, PortKind::audio});
    return {std::move(out), {}};
}

CodecResult<RigPreset> addParallelPath(const RigPreset &p, std::string_view id) {
    if (!uniqueIds(p.graph)) return fail<RigPreset>({}, "Duplicate module identity");
    const auto *module = find(p.graph, id);
    if (!module) return fail<RigPreset>(std::string(id), "Module not found");
    auto out = normalizeLayout(p);
    const auto run = runOf(out.graph, id);
    if (run.empty())
        return fail<RigPreset>(std::string(id), "A parallel path needs a module inside a signal path");
    if (out.graph.nodes.size() + 2 > maxStateItems) return fail<RigPreset>(std::string(id), "Rig is full");
    // Around the one module: the rest of its run stays in series.
    const auto into = *linksOf(out.graph, id).into, from = *linksOf(out.graph, id).from;
    NodeSpec split{freshInstanceId(out.graph, "split"), "utility.split", module->channels};
    NodeSpec merge{freshInstanceId(out.graph, "merge"), "utility.merge", module->channels};
    split.layoutSlot = merge.layoutSlot = -1;
    std::erase_if(out.graph.connections, [&](const Connection &c) { return c == into || c == from; });
    out.graph.connections.push_back({into.sourceId, into.sourcePort, split.instanceId, "in", PortKind::audio});
    out.graph.connections.push_back({split.instanceId, "a", std::string(id), into.destinationPort, PortKind::audio});
    out.graph.connections.push_back({split.instanceId, "b", merge.instanceId, "b", PortKind::audio});
    out.graph.connections.push_back({std::string(id), from.sourcePort, merge.instanceId, "a", PortKind::audio});
    out.graph.connections.push_back({merge.instanceId, "out", from.destinationId, from.destinationPort, PortKind::audio});
    if (!out.modules.empty()) {
        out.modules.push_back({split.instanceId, split.typeId});
        out.modules.push_back({merge.instanceId, merge.typeId});
    }
    out.graph.nodes.push_back(std::move(split));
    out.graph.nodes.push_back(std::move(merge));
    return {std::move(out), {}};
}

CodecResult<RigPreset> removeParallelPath(const RigPreset &p, std::string_view id) {
    if (!uniqueIds(p.graph)) return fail<RigPreset>({}, "Duplicate module identity");
    const auto *start = find(p.graph, id);
    if (!start) return fail<RigPreset>(std::string(id), "Module not found");
    auto out = normalizeLayout(p);
    const auto &g = out.graph;
    // Follows one output of a split through plain modules to the merge it
    // reaches; null when the path forks again or ends elsewhere.
    struct Path {
        const NodeSpec *merge{};
        std::vector<std::string> modules;
        Connection first, last; // Leaving the split; entering the merge.
    };
    const auto follow = [&](const Connection &leaving) {
        Path path;
        path.first = path.last = leaving;
        for (std::size_t guard = 0; guard <= g.nodes.size(); ++guard) {
            const auto *node = find(g, path.last.destinationId);
            if (!node) return Path{};
            if (node->typeId == "utility.merge") { path.merge = node; return path; }
            const auto links = linksOf(g, node->instanceId);
            if (unplaced(*node) || !links.plain) return Path{};
            path.modules.push_back(node->instanceId);
            path.last = *links.from;
        }
        return Path{};
    };
    // The split in question: the junction named, the split feeding the merge
    // named, or the nearest split upstream of the module named.
    const NodeSpec *split = nullptr;
    if (start->typeId == "utility.split") split = start;
    else {
        std::string at(id);
        for (std::size_t guard = 0; guard <= g.nodes.size() && !split; ++guard) {
            const Connection *into = nullptr;
            for (const auto &c : g.connections)
                if (c.destinationId == at && c.kind == PortKind::audio && (!into || c.destinationPort == "a"))
                    into = &c;
            if (!into) break;
            const auto *source = find(g, into->sourceId);
            if (!source || isInfrastructureNode(*source)) break;
            if (source->typeId == "utility.split") split = source;
            at = into->sourceId;
        }
    }
    if (!split) return fail<RigPreset>(std::string(id), "No parallel path here");
    const Connection *into = nullptr, *a = nullptr, *b = nullptr;
    for (const auto &c : g.connections) {
        if (c.destinationId == split->instanceId) into = &c;
        if (c.sourceId == split->instanceId && c.sourcePort == "a") a = &c;
        if (c.sourceId == split->instanceId && c.sourcePort == "b") b = &c;
    }
    if (!into || !a || !b) return fail<RigPreset>(split->instanceId, "Split is not fully connected");
    const auto pathA = follow(*a), pathB = follow(*b);
    if (!pathA.merge || pathA.merge != pathB.merge)
        return fail<RigPreset>(split->instanceId, "The two paths do not meet in one Merge");
    if (!pathA.modules.empty() && !pathB.modules.empty())
        return fail<RigPreset>(split->instanceId, "Remove the modules of one path first");
    const auto &kept = pathA.modules.empty() ? pathB : pathA;
    const Connection *leaving = nullptr;
    for (const auto &c : g.connections)
        if (c.sourceId == kept.merge->instanceId) leaving = &c;
    if (!leaving) return fail<RigPreset>(kept.merge->instanceId, "Merge is not connected onward");
    const std::string splitId = split->instanceId, mergeId = kept.merge->instanceId;
    const Connection entering = *into, onward = *leaving, first = kept.first, last = kept.last;
    const bool direct = kept.modules.empty();
    std::erase_if(out.graph.connections, [&](const Connection &c) {
        return c.sourceId == splitId || c.destinationId == splitId || c.sourceId == mergeId ||
               c.destinationId == mergeId;
    });
    if (direct)
        out.graph.connections.push_back({entering.sourceId, entering.sourcePort, onward.destinationId,
                                         onward.destinationPort, PortKind::audio});
    else {
        out.graph.connections.push_back({entering.sourceId, entering.sourcePort, first.destinationId,
                                         first.destinationPort, PortKind::audio});
        out.graph.connections.push_back({last.sourceId, last.sourcePort, onward.destinationId,
                                         onward.destinationPort, PortKind::audio});
    }
    const auto gone = [&](const auto &n) { return n.instanceId == splitId || n.instanceId == mergeId; };
    std::erase_if(out.graph.nodes, gone);
    std::erase_if(out.modules, gone);
    forgetControls(out, splitId); // The Merge's two levels go with it.
    forgetControls(out, mergeId);
    return {std::move(out), {}};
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

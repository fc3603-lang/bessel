#include "bessel/application/graph_edit.hpp"

#include <algorithm>
#include <set>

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
enum class Ports { inOut, split, merge, source, sink };
Ports portsOf(std::string_view type) {
    if (type == "utility.split") return Ports::split;
    if (type == "utility.merge") return Ports::merge;
    if (type == "utility.input") return Ports::source;
    if (type == "utility.output") return Ports::sink;
    return Ports::inOut;
}
bool validSlot(std::int32_t slot) { return slot >= 0 && slot < gridSlots; }
std::int32_t firstFree(const std::set<std::int32_t> &used, std::int32_t preferred) {
    if (validSlot(preferred)) {
        const auto rowEnd = (preferred / gridColumns + 1) * gridColumns;
        for (auto slot = preferred; slot < rowEnd; ++slot)
            if (!used.contains(slot)) return slot;
    }
    for (std::int32_t slot = 0; slot < gridSlots; ++slot)
        if (!used.contains(slot)) return slot;
    return -1;
}
} // namespace

bool isInfrastructureNode(const NodeSpec &n) {
    return n.typeId == "utility.input" || n.typeId == "utility.output" ||
           (n.instanceId == "convert" && n.typeId == "utility.mono_to_stereo");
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
            if (!isInfrastructureNode(n)) order.push_back(n.instanceId);
            for (const auto &c : g.connections)
                if (c.sourceId == n.instanceId && pending.contains(c.destinationId) &&
                    pending[c.destinationId] > 0)
                    --pending[c.destinationId];
            break; // Restart so document order breaks ties.
        }
    }
    for (const auto &n : g.nodes)
        if (!done.contains(n.instanceId) && !isInfrastructureNode(n))
            order.push_back(n.instanceId);
    return order;
}

std::map<std::string, std::int32_t> resolveLayout(const RigDocument &g) {
    std::map<std::string, std::int32_t> layout;
    std::set<std::int32_t> used;
    bool stored = true, anyNonZero = false;
    std::size_t count = 0;
    for (const auto &n : g.nodes) {
        if (isInfrastructureNode(n)) continue;
        ++count;
        anyNonZero = anyNonZero || n.layoutSlot != 0;
        if (!validSlot(n.layoutSlot) || !used.insert(n.layoutSlot).second) stored = false;
    }
    // Presets written before grid placement existed carry zero everywhere.
    if (stored && anyNonZero) {
        for (const auto &n : g.nodes)
            if (!isInfrastructureNode(n)) layout[n.instanceId] = n.layoutSlot;
        return layout;
    }
    const auto order = signalOrder(g);
    for (std::size_t i = 0; i < order.size(); ++i) {
        std::int32_t slot;
        if (count <= 4) slot = static_cast<std::int32_t>(1 + 2 * i); // Columns 2, 4, 6, 8 of row A.
        else slot = static_cast<std::int32_t>(i);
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
    if (portsOf(a->typeId) != portsOf(b->typeId))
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
        if (!isInfrastructureNode(n)) used.insert(n.layoutSlot);
    if (!validSlot(node.layoutSlot)) {
        const auto *source = find(out.graph, edge.sourceId);
        // Leave one empty column after the source so the wire stays visible.
        const auto preferred = source && !isInfrastructureNode(*source) && validSlot(source->layoutSlot)
            ? std::min(source->layoutSlot + 2, (source->layoutSlot / gridColumns + 1) * gridColumns - 1)
            : 1;
        node.layoutSlot = firstFree(used, preferred);
    }
    if (!validSlot(node.layoutSlot) || used.contains(node.layoutSlot))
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
    const auto position = static_cast<std::size_t>(into - p.graph.connections.data());
    auto out = normalizeLayout(p);
    out.graph.connections[position] = bridge;
    std::erase_if(out.graph.connections,
                  [&](const Connection &c) { return c.sourceId == id || c.destinationId == id; });
    std::erase_if(out.graph.nodes, [&](const NodeSpec &n) { return n.instanceId == id; });
    std::erase_if(out.modules, [&](const ModuleIdentity &m) { return m.instanceId == id; });
    std::erase_if(out.assets, [&](const AssetReference &a) { return a.nodeId == id; });
    const auto erase = [&](auto &values) {
        std::erase_if(values, [&](const auto &v) { return v.address.instanceId == id; });
    };
    // Same ownership rules as deleteNode: parameter values and direct bindings
    // go with the module; Host Slots keep their identity as invalid mappings.
    erase(out.controls.baseValues);
    for (auto &scene : out.controls.scenes) {
        erase(scene.values);
        std::erase_if(scene.bindings, [&](const ControlBinding &b) {
            return b.macroId.empty() && b.target.address.instanceId == id;
        });
    }
    for (auto &macro : out.controls.macros) erase(macro.targets);
    for (auto &stomp : out.controls.stomps) erase(stomp.onValues);
    return {std::move(out), {}};
}

CodecResult<RigPreset> placeNode(const RigPreset &p, std::string_view id, std::int32_t slot) {
    const auto *node = find(p.graph, id);
    if (!node) return fail<RigPreset>(std::string(id), "Module not found");
    if (isInfrastructureNode(*node))
        return fail<RigPreset>(std::string(id), "Interface endpoints are not placed on the grid");
    if (!validSlot(slot)) return fail<RigPreset>(std::string(id), "Grid position out of range");
    auto out = normalizeLayout(p);
    for (const auto &n : out.graph.nodes)
        if (!isInfrastructureNode(n) && n.instanceId != id && n.layoutSlot == slot)
            return fail<RigPreset>(std::string(id), "Grid position is occupied; swap instead");
    find(out.graph, id)->layoutSlot = slot;
    return {std::move(out), {}};
}

CodecResult<RigPreset> orderByLayout(const RigPreset &p, std::string_view id) {
    if (!uniqueIds(p.graph)) return fail<RigPreset>({}, "Duplicate module identity");
    const auto *moved = find(p.graph, id);
    if (!moved) return fail<RigPreset>(std::string(id), "Module not found");
    if (isInfrastructureNode(*moved))
        return fail<RigPreset>(std::string(id), "Interface endpoints are not placed on the grid");
    auto out = normalizeLayout(p);
    // One audio connection into and out of every placeable module, or it is
    // not a serial chain and nothing is rewired.
    std::map<std::string, std::size_t, std::less<>> into, from;
    std::size_t placeable = 0;
    for (const auto &n : out.graph.nodes)
        if (!isInfrastructureNode(n)) ++placeable;
    for (std::size_t i = 0; i < out.graph.connections.size(); ++i) {
        const auto &c = out.graph.connections[i];
        const auto *source = find(out.graph, c.sourceId), *destination = find(out.graph, c.destinationId);
        if (!source || !destination) return {std::move(out), {}};
        if (!isInfrastructureNode(*destination) &&
            (c.kind != PortKind::audio || !into.emplace(c.destinationId, i).second)) return {std::move(out), {}};
        if (!isInfrastructureNode(*source) &&
            (c.kind != PortKind::audio || !from.emplace(c.sourceId, i).second)) return {std::move(out), {}};
    }
    if (into.size() != placeable || from.size() != placeable) return {std::move(out), {}};
    // Walk back to the head of the chain, then forward through all of it.
    std::string head(id);
    for (std::size_t guard = 0; guard <= placeable; ++guard) {
        const auto &previous = out.graph.connections[into.at(head)].sourceId;
        if (isInfrastructureNode(*find(out.graph, previous))) break;
        head = previous;
    }
    std::vector<std::string> chain{head};
    while (chain.size() <= placeable) {
        const auto &next = out.graph.connections[from.at(chain.back())].destinationId;
        if (isInfrastructureNode(*find(out.graph, next))) break;
        chain.push_back(next);
    }
    if (chain.size() != placeable) return {std::move(out), {}};
    const auto key = [&](std::string_view node) {
        const auto slot = find(out.graph, node)->layoutSlot;
        return validSlot(slot) ? std::pair{slot % gridColumns, slot / gridColumns}
                               : std::pair{gridColumns, gridRows}; // Unplaced: last.
    };
    std::vector<std::string> order;
    for (const auto &node : chain)
        if (node != id) order.push_back(node);
    auto position = order.begin();
    while (position != order.end() && !(key(id) < key(*position))) ++position;
    order.insert(position, std::string(id));
    if (order == chain) return {std::move(out), {}};
    // Rewire: the chain's outer ends stay, each module keeps its own ports.
    const auto first = out.graph.connections[into.at(chain.front())];
    const auto last = out.graph.connections[from.at(chain.back())];
    std::map<std::string, std::pair<std::string, std::string>, std::less<>> ports; // in, out
    for (const auto &node : chain)
        ports[node] = {out.graph.connections[into.at(node)].destinationPort,
                       out.graph.connections[from.at(node)].sourcePort};
    std::erase_if(out.graph.connections, [&](const Connection &c) {
        return into.contains(c.destinationId) || from.contains(c.sourceId);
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

CodecResult<RigPreset> adaptMainBus(const RigPreset &p, std::uint32_t inputs,
                                    std::uint32_t outputs) {
    if (!uniqueIds(p.graph)) return fail<RigPreset>({}, "Duplicate module identity");
    if (inputs < 1 || inputs > 2 || outputs < inputs || outputs > 2)
        return fail<RigPreset>({}, "Unsupported main bus widths");
    const NodeSpec *sink = nullptr;
    for (const auto &n : p.graph.nodes)
        if (n.typeId == "utility.output") {
            if (sink) return fail<RigPreset>(n.instanceId, "Several output endpoints; adapt manually");
            sink = &n;
        }
    if (!sink) return fail<RigPreset>({}, "Rig has no output endpoint");
    const auto sinkId = sink->instanceId;
    const auto *existing = find(p.graph, "convert");
    if (existing && !isInfrastructureNode(*existing))
        return fail<RigPreset>("convert", "Reserved adaptor identity is used by another module");
    auto out = p;
    const bool hadAdaptor = existing != nullptr, needAdaptor = inputs != outputs;
    if (hadAdaptor) {
        // Bypass the old adaptor: everything feeding it feeds the output again.
        for (auto &c : out.graph.connections)
            if (c.destinationId == "convert") {
                c.destinationId = sinkId;
                c.destinationPort = "in";
            }
        std::erase_if(out.graph.connections,
                      [](const Connection &c) { return c.sourceId == "convert"; });
        std::erase_if(out.graph.nodes, [](const NodeSpec &n) { return n.instanceId == "convert"; });
        std::erase_if(out.modules, [](const ModuleIdentity &m) { return m.instanceId == "convert"; });
    }
    for (auto &n : out.graph.nodes) n.channels = n.instanceId == sinkId ? outputs : inputs;
    if (needAdaptor) {
        std::size_t feeding = 0;
        for (const auto &c : out.graph.connections)
            if (c.destinationId == sinkId) ++feeding;
        if (feeding != 1)
            return fail<RigPreset>(sinkId, "Output endpoint needs exactly one source to adapt the bus");
        for (auto &c : out.graph.connections)
            if (c.destinationId == sinkId) {
                c.destinationId = "convert";
                c.destinationPort = "in";
            }
        out.graph.nodes.push_back({"convert", "utility.mono_to_stereo"});
        out.graph.connections.push_back({"convert", "out", sinkId, "in", PortKind::audio});
        if (!out.modules.empty()) out.modules.push_back({"convert", "utility.mono_to_stereo"});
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

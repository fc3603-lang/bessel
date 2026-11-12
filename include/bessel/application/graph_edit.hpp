#pragma once

#include "bessel/persistence/state_codec.hpp"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Pure value commands over a RigPreset graph. No asset I/O, DSP preparation or
// platform state: callers validate/compile the returned candidate themselves.
// Failed commands return diagnostics and never modify their input.
namespace bessel {

inline constexpr std::int32_t gridColumns = 8;
inline constexpr std::int32_t gridRows = 4;
inline constexpr std::int32_t gridSlots = gridColumns * gridRows;

// Interface endpoints and the automatic main-bus adaptor ("convert") are not
// placed on the grid and cannot be targeted by swap/remove/place.
bool isInfrastructureNode(const NodeSpec &);

// Grid slot of every placeable node. Stored slots are used when they are all
// distinct, in range and not the legacy all-zero layout; otherwise every node
// is placed in signal order. Presentation only: never determines signal order.
std::map<std::string, std::int32_t> resolveLayout(const RigDocument &);

// Writes resolveLayout() into the candidate's layoutSlot fields.
RigPreset normalizeLayout(const RigPreset &);

// Placeable nodes in signal (topological) order; ties keep document order.
std::vector<std::string> signalOrder(const RigDocument &);

// Exchanges the graph roles and grid slots of two placeable nodes. Instance
// IDs, parameters, assets and control ownership stay with their module; no
// other node moves. Nodes whose port sets differ cannot take each other's role.
CodecResult<RigPreset> swapNodes(const RigPreset &, std::string_view first,
                                 std::string_view second);

// Splits one existing audio connection into source -> node -> destination.
// node.instanceId must be new; node.layoutSlot < 0 selects the first free slot
// after the source. The node must have plain "in"/"out" ports.
CodecResult<RigPreset> insertNodeOnEdge(const RigPreset &, NodeSpec node, const Connection &edge,
                                        std::optional<AssetReference> asset = std::nullopt);

// Removes a node with exactly one audio input and one audio output connection
// and reconnects its neighbours. Other shapes are rejected, never guessed.
CodecResult<RigPreset> removeNodeBridging(const RigPreset &, std::string_view instanceId);

// Moves a placeable node to an unoccupied grid slot. Layout only.
CodecResult<RigPreset> placeNode(const RigPreset &, std::string_view instanceId,
                                 std::int32_t slot);

// Moves one module along a serial chain to where its grid cell puts it: before
// the first other module that lies in a later column (or lower in the same
// column), else at the end. The other modules keep their order. Only wiring
// changes; identities, parameters, assets and controls stay with the module.
// A graph that is not one serial chain of plain modules is returned unchanged.
CodecResult<RigPreset> orderByLayout(const RigPreset &, std::string_view instanceId);

// Follows a renegotiated main bus: every node takes the input width, the output
// endpoint takes the output width, and the "convert" mono->stereo adaptor is
// inserted or removed on the connections feeding the output. Signal order,
// identities, assets and controls are retained.
CodecResult<RigPreset> adaptMainBus(const RigPreset &, std::uint32_t inputChannels,
                                    std::uint32_t outputChannels);

// A node ID unused by the graph: "<prefix>", then "<prefix>2", "<prefix>3"...
std::string freshInstanceId(const RigDocument &, std::string_view prefix);

} // namespace bessel

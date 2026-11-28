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

inline constexpr std::int32_t gridColumns = 12;
inline constexpr std::int32_t gridRows = 4;
inline constexpr std::int32_t gridSlots = gridColumns * gridRows;

// Stored cell numbers (layoutSlot); columns and rows count from 0. Columns
// 0-7 keep the numbering saved projects and presets already use,
// row * 8 + column; columns 8-11 follow from 32, as 32 + row * 4 +
// (column - 8). So nothing saved before the grid grew changes place. An older
// (8-column) build that opens a rig using columns 8-11 finds an invalid cell
// and lays every module out again in signal order (sound unchanged).
inline constexpr std::int32_t legacyGridColumns = 8;
constexpr std::int32_t gridSlot(std::int32_t row, std::int32_t column) {
    return column < legacyGridColumns ? row * legacyGridColumns + column
                                      : legacyGridColumns * gridRows + row * (gridColumns - legacyGridColumns) +
                                            column - legacyGridColumns;
}
constexpr std::int32_t gridRow(std::int32_t slot) {
    return slot < legacyGridColumns * gridRows ? slot / legacyGridColumns
                                               : (slot - legacyGridColumns * gridRows) / (gridColumns - legacyGridColumns);
}
constexpr std::int32_t gridColumn(std::int32_t slot) {
    return slot < legacyGridColumns * gridRows
        ? slot % legacyGridColumns
        : legacyGridColumns + (slot - legacyGridColumns * gridRows) % (gridColumns - legacyGridColumns);
}

// Interface endpoints and the automatic bus adaptors ("convert", "convert2",
// ...) are not placed on the grid and cannot be targeted by swap/remove/place.
bool isInfrastructureNode(const NodeSpec &);

// Interface pairs: pair n (from 0) is interface channels 2n and 2n + 1, shown
// as IN n+1 / OUT n+1 beside grid row n. Pair 0 is the main bus. Endpoints
// added for the other pairs are named "in2".."in4" / "out2".."out4"; the
// mono-to-stereo adaptor in front of an output is "convert" (pair 0) or
// "convert2".."convert4".
inline constexpr std::int32_t interfacePairs = 4;
std::string interfaceEndpointId(bool input, std::int32_t pair);
// The grid row interface pair's IN / OUT is drawn beside (RigDocument::inputRows / outputRows),
// and the pair drawn beside a row. Every row lookup for a marker goes through these.
std::int32_t interfaceRow(const RigDocument &, bool input, std::int32_t pair);
std::int32_t interfacePairAt(const RigDocument &, bool input, std::int32_t row);
// Draws interface pair beside row: the pair drawn there now takes pair's old row (the two
// swap, with their cables). Refused when a cable would then break the grid rules, or for a
// row or pair out of range. The pair keeps its endpoint, channels and level.
CodecResult<RigPreset> assignInterfaceRow(const RigPreset &, bool input, std::int32_t row, std::int32_t pair);
std::string interfaceAdaptorId(std::int32_t pair);
// The grid row of the IN / OUT marker an unplaced node belongs to: its own
// endpoint's, or that of the endpoint it reaches through unplaced nodes (a
// level trim, an adaptor). 0 when there is none.
std::int32_t markerRow(const RigDocument &, std::string_view id);

// Split and Merge are junctions: part of the graph, drawn where wires fork
// and join, but never placed on the grid.
bool isJunctionNode(const NodeSpec &);

// A module kept off the grid (layoutSlot == offGridSlot): part of the signal
// path and of signalOrder(), with parameters like any module, but it takes no
// cell, is never moved by the layout and ends a serial run. The editor shows
// such modules its own way (the input and output level trims).
inline constexpr std::int32_t offGridSlot = -2;
bool isOffGridNode(const NodeSpec &);

// Grid slot of every placeable node. Stored slots are used when they are all
// distinct, in range and not the legacy all-zero layout; otherwise every node
// is placed in signal order. Presentation only: never determines signal order.
std::map<std::string, std::int32_t> resolveLayout(const RigDocument &);

// Writes resolveLayout() into the candidate's layoutSlot fields.
RigPreset normalizeLayout(const RigPreset &);

// Placeable nodes in signal (topological) order; ties keep document order.
std::vector<std::string> signalOrder(const RigDocument &);

// FM9-style grid cables. A cell is gridColumn(slot), gridRow(slot). A cable mostly runs left to right, from a cell to a cell in a
// later column (see below for cables back to another row): along its own row it crosses only empty cells, then steps to the
// destination's row in the gap just before it (crossing other cables is fine).
// A cable from one row to another may also run back, to the same or an earlier
// column: it is drawn in the lane between the rows and crosses no cell. On one row
// signal always runs left to right. Cables never loop back into themselves.
// Cables from different sources never share an empty cell. The nodes that take
// no cell count as column -1 (before the grid: the input endpoint and input
// trim) or gridColumns (after it), by whether a grid node feeds them; their
// cables run along the grid cell's row, and one straight from before to
// after the grid runs along row A (so row A must be empty). A cell may take several cables (they
// are summed) and feed several. "utility.shunt" carries signal through a cell.
struct GridCableProblem {
    Connection cable;
    std::string reason;
};
// Empty when every cable follows these rules; else the first that does not.
// Rigs with Split / Merge junctions (older parallel paths) are reported too:
// they are drawn their own way, not as grid cables.
std::optional<GridCableProblem> gridCableProblem(const RigDocument &);

// Grid cable edits (FM9-style). Each needs a rig whose cables already follow
// the grid rules (gridCableProblem is empty); older layouts are refused with
// a reason. Every result follows the rules again, or the edit is refused.
//
// Draws a cable from one module to another (or from the input marker, or to
// the output marker, given as any node at that end: an input / output
// endpoint is taken as the trim or adaptor next to it). The end lies in a
// later column, or (on another row) the same or an earlier one, as below. As on the FM9, cables join neighbouring columns only: every
// empty cell between the two ends takes a shunt, along the start's row, else
// the end's, else the nearest other row. Shunts that already carry the same
// signal are followed. With both ends on one row, a module in the way there with no
// cable yet (or one this cable already feeds and that sends nothing on) is chained in: drawn across
// several loose modules, the cable runs through them all. Any other module, or a
// shunt carrying another signal, in the way rules that row out. An end on another
// row in the same or an earlier column takes one direct cable back (no shunts).
// A cable that would feed the signal back into itself is refused. With to empty, the cable ends on a new shunt in the
// empty cell shuntSlot. The same cable twice is refused.
//
// A module with several ports (effectPorts) is wired port by port: fromPort names the output
// the cable leaves, toPort the input it enters; empty takes the module's first ("out" / "in"
// on every other module). A cable is then the same only with the same ports.
CodecResult<RigPreset> connectCable(const RigPreset &, std::string_view from, std::string_view to,
                                    std::int32_t shuntSlot = -1, std::string_view fromPort = {},
                                    std::string_view toPort = {});
// Whether the cable from -> to is drawn: directly, or through shunts only.
bool cableDrawn(const RigPreset &, std::string_view from, std::string_view to, std::string_view fromPort = {},
                std::string_view toPort = {});
// Removes the cable from -> to (endpoints taken as for connectCable), with
// the shunts of its run that then lead nowhere. A shunt left without any
// cable goes too.
CodecResult<RigPreset> disconnectCable(const RigPreset &, std::string_view from, std::string_view to,
                                       std::string_view fromPort = {}, std::string_view toPort = {});
// The editor's gesture: removes the cable when it is drawn, else draws it.
CodecResult<RigPreset> drawCable(const RigPreset &, std::string_view from, std::string_view to,
                                 std::int32_t shuntSlot = -1, std::string_view fromPort = {},
                                 std::string_view toPort = {});
// Paths and their Split / Merge points. Each grid row is a path: from its first placed
// node (a module or shunt, by column) to its last. Its Split is the cable into that first
// node's first input, its Merge the cable out of the last node's first output; another
// row's Merge into that first node (or Split from that last node) is that row's, not this
// one's, unless it is the only cable there. Points
// lie in the gaps of a row: gap g between column g - 1 and column g, 0 right after IN,
// gridColumns right before OUT; a row has a point wherever its own cables run left to
// right (not a cable only stepping onto it from another row).
struct PathJoint {
    std::int32_t row{}, gap{};
    bool operator==(const PathJoint &) const = default;
};
struct GridPath {
    std::int32_t row{};
    std::int32_t first{-1}, last{-1}; // Columns of the first and last node; -1: no node.
    std::vector<std::int32_t> points; // Gaps where the row's own cables run.
    // Where the Split (Merge) joins another row: the path has exactly one such cable and it
    // comes from (goes to) a node on another row. Else on its own row.
    std::optional<PathJoint> split, merge;
    bool operator==(const GridPath &) const = default;
};
// Rows with a node or a point, in row order. Empty for a rig whose cables do not follow
// the grid rules.
std::vector<GridPath> gridPaths(const RigDocument &);
// The editor's Split / Merge drag: row's Split (split true) or Merge goes to the point gap
// of targetRow, a neighbouring row (row +/- 1; any other is refused). A Split there feeds
// the path's first node the signal at that point; a Merge sends the path's last node into
// it, summed. The path's old cable at that end goes (only its own: other rows' joins on the
// same node and the module's other ports stay; with several, the edit is refused), with the shunts left carrying nothing
// (and the unfed shunts before its first module, or unused ones after its last). Empty
// cells between take shunts, so the joining cable leaves (meets) the other row exactly at
// the point; a point past the path's end is one cable back in the lane between the rows.
// targetRow == row takes the end back to the row's own IN (Split) or OUT (Merge), where
// that row has one, else leaves it unconnected. Refused where no single signal of
// targetRow's own runs through the point, where a loop would result, or where the end is
// already there.
CodecResult<RigPreset> joinPath(const RigPreset &, std::int32_t row, bool split, std::int32_t targetRow,
                                std::int32_t gap);
// Places node (a fresh instanceId, plain in/out ports or a module with several ports,
// layoutSlot an empty cell) on the grid with no cable, to be connected by drawing (FM9-style).
// The rig then follows the grid cable rules.
CodecResult<RigPreset> placeUnconnected(const RigPreset &, NodeSpec node,
                                        std::optional<AssetReference> asset = std::nullopt);
// Removes a module and keeps every cable: it becomes a shunt in its cell, so
// the paths through it carry on (FM9's delete). A shunt is removed with its
// cables. The module's identity, assets and controls go.
CodecResult<RigPreset> removeKeepingCables(const RigPreset &, std::string_view id);
// Puts node (a new instanceId, plain in/out ports) in id's cell with every
// cable of id; id's identity, assets and controls go.
CodecResult<RigPreset> replaceKeepingCables(const RigPreset &, std::string_view id, NodeSpec node,
                                            std::optional<AssetReference> asset = std::nullopt);
// Which rules a rig follows. A rig "uses drawn cables" once a module feeds
// or takes several cables, a shunt is placed or a module has no cable at
// all; only those are held to the
// grid cable rules. A plain chain keeps the chain rules (a cell is only where
// a module is drawn; wrapping to the next row is fine), and a rig with Split
// / Merge junctions its own.
bool usesDrawnCables(const RigDocument &);
// Why after breaks the grid cable rules, when it must follow them: before or
// after uses drawn cables and before followed the rules. Else empty.
std::optional<std::string> cablesBroken(const RigDocument &before, const RigDocument &after);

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

// Moves one module along its serial run (the modules between two junctions or
// endpoints) to where its grid cell puts it: before the first other module of
// the run that lies in a later column (or lower in the same column), else at
// the end. The other modules keep their order. Only wiring changes;
// identities, parameters, assets and controls stay with the module. A module
// that is not in a plain serial run is left where it is.
CodecResult<RigPreset> orderByLayout(const RigPreset &, std::string_view instanceId);

// Takes a plain module out of its place (its neighbours are reconnected) and
// inserts it on another existing audio connection, at an empty grid cell.
// Identity, parameters, assets and controls stay with the module. The
// connection must not be one of the module's own.
CodecResult<RigPreset> moveNodeToEdge(const RigPreset &, std::string_view instanceId,
                                      const Connection &edge, std::int32_t slot);

// Gives the serial run that holds a module a second, parallel path: a Split
// before the module and a Merge after it, with the new path a direct
// connection between them (modules are then inserted on it). Both paths are
// summed at unity.
CodecResult<RigPreset> addParallelPath(const RigPreset &, std::string_view instanceId);

// Removes the Split / Merge pair around a module, or the pair a junction
// belongs to, when at least one of its two paths is a direct connection; the
// modules of the other path stay in the chain. With modules on both paths the
// request is refused: nothing is discarded implicitly.
CodecResult<RigPreset> removeParallelPath(const RigPreset &, std::string_view instanceId);

// Follows a renegotiated main bus: every node takes the input width, each
// output endpoint takes the output width, and its mono->stereo adaptor
// (interfaceAdaptorId of its pair) is inserted or removed on the connections
// feeding it; an extra output nothing feeds gets none. Signal order,
// identities, assets and controls are retained.
CodecResult<RigPreset> adaptMainBus(const RigPreset &, std::uint32_t inputChannels,
                                    std::uint32_t outputChannels);

// A node ID unused by the graph: "<prefix>", then "<prefix>2", "<prefix>3"...
std::string freshInstanceId(const RigDocument &, std::string_view prefix);

} // namespace bessel

#pragma once

#include "bessel/persistence/state_codec.hpp"

#include <array>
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

// Split and Merge are junctions: part of the graph, in a gap of a track (junctionSlot), never in a
// cell.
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

// ---------------------------------------------------------------- Tracks (2026-12-01)
// The grid is four tracks (rows A-D) of twelve cells, Quad Cortex style. A track runs left to
// right through its modules (each module's first input and output: "in" / "out" on most); an
// empty cell passes the signal on. A track takes its signal from an input (its IN, drawn beside
// it), from the track above (in series: the track above's end runs on into this one), or from a
// Split on the track above (its B); it sends its end to an output (its OUT, drawn beside it), on
// into the track below, or back into the Merge paired with that Split (its B). A track with no
// input is off: modules on it are parked, with no cable along it.
//
// Split and Merge sit in the gaps between cells (gap g: between column g - 1 and column g; 0
// right after IN, gridColumns right before OUT): a Split on track r sends its A on along r and
// its B down to track r + 1, whose modules lie between the Split and its Merge (or, with no
// Merge, from the Split on: its B then goes to its own OUT). A Merge never lies left of its
// Split. Their gap is kept in layoutSlot (junctionSlot), presentation only, like a module's cell.
//
// Other inputs of a module (a vocoder's modulator, Tone Match's reference, a mixer's B-D) are
// aux inputs: each takes one cable from an input or from any module output (no loop).
//
// Nothing else is stored: the tracks are read from the graph and the places (trackLayout). Every
// command below works on that reading and writes the tracks back (buildTracks); a result that
// would not read back the same, or would loop, is refused.
inline constexpr std::int32_t junctionSlotBase = 1000;
constexpr std::int32_t junctionSlot(std::int32_t row, std::int32_t gap) {
    return junctionSlotBase + row * (gridColumns + 1) + gap;
}
// The track and gap a junction's layoutSlot gives; false when it gives none.
bool junctionPlace(std::int32_t slot, std::int32_t &row, std::int32_t &gap);
// A module type's aux inputs: every input but the first.
std::vector<std::string> auxPorts(std::string_view typeId);

enum class TrackSource : std::uint8_t { none, input, row, split };
enum class TrackSink : std::uint8_t { none, output, row, merge };
struct TrackItem {
    std::string id;
    bool junction{};
    std::int32_t at{}; // A module's column, a junction's gap.
};
struct Track {
    TrackSource source{TrackSource::none};
    std::int32_t inputPair{-1}; // TrackSource::input.
    TrackSink sink{TrackSink::none};
    std::int32_t outputPair{-1}; // TrackSink::output.
    std::vector<TrackItem> items; // In signal order (left to right).
    bool active() const;
};
struct TrackJunction {
    std::string id, partner; // A Split's Merge (empty: none), a Merge's Split.
    bool split{};
    std::int32_t row{}, gap{};
};
struct AuxInput {
    std::string node, port, source, sourcePort;
    friend bool operator==(const AuxInput &, const AuxInput &) = default;
};
struct TrackLayout {
    std::array<Track, gridRows> rows;
    std::vector<TrackJunction> junctions;
    std::vector<AuxInput> aux;
};
// The rig read as tracks, or why it is not (an older free-cable rig: see normalizeTracks).
CodecResult<TrackLayout> trackLayout(const RigDocument &);
// Writes layout into the rig (places and every cable along the tracks; aux inputs as listed).
CodecResult<RigPreset> buildTracks(const RigPreset &, const TrackLayout &layout);
// An older rig (shunts, free cables, the older hidden Split / Merge) as tracks with the same
// sound: shunts with one cable in are spliced out, two cables from one output (into one input)
// become a Split (Merge), and the modules are laid out from the wiring. Refused (the rig then
// plays as it is, and its routing cannot be edited) unless the result has exactly the same
// cables. A rig that already reads as tracks comes back unchanged.
CodecResult<RigPreset> normalizeTracks(const RigPreset &);
// Puts node (a fresh instanceId; layoutSlot an empty cell) on its track at that cell, joined to
// the modules either side (on a track with no input: parked).
CodecResult<RigPreset> addToTrack(const RigPreset &, NodeSpec node, std::optional<AssetReference> asset = std::nullopt);
// Takes a module out of its place (the track closes behind it) and puts it in the empty cell
// slot, on the same or another track. Identity, parameters, assets, controls and aux inputs stay.
CodecResult<RigPreset> moveOnTracks(const RigPreset &, std::string_view id, std::int32_t slot);
// Removes a module: its track closes behind it; its aux inputs, identity, assets and controls go.
CodecResult<RigPreset> removeFromTrack(const RigPreset &, std::string_view id);
// Puts node (a fresh instanceId) in id's place; id's identity, assets and controls go. Aux inputs
// on ports the new module also has stay.
CodecResult<RigPreset> replaceOnTrack(const RigPreset &, std::string_view id, NodeSpec node,
                                      std::optional<AssetReference> asset = std::nullopt);
// A track's input: none (off: the tracks it ran on into go off too), an interface pair (its
// endpoint must be there; one pair feeds one track; an empty track with no end yet also takes the
// OUT of the same number when it is free), or the track above (in series). An empty track that
// sends nowhere is off.
CodecResult<RigPreset> setTrackInput(const RigPreset &, std::int32_t row, TrackSource, std::int32_t pair = -1);
// A track's end: none, an interface pair (endpoint there; one track per output), on into the
// track below (which must be off), or back into its Split's Merge (the track below a Split: the
// Merge comes back). Choosing an output for a track that merged removes the Merge.
CodecResult<RigPreset> setTrackOutput(const RigPreset &, std::int32_t row, TrackSink, std::int32_t pair = -1);
// A Split in gap of track row (on, with an input) to the track below (which must be off; modules
// parked there join it when they lie in range), and its Merge after the track's last module from
// the Split on (or at the track's end).
CodecResult<RigPreset> addSplit(const RigPreset &, std::int32_t row, std::int32_t gap);
// Moves a Split or Merge to another gap of its track (a Merge never left of its Split).
CodecResult<RigPreset> moveJunction(const RigPreset &, std::string_view id, std::int32_t gap);
// Removes a Split (or the Split of a Merge) with its Merge. With modules on the track below:
// keepChildInParent moves them, in order, into empty cells of the track after the parallel
// range's modules (refused when there are too few); discardChild removes them. Never implicit.
enum class SplitRemoval { keepChildInParent, discardChild };
CodecResult<RigPreset> removeSplit(const RigPreset &, std::string_view id, SplitRemoval);
// Feeds aux input port of module id from source: an input endpoint (its pair's signal), or a
// module's output sourcePort (empty: its first). An empty source disconnects it.
CodecResult<RigPreset> setAuxInput(const RigPreset &, std::string_view id, std::string_view port,
                                   std::string_view source, std::string_view sourcePort = {});

// Exchanges the places of two modules (on one or two tracks): each takes the other's cell and
// place in the signal; identities, parameters, assets, controls and aux inputs stay with them.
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

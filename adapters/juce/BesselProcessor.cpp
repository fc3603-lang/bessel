#include "BesselProcessor.hpp"
#include "BesselEditor.hpp"
#include "HostParameter.hpp"
#include "HostState.hpp"
#include "bessel/control/control_runtime.hpp"
#include "bessel/application/graph_edit.hpp"
#include "bessel/assets/prepared_assets.hpp"
#include "bessel/engine/signal_tap.hpp"
#include "bessel/modules/effects.hpp"
#include "bessel/engine/pitch.hpp"
#include "bessel/desktop/host_contract.hpp"
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <tuple>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>
#include <filesystem>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace bessel::desktop {
class EditorPresetSaveSnapshot final {
    friend class BesselProcessor;
    struct Authority {};
    const RigPreset preset_;
    const std::string soundIdentity_, bankRoot_;
    const std::shared_ptr<const Authority> authority_;
    EditorPresetSaveSnapshot(RigPreset preset, std::string identity, std::string root,
                             std::shared_ptr<const Authority> authority)
        : preset_(std::move(preset)), soundIdentity_(std::move(identity)),
          bankRoot_(std::move(root)), authority_(std::move(authority)) {}
    EditorPresetSaveSnapshot(const EditorPresetSaveSnapshot &) = delete;
    EditorPresetSaveSnapshot &operator=(const EditorPresetSaveSnapshot &) = delete;
  public:
    ~EditorPresetSaveSnapshot() = default;
};
static_assert(std::tuple_size_v<decltype(EditorState::inputs)> == interfacePairs);
std::string interfaceLevelId(bool input, std::int32_t pair) {
    if (pair == 0) return input ? inputLevelId : outputLevelId;
    return std::string(input ? "level_in" : "level_out") + std::to_string(pair + 1);
}
namespace {
constexpr std::uint64_t preparing = UINT64_MAX;
// DI audition: what the user set in a host state, as bytes, so two states of the same rig compare
// equal. Left out: the engine's counters (they move at every apply, a host restore's too) and what
// it reads back while running (effective values under a Modifier, a binding's takeover, whether a
// MIDI source is connected), which a restore resets and the audio thread rewrites.
std::string auditionKey(HostState state) {
    if (auto *daw = std::get_if<DawState>(&state.core)) {
        daw->applied.generation = daw->applied.controlRevision = daw->applied.lastSequence = 0;
        for (auto &parameter : daw->applied.state.parameters) {
            parameter.effectiveValue = 0;
            parameter.source = ControlSource::base;
        }
        daw->applied.state.bindings.clear();
        daw->applied.state.sources.clear();
    }
    auto encoded = encodeHostState(state);
    return encoded ? std::move(*encoded.value) : std::string{};
}
using HostWords = std::array<std::uint64_t, hostSlotCount>;
std::atomic<std::uint64_t> nextSaveSnapshotOwner{};
static_assert(std::atomic<float>::is_always_lock_free);
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
std::pair<float, float> measure(const juce::AudioBuffer<float> &audio) noexcept {
    float peak = 0;
    double squares = 0;
    const auto count = static_cast<std::uint64_t>(audio.getNumSamples()) * audio.getNumChannels();
    for (int c = 0; c < audio.getNumChannels(); ++c)
        for (int f = 0; f < audio.getNumSamples(); ++f) {
            const auto value = audio.getSample(c, f);
            if (std::isfinite(value)) {
                peak = std::max(peak, std::abs(value));
                squares += static_cast<double>(value) * value;
            }
        }
    return {peak, count ? static_cast<float>(std::sqrt(squares / count)) : 0.f};
}
RigPreset builtin(BusLayout layout) {
    RigPreset p;
    p.graph.rigId = "bessel.desktop.default";
    p.graph.nodes = {{"in", "utility.input", layout.mainInputs},
                     {"g", "utility.gain", layout.mainInputs},
                     {"out", "utility.output", layout.mainOutputs}};
    p.graph.connections = {{"in", "out", "g", "in"}};
    if (layout.mainInputs != layout.mainOutputs) {
        p.graph.nodes.push_back({"convert", "utility.mono_to_stereo"});
        p.graph.connections.push_back({"g", "out", "convert", "in"});
        p.graph.connections.push_back({"convert", "out", "out", "in"});
    } else
        p.graph.connections.push_back({"g", "out", "out", "in"});
    p.controls.baseValues = {{{"g", "gain"}, 1}};
    p.controls.hostSlots = {{0, {"g", "gain"}, .53125f}};
    return p;
}
// The two level trims are modules of the rig that the editor shows inside the
// IN and OUT markers instead of on the grid.
bool isLevelId(std::string_view id) {
    for (std::int32_t pair = 0; pair < interfacePairs; ++pair)
        if (id == interfaceLevelId(true, pair) || id == interfaceLevelId(false, pair)) return true;
    return false;
}
bool isLevelNode(const NodeSpec &node) { return node.typeId == "utility.gain" && isLevelId(node.instanceId); }
void hideLevels(RigDocument &graph) {
    for (auto &node : graph.nodes)
        if (isLevelNode(node)) node.layoutSlot = offGridSlot;
}
// The input level belongs directly behind the main input. An older document
// may hold it anywhere in a serial run (it used to be a grid module); the next
// edit puts it first. Left alone when it is not a plain in-line module.
void inputLevelFirst(RigDocument &graph) {
    const NodeSpec *input = nullptr;
    for (const auto &node : graph.nodes)
        if (node.typeId == "utility.input" && node.interfaceChannel == 0) input = &node;
    if (!input) return;
    const Connection *fromInput = nullptr, *into = nullptr, *from = nullptr;
    int inputs = 0, intos = 0, froms = 0;
    for (const auto &wire : graph.connections) {
        if (wire.kind != PortKind::audio) continue;
        if (wire.sourceId == input->instanceId) { fromInput = &wire; ++inputs; }
        if (wire.destinationId == inputLevelId) { into = &wire; ++intos; }
        if (wire.sourceId == inputLevelId) { from = &wire; ++froms; }
    }
    if (inputs != 1 || intos != 1 || froms != 1 || into == fromInput) return;
    const Connection bridged{into->sourceId, into->sourcePort, from->destinationId, from->destinationPort,
                             PortKind::audio};
    const Connection first{fromInput->sourceId, fromInput->sourcePort, inputLevelId, "in", PortKind::audio};
    const Connection second{inputLevelId, "out", fromInput->destinationId, fromInput->destinationPort,
                            PortKind::audio};
    std::vector<Connection> wires;
    for (const auto &wire : graph.connections) {
        if (&wire == from) continue;
        if (&wire == into) wires.push_back(bridged);
        else if (&wire == fromInput) { wires.push_back(first); wires.push_back(second); }
        else wires.push_back(wire);
    }
    graph.connections = std::move(wires);
}
bool hasNode(const RigDocument &graph, std::string_view id) {
    return std::any_of(graph.nodes.begin(), graph.nodes.end(),
                       [&](const NodeSpec &n) { return n.instanceId == id; });
}
// Adds the output level trim as the last module before the main output (ahead
// of the bus adaptor, which works at the output width). No-op when present.
void addOutputLevel(RigPreset &candidate, std::uint32_t channels) {
    if (hasNode(candidate.graph, outputLevelId)) return;
    const NodeSpec *output = nullptr;
    for (const auto &node : candidate.graph.nodes)
        if (node.typeId == "utility.output" && node.interfaceChannel == 0) output = &node;
    if (!output) throw std::runtime_error("Rig has no main output");
    const auto into = [&](const std::string &id) -> const Connection * {
        for (const auto &wire : candidate.graph.connections)
            if (wire.kind == PortKind::audio && wire.destinationId == id) return &wire;
        return nullptr;
    };
    const auto *edge = into(output->instanceId);
    if (edge)
        for (const auto &node : candidate.graph.nodes)
            if (node.instanceId == edge->sourceId && isInfrastructureNode(node)) {
                edge = into(node.instanceId);
                break;
            }
    if (!edge) throw std::runtime_error("Main output is not connected");
    const auto target = edge->destinationId;
    if (std::count_if(candidate.graph.connections.begin(), candidate.graph.connections.end(),
                      [&](const Connection &c) { return c.destinationId == target; }) != 1) {
        // Several cables reach the output: the trim takes them all (they are
        // summed there) and feeds the output.
        NodeSpec level{outputLevelId, "utility.gain", channels};
        level.layoutSlot = offGridSlot;
        const auto port = edge->destinationPort;
        for (auto &c : candidate.graph.connections)
            if (c.destinationId == target && c.kind == PortKind::audio) {
                c.destinationId = outputLevelId;
                c.destinationPort = "in";
            }
        candidate.graph.connections.push_back({outputLevelId, "out", target, port, PortKind::audio});
        candidate.graph.nodes.push_back(level);
        if (!candidate.modules.empty()) candidate.modules.push_back({outputLevelId, "utility.gain"});
        return;
    }
    NodeSpec level{outputLevelId, "utility.gain", channels};
    level.layoutSlot = offGridSlot;
    auto inserted = insertNodeOnEdge(candidate, std::move(level), Connection{*edge});
    if (!inserted) throw std::runtime_error("Output level could not be added");
    candidate = std::move(*inserted.value);
}
bool isAmpType(const std::string &type) {
    return type == "amp.nam.lstm" || type == "amp.nam.wavenet";
}
bool needsAsset(const std::string &type) { return isAmpType(type) || type == "cab.ir" || type == "ir.player"; }
// Parameters the editor edits directly. Utility Gain "g" is driven by Host
// Slot 001 instead, so it exposes none here.
std::vector<ParameterDefinition> editableParameters(const NodeSpec &node) {
    if (node.typeId == "utility.gain")
        return node.instanceId == "g" ? std::vector<ParameterDefinition>{}
            : std::vector<ParameterDefinition>{{"gain", "linear", -16, 16, 1, 1, 64, false},
                                               {"bypass", "boolean", 0, 1, 0, 1, 0, true}};
    if (node.typeId == "utility.merge") return mergeParameters();
    return effectParameters(node.typeId);
}
bool acceptsValue(const ParameterDefinition &definition, float value) {
    return std::isfinite(value) && value >= definition.minimum && value <= definition.maximum &&
           (!definition.discrete || std::floor(value) == value);
}
// What the native editor can show and edit: any graph between one main input
// and one main output whose modules all run at the main input width. The
// module set, order and wiring are read from the document, never assumed.
struct RigView {
    bool supported{};
    std::string ampPath, cabPath; // Assets of the modules named "amp" / "cab".
    std::vector<EditorNode> nodes;
    std::vector<EditorJunction> junctions;
    std::string inputId, outputId;
    std::array<EditorInterface, interfacePairs> inputs, outputs;
    // As the editor shows and edits it (graph_edit "Tracks"): the level trims off the grid and an
    // older free-cable rig laid out on tracks with the same cables (normalizeTracks); unchanged,
    // and routingLocked says why, when it does not fit.
    std::vector<Connection> connections;
    std::array<EditorState::Track, gridRows> tracks;
    std::vector<AuxInput> aux;
    std::string routingLocked;
};
// scene: the Scene whose values are current; null means the document's default.
RigView inspectRig(const RigPreset &preset, const ControlDocument &controls, BusLayout layout,
                   const std::string *scene = nullptr) {
    const auto &sceneId = scene ? *scene : controls.defaultScene;
    RigView result;
    const NodeSpec *input = nullptr, *output = nullptr, *gain = nullptr;
    for (const auto &node : preset.graph.nodes) {
        for (const auto &other : preset.graph.nodes)
            if (&other != &node && other.instanceId == node.instanceId) return {};
        if (node.typeId == "utility.input" || node.typeId == "utility.output") {
            // One endpoint per interface pair and direction, at the bus width.
            const bool in = node.typeId == "utility.input";
            const auto pair = node.interfaceChannel / 2;
            if (node.interfaceChannel % 2 != 0 || pair >= interfacePairs ||
                node.channels != (in ? layout.mainInputs : layout.mainOutputs))
                return {};
            auto &marker = (in ? result.inputs : result.outputs)[pair];
            if (!marker.endpointId.empty()) return {};
            marker.endpointId = node.instanceId;
            if (pair == 0) (in ? input : output) = &node;
        } else if (isInfrastructureNode(node)) {
            if (layout.mainInputs == layout.mainOutputs) return {};
        } else if (node.channels != layout.mainInputs) return {};
        if (node.instanceId == "g" && node.typeId == "utility.gain") gain = &node;
    }
    if (!input || !output || !gain) return {};
    result.inputId = input->instanceId;
    result.outputId = output->instanceId;
    for (const bool in : {true, false})
        for (std::int32_t pair = 0; pair < interfacePairs; ++pair) {
            auto &marker = (in ? result.inputs : result.outputs)[pair];
            marker.available = interfaceAvailable(in, pair, layout);
            const auto level = interfaceLevelId(in, pair);
            for (const auto &node : preset.graph.nodes) {
                const bool member = node.instanceId == marker.endpointId ||
                    (node.instanceId == level && isLevelNode(node)) ||
                    (!in && node.instanceId == interfaceAdaptorId(pair) && isInfrastructureNode(node));
                if (member && !marker.endpointId.empty()) marker.members.push_back(node.instanceId);
                if (member && node.instanceId == level) marker.levelId = level;
            }
        }
    // Host Slot 001 always drives Utility Gain. Other slots automate editable
    // module parameters (checked below); a slot whose target has gone is
    // ignored here and released by the processor.
    bool gainSlot = false;
    for (const auto &slot : controls.hostSlots) {
        if (!slot.occupied || slot.slot != 0) continue;
        if (!slot.targetValid || slot.address.instanceId != "g" ||
            slot.address.parameterId != "gain" || gainSlot) return {};
        gainSlot = true;
    }
    if (!gainSlot) return {};
    const auto parametersOf = [&](const NodeSpec &node) {
        std::vector<EditorParameter> parameters;
        const auto &id = node.instanceId;
        for (const auto &definition : editableParameters(node)) {
            // Base value: the document's, else the module default (a Gain
            // module's default is the gain stored on its node, a Merge's levels
            // its stored mix gains).
            float value = definition.defaultValue;
            // A knob's reset point: a Merge's levels go back to its own starting mix (half on one
            // a Split added, unity on an older one), never a +6 dB jump.
            float resetTo = definition.defaultValue;
            if (node.typeId == "utility.gain" && definition.id == "gain") value = node.gain;
            if (node.typeId == "utility.merge" && (definition.id == "level_a" || definition.id == "level_b"))
                value = resetTo = node.mixGains[definition.id == "level_a" ? 0 : 1];
            // The stored value that sounds: the Scene's own, its Channel's or the base value.
            if (const auto stored = storedValue(controls, sceneId, {id, definition.id}, definition.unit)) value = *stored;
            std::int32_t hostSlot = -1;
            for (const auto &slot : controls.hostSlots)
                if (slot.occupied && slot.targetValid && slot.slot != 0 && slot.slot < hostSlotCount &&
                    slot.address.instanceId == id && slot.address.parameterId == definition.id) {
                    hostSlot = static_cast<std::int32_t>(slot.slot);
                    if (const auto mapped = denormalizeParameter(definition, slot.normalizedValue))
                        value = *mapped;
                }
            std::vector<std::string> choices;
            for (const auto choice : effectParameterChoices(node.typeId, definition.id))
                choices.emplace_back(choice);
            EditorParameter shown{definition.id, definition.unit, definition.minimum, definition.maximum,
                                  resetTo, value, definition.discrete,
                                  definition.logarithmic, hostSlot, -1, -1, TakeoverPolicy::pickup, false,
                                  std::move(choices)};
            shown.smoothed = definition.smoothingFrames > 0 && !definition.discrete;
            for (const auto &map : controls.bindings)
                if (map.target.address == ParameterAddress{id, definition.id})
                    if (const auto key = midiCcKey(map.sourceId)) {
                        shown.midiChannel = static_cast<std::int32_t>((key - 1) / 128 + 1);
                        shown.midiController = static_cast<std::int32_t>((key - 1) % 128);
                        shown.midiTakeover = map.takeover;
                        shown.midiMinimum = map.target.minimum;
                        shown.midiMaximum = map.target.maximum;
                        shown.midiCurve = map.target.curveExponent;
                    }
            parameters.push_back(std::move(shown));
        }
        return parameters;
    };
    for (auto *markers : {&result.inputs, &result.outputs})
        for (auto &marker : *markers)
            for (const auto &node : preset.graph.nodes)
                if (!marker.endpointId.empty() && node.instanceId == marker.endpointId) {
                    marker.parameters = parametersOf(node);
                    // A one-channel OUT has no pair to sum: no Stereo / Mono setting shown.
                    if (node.typeId == "utility.output" && node.channels == 1)
                        std::erase_if(marker.parameters, [](const EditorParameter &p) { return p.id == "channel"; });
                }
    RigPreset shown = preset;
    hideLevels(shown.graph);
    if (auto onTracks = normalizeTracks(shown)) shown = std::move(*onTracks.value);
    else result.routingLocked = onTracks.diagnostics.empty() ? std::string("This routing does not fit on tracks")
                                                             : onTracks.diagnostics.front().message;
    const auto &shownGraph = shown.graph;
    // On tracks a module's cell is its place in the signal: shown as stored. An older rig that
    // does not fit is shown laid out as before.
    auto layoutSlots = resolveLayout(shownGraph);
    if (result.routingLocked.empty())
        for (const auto &node : shownGraph.nodes)
            if (layoutSlots.contains(node.instanceId)) layoutSlots[node.instanceId] = node.layoutSlot;
    for (const auto &id : signalOrder(shownGraph)) {
        const auto node = std::find_if(shownGraph.nodes.begin(), shownGraph.nodes.end(),
            [&](const NodeSpec &n) { return n.instanceId == id; });
        const auto slot = layoutSlots.find(id);
        EditorNode shown{id, node->typeId, {}, slot == layoutSlots.end() ? -1 : slot->second, {}};
        shown.parameters = parametersOf(*node);
        for (const auto &set : controls.channels)
            if (set.instanceId == id) shown.channels = static_cast<std::uint32_t>(set.values.size());
        if (const auto chosen = selectedChannel(controls, sceneId, id)) shown.channel = static_cast<std::int32_t>(*chosen);
        shown.sceneIgnore = std::find(controls.sceneIgnore.begin(), controls.sceneIgnore.end(), id) != controls.sceneIgnore.end();
        result.nodes.push_back(std::move(shown));
    }
    result.connections = shownGraph.connections;
    const auto read = trackLayout(shownGraph);
    for (const auto &node : shownGraph.nodes) {
        if (!isJunctionNode(node)) continue;
        EditorJunction junction{node.instanceId, node.typeId == "utility.split"};
        junctionPlace(node.layoutSlot, junction.row, junction.gap);
        if (read)
            for (const auto &j : read.value->junctions)
                if (j.id == node.instanceId) junction.partner = j.partner;
        junction.parameters = parametersOf(node);
        junction.stored = std::any_of(preset.graph.nodes.begin(), preset.graph.nodes.end(),
                                      [&](const NodeSpec &n) { return n.instanceId == node.instanceId; });
        result.junctions.push_back(std::move(junction));
    }
    if (read) {
        for (std::size_t r = 0; r < read.value->rows.size(); ++r) {
            const auto &t = read.value->rows[r];
            result.tracks[r] = {t.source, t.inputPair, t.sink, t.outputPair};
        }
        result.aux = read.value->aux;
    }
    // Every live mapping must be one the editor can show and release; a map
    // onto anything else (another Gain parameter, a second slot on one
    // parameter) is a foreign document and stays unsupported.
    for (const auto &slot : controls.hostSlots) {
        if (!slot.occupied || !slot.targetValid || slot.slot == 0) continue;
        bool shown = false;
        const auto matches = [&](const std::string &id, const std::vector<EditorParameter> &parameters) {
            if (id == slot.address.instanceId)
                for (const auto &parameter : parameters)
                    shown |= parameter.id == slot.address.parameterId &&
                             parameter.hostSlot == static_cast<std::int32_t>(slot.slot);
        };
        for (const auto &node : result.nodes) matches(node.instanceId, node.parameters);
        for (const auto &junction : result.junctions) matches(junction.instanceId, junction.parameters);
        for (const auto &marker : result.inputs) matches(marker.endpointId, marker.parameters);
        for (const auto &marker : result.outputs) matches(marker.endpointId, marker.parameters);
        if (!shown) return {};
    }
    for (const auto &asset : preset.assets) {
        const auto node = std::find_if(result.nodes.begin(), result.nodes.end(),
            [&](const EditorNode &n) { return n.instanceId == asset.nodeId; });
        if (node == result.nodes.end() || !needsAsset(node->typeId) || asset.path.empty()) return {};
        if (!asset.role.empty()) { // A Cab's microphone B.
            if (node->typeId != "cab.ir" || !node->assetPathB.empty()) return {};
            node->assetPathB = asset.path;
            continue;
        }
        if (!node->assetPath.empty()) return {};
        node->assetPath = asset.path;
    }
    for (const auto &node : result.nodes) {
        if (needsAsset(node.typeId) && node.assetPath.empty()) return {};
        if (node.instanceId == "amp" && isAmpType(node.typeId)) result.ampPath = node.assetPath;
        if (node.instanceId == "cab" && node.typeId == "cab.ir") result.cabPath = node.assetPath;
    }
    result.supported = true;
    return result;
}
// Runs publish; if it throws, the tone matches' captures forgotten for it are put back.
template <class Publish> auto keepOnThrow(TapBoard &taps, const TapBoard::ToneMatches &forgotten, Publish &&publish) {
    try {
        return publish();
    } catch (...) {
        taps.keepToneMatches(forgotten);
        throw;
    }
}
// The editor's Scenes: none at all, or exactly editorSceneCount of them named
// sceneId(0..), each holding a value for every editable parameter but buttons (presses).
std::string sceneId(std::size_t index) { return "scene" + std::to_string(index + 1); }
bool nativeControls(const ControlDocument &controls) {
    if (!controls.stomps.empty()) return false;
    if (controls.scenes.empty()) return controls.defaultScene.empty();
    if (controls.scenes.size() != editorSceneCount) return false;
    bool defaulted = false;
    for (std::size_t i = 0; i < editorSceneCount; ++i) {
        if (controls.scenes[i].id != sceneId(i) || !controls.scenes[i].bindings.empty()) return false;
        defaulted |= controls.defaultScene == controls.scenes[i].id;
    }
    return defaulted;
}
// The definition of a parameter of the rig, if it has it.
std::optional<ParameterDefinition> rigParameter(const RigPreset &preset, const ParameterAddress &address) {
    for (const auto &node : preset.graph.nodes)
        if (node.instanceId == address.instanceId)
            for (auto &definition : editableParameters(node))
                if (definition.id == address.parameterId) return definition;
    return std::nullopt;
}
// Whether a Modifier moves the parameter.
bool modulated(const ControlDocument &c, const ParameterAddress &address) {
    for (const auto &m : c.modifiers)
        for (const auto &t : m.targets)
            if (t.address == address) return true;
    return false;
}
// Whether a binding target can be taken as the control runtime takes it: ends inside the
// parameter's range (whole numbers when discrete) and a curve above 0 up to 64.
bool bindableRange(const ParameterDefinition &d, float minimum, float maximum, float curve) {
    const auto inside = [&](float v) {
        return std::isfinite(v) && v >= d.minimum && v <= d.maximum && (!d.discrete || std::trunc(v) == v);
    };
    return inside(minimum) && inside(maximum) && minimum != maximum && std::isfinite(curve) && curve > 0 && curve <= 64;
}
// A Control Map entry whose parameter went with its module (removed, or
// replaced by another type) goes too, so the rig still compiles; so do such macro targets,
// and an entry whose macro has gone.
void dropStaleMaps(RigPreset &preset) {
    auto &c = preset.controls;
    for (auto &macro : c.macros)
        std::erase_if(macro.targets, [&](const BindingTarget &t) { return !rigParameter(preset, t.address); });
    // So do a Modifier's, and a Modifier left with none.
    for (auto &m : c.modifiers)
        std::erase_if(m.targets, [&](const BindingTarget &t) {
            const auto d = rigParameter(preset, t.address);
            return !d || d->discrete || d->smoothingFrames == 0; // Gone, or replaced by another type.
        });
    std::erase_if(c.modifiers, [](const ModifierDefinition &m) { return m.targets.empty(); });
    // A macro left without targets (its modules went) goes too, unless a Scene's own binding
    // (not an editor document) still names it.
    std::erase_if(c.macros, [&](const MacroDefinition &m) {
        if (!m.targets.empty()) return false;
        for (const auto &scene : c.scenes)
            for (const auto &b : scene.bindings)
                if (b.macroId == m.id) return false;
        return true;
    });
    std::erase_if(c.bindings, [&](const ControlBinding &map) {
        if (!map.macroId.empty())
            return std::none_of(c.macros.begin(), c.macros.end(), [&](const MacroDefinition &m) { return m.id == map.macroId; });
        return !rigParameter(preset, map.target.address);
    });
}
// Whether the control runtime can take a document's bindings: a Control Map entry (a macro's
// with each of its targets) is in force in every Scene, so it counts once per Scene, with each
// Scene's own; and the macros' targets together (ControlLimits). Checked before an edit is
// accepted, so it never fails in the job.
bool withinBindingBudget(const ControlDocument &c) {
    const std::size_t limit = ControlLimits{}.maxBindings;
    std::size_t macroTargets = 0;
    const auto fanout = [&](const ControlBinding &b) -> std::size_t {
        if (b.macroId.empty()) return 1;
        for (const auto &m : c.macros)
            if (m.id == b.macroId) return m.targets.size();
        return 0;
    };
    for (const auto &m : c.macros) macroTargets += m.targets.size();
    std::size_t map = 0, own = 0;
    for (const auto &b : c.bindings) map += fanout(b);
    for (const auto &scene : c.scenes)
        for (const auto &b : scene.bindings) own += fanout(b);
    return macroTargets <= limit && own + map * std::max<std::size_t>(1, c.scenes.size()) <= limit;
}
// Keeps every Scene complete after a rig edit: values of modules that are gone
// are dropped, and a parameter no Scene knows yet starts in each of them from
// its base (else default) value. A document without Scenes is left alone.
void completeScenes(RigPreset &preset) {
    for (auto &scene : preset.controls.scenes) {
        std::vector<ParameterValue> values;
        for (const auto &node : preset.graph.nodes)
            for (const auto &definition : editableParameters(node)) {
                // A button (the looper's) is a press, not a setting: no Scene holds one, so a
                // Scene recall never presses it.
                if (definition.unit == "button" || definition.unit == "curve") continue; // Shared by every Scene.
                const ParameterAddress address{node.instanceId, definition.id};
                float value = definition.defaultValue;
                if (node.typeId == "utility.gain" && definition.id == "gain") value = node.gain;
                if (node.typeId == "utility.merge" && (definition.id == "level_a" || definition.id == "level_b"))
                    value = node.mixGains[definition.id == "level_a" ? 0 : 1];
                for (const auto &base : preset.controls.baseValues)
                    if (base.address == address) value = base.value;
                for (const auto &own : scene.values)
                    if (own.address == address) value = own.value;
                values.push_back({address, value});
            }
        scene.values = std::move(values);
    }
}
// A saved frame as a plain preset that opens in the Scene it was left in.
RigPreset currentPreset(const RigPreset &committed, const ControlFrame &frame) {
    auto preset = makePresetForSave(committed, frame);
    if (!frame.state.sceneId.empty()) preset.controls.defaultScene = frame.state.sceneId;
    return preset;
}
// A parameter's unit, from its module's definitions ("" if unknown).
std::string unitOf(const RigPreset &preset, const ParameterAddress &address) {
    for (const auto &node : preset.graph.nodes)
        if (node.instanceId == address.instanceId)
            for (const auto &definition : editableParameters(node))
                if (definition.id == address.parameterId) return definition.unit;
    return {};
}
// Unprepared edits: where the runtime's own edit would go (the current Scene's value, its
// Channel's, or the base value; bessel::storeValue).
void storeValue(RigPreset &preset, const ParameterAddress &address, float value) {
    bessel::storeValue(preset.controls, preset.controls.defaultScene, address, unitOf(preset, address), value);
}
std::optional<BusLayout> nativeLayout(const RigPreset &preset) {
    BusLayout layout;
    bool input = false, output = false;
    for (const auto &node : preset.graph.nodes) {
        if (node.instanceId == "in") { layout.mainInputs = node.channels; input = true; }
        if (node.instanceId == "out") { layout.mainOutputs = node.channels; output = true; }
    }
    if (!input || !output || !isSupported(layout) || !nativeControls(preset.controls) ||
        !inspectRig(preset, preset.controls, layout).supported) return {};
    return layout;
}
struct SelectedAsset {
    AssetReference reference;
    std::string bytes;
};
SelectedAsset readSelectedAsset(const std::string &path, const char *node) {
    if (path.empty() || path.size() > 4096 || path.find('\0') != std::string::npos)
        throw std::runtime_error("Invalid asset path");
    const auto absolute = std::filesystem::absolute(path).lexically_normal();
    // Nonblocking open prevents a FIFO/special-file substitution from blocking
    // this initial picker read. Decode/compile still verifies this exact hash.
    struct File {
        int fd{-1};
        ~File() { if (fd >= 0) ::close(fd); }
    } file{::open(absolute.c_str(), O_RDONLY | O_NONBLOCK)};
    struct stat info{};
    if (file.fd < 0 || ::fstat(file.fd, &info) != 0 || !S_ISREG(info.st_mode))
        throw std::runtime_error("Select a readable regular asset file");
    if (info.st_size < 0 || static_cast<std::uint64_t>(info.st_size) > 16 * 1024 * 1024)
        throw std::runtime_error("Asset exceeds 16 MiB file budget");
    std::string bytes(static_cast<std::size_t>(info.st_size), '\0');
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        const auto count = ::read(file.fd, bytes.data() + offset, bytes.size() - offset);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) throw std::runtime_error("Asset changed or could not be read completely");
        offset += static_cast<std::size_t>(count);
    }
    char extra;
    ssize_t count;
    do { count = ::read(file.fd, &extra, 1); } while (count < 0 && errno == EINTR);
    if (count != 0) throw std::runtime_error("Asset changed while being read");
    auto hash = sha256(bytes);
    return {{node, absolute.string(), std::move(hash)}, std::move(bytes)};
}
std::string ampTypeOf(const std::string &bytes) {
    if (!juce::CharPointer_UTF8::isValidString(bytes.data(), static_cast<int>(bytes.size())))
        throw std::runtime_error("NAM model must contain valid UTF-8 text");
    const auto parsed = juce::JSON::parse(juce::String::fromUTF8(bytes.data(),
        static_cast<int>(bytes.size())));
    const auto architecture = parsed.getProperty("architecture", juce::var{}).toString();
    if (architecture == "LSTM") return "amp.nam.lstm";
    if (architecture == "WaveNet" || architecture == "SlimmableContainer") return "amp.nam.wavenet";
    throw std::runtime_error("Unsupported NAM architecture");
}
BusLayout layoutOf(const juce::AudioProcessor::BusesLayout &buses) {
    // The Standalone's extra buses (IN3-IN4, OUT2-OUT4) are stereo pairs.
    const auto pairs = [&](bool input, int first) {
        std::uint32_t count = 0;
        const auto &list = input ? buses.inputBuses : buses.outputBuses;
        for (int bus = first; bus < list.size(); ++bus) count += buses.getNumChannels(input, bus) == 2;
        return count;
    };
    return {static_cast<std::uint32_t>(buses.getNumChannels(true, 0)),
            static_cast<std::uint32_t>(buses.getNumChannels(false, 0)),
            static_cast<std::uint32_t>(buses.getNumChannels(true, 1)), pairs(true, 2), pairs(false, 1)};
}
const RigPreset &presetOf(const HostState &state) {
    if (auto *p = std::get_if<RigPreset>(&state.core))
        return *p;
    return std::get<DawState>(state.core).committed;
}
RigPreset &presetOf(HostState &state) {
    if (auto *p = std::get_if<RigPreset>(&state.core)) return *p;
    return std::get<DawState>(state.core).committed;
}
const ControlDocument &controlsOf(const HostState &state) {
    if (const auto *daw = std::get_if<DawState>(&state.core)) return daw->applied.document;
    return std::get<RigPreset>(state.core).controls;
}
std::optional<ControlFrame> restoreOf(const HostState &state) {
    if (auto *d = std::get_if<DawState>(&state.core))
        return d->applied;
    return {};
}
std::string diagnostic(const std::vector<Diagnostic> &errors) {
    return errors.empty() ? "preparation rejected" : errors.front().message;
}
// A new blank preset: track A runs from IN 1 to OUT 1 (empty cells pass the signal, so it plays
// at once); tracks B-D are off.
RigPreset blankRig(BusLayout layout) {
    auto p = builtin(layout);
    for (auto &node : p.graph.nodes)
        if (node.instanceId == "g") node.layoutSlot = offGridSlot;
    return p;
}
// Adds the endpoint of an extra interface pair with its level trim (and, for
// an output wider than the modules, its adaptor): the trim is the cable end.
void addInterface(RigPreset &p, bool input, std::int32_t pair, BusLayout layout) {
    const auto endpoint = interfaceEndpointId(input, pair), level = interfaceLevelId(input, pair);
    for (const auto &id : {endpoint, level, interfaceAdaptorId(pair)})
        if (hasNode(p.graph, id)) throw std::runtime_error("The identity " + id + " is already used");
    for (const auto &n : p.graph.nodes)
        if (n.typeId == (input ? "utility.input" : "utility.output") && n.interfaceChannel == 2u * pair)
            throw std::runtime_error("That interface already has an endpoint");
    NodeSpec end{endpoint, input ? "utility.input" : "utility.output", input ? layout.mainInputs : layout.mainOutputs};
    end.interfaceChannel = 2u * static_cast<std::uint32_t>(pair);
    NodeSpec trim{level, "utility.gain", layout.mainInputs};
    trim.layoutSlot = offGridSlot;
    const auto add = [&](NodeSpec node) {
        if (!p.modules.empty()) p.modules.push_back({node.instanceId, node.typeId});
        p.graph.nodes.push_back(std::move(node));
    };
    add(end);
    add(trim);
    if (input) {
        p.graph.connections.push_back({endpoint, "out", level, "in", PortKind::audio});
    } else if (layout.mainInputs != layout.mainOutputs) {
        const auto adaptor = interfaceAdaptorId(pair);
        add({adaptor, "utility.mono_to_stereo"});
        p.graph.connections.push_back({level, "out", adaptor, "in", PortKind::audio});
        p.graph.connections.push_back({adaptor, "out", endpoint, "in", PortKind::audio});
    } else {
        p.graph.connections.push_back({level, "out", endpoint, "in", PortKind::audio});
    }
}
// An endpoint of an extra pair restored without its level trim gets one, so
// cables have it as their end like any other.
void addInterfaceLevel(RigPreset &p, bool input, std::int32_t pair, BusLayout layout) {
    const auto endpoint = interfaceEndpointId(input, pair), level = interfaceLevelId(input, pair);
    if (hasNode(p.graph, level)) return;
    auto target = endpoint;
    if (!input && hasNode(p.graph, interfaceAdaptorId(pair))) target = interfaceAdaptorId(pair);
    for (auto &c : p.graph.connections) {
        if (input && c.sourceId == endpoint) { c.sourceId = level; c.sourcePort = "out"; }
        if (!input && c.destinationId == target) { c.destinationId = level; c.destinationPort = "in"; }
    }
    p.graph.connections.push_back(input ? Connection{endpoint, "out", level, "in", PortKind::audio}
                                        : Connection{level, "out", target, "in", PortKind::audio});
    NodeSpec trim{level, "utility.gain", layout.mainInputs};
    trim.layoutSlot = offGridSlot;
    if (!p.modules.empty()) p.modules.push_back({level, "utility.gain"});
    p.graph.nodes.push_back(std::move(trim));
}
// Extra interface pairs no cable uses any more go again (endpoint, adaptor,
// trim and the trim's values), so a drawn and removed cable leaves no trace.
void dropIdleInterfaces(RigPreset &p) {
    for (std::int32_t pair = 1; pair < interfacePairs; ++pair)
        for (const bool input : {true, false}) {
            const auto endpoint = interfaceEndpointId(input, pair);
            const auto node = std::find_if(p.graph.nodes.begin(), p.graph.nodes.end(),
                                           [&](const NodeSpec &n) { return n.instanceId == endpoint; });
            if (node == p.graph.nodes.end() || node->typeId != (input ? "utility.input" : "utility.output")) continue;
            const std::set<std::string> members{endpoint, interfaceLevelId(input, pair),
                                                input ? endpoint : interfaceAdaptorId(pair)};
            if (std::any_of(p.graph.connections.begin(), p.graph.connections.end(), [&](const Connection &c) {
                    return members.contains(c.sourceId) != members.contains(c.destinationId);
                }))
                continue;
            const auto member = [&](const std::string &id) { return members.contains(id); };
            std::erase_if(p.graph.connections, [&](const Connection &c) { return member(c.sourceId); });
            std::erase_if(p.graph.nodes, [&](const NodeSpec &n) { return member(n.instanceId); });
            std::erase_if(p.modules, [&](const ModuleIdentity &m) { return member(m.instanceId); });
            const auto valued = [&](const auto &v) { return member(v.address.instanceId); };
            std::erase_if(p.controls.baseValues, valued);
            for (auto &scene : p.controls.scenes) std::erase_if(scene.values, valued);
            std::erase_if(p.controls.hostSlots, [&](const HostSlot &slot) {
                return slot.slot != 0 && member(slot.address.instanceId);
            });
        }
}
// Main-bus endpoints (channels 0-1) lie within the host's main bus, as
// before: an explicit rig wider than the bus is refused. Endpoints of the
// extra pairs only lie within the interface channels: one the host does not
// carry is silent (input) or dropped (output), never a load failure, so a rig
// made where more interfaces exist still opens. The main output is fully fed.
void checkInterfaces(const RigPreset &preset, BusLayout layout) {
    constexpr std::uint64_t channels = 2 * interfacePairs;
    std::array<bool, channels> outputs{};
    bool input = false;
    for (const auto &n : preset.graph.nodes) {
        const bool in = n.typeId == "utility.input";
        if (!in && n.typeId != "utility.output") continue;
        const std::uint64_t first = n.interfaceChannel, last = first + n.channels;
        const std::uint64_t main = in ? layout.mainInputs : layout.mainOutputs;
        if (last > channels || (first < 2 && last > main))
            throw std::runtime_error("Rig requests an interface the plug-in does not have");
        input = input || in;
        if (!in)
            for (auto c = n.interfaceChannel; c < n.interfaceChannel + n.channels; ++c) outputs[c] = true;
    }
    if (!input || !outputs[0] || (layout.mainOutputs == 2 && !outputs[1]))
        throw std::runtime_error("Rig requires explicit available input and all main output interfaces");
}
NodeSpec *findNode(RigPreset &preset, std::string_view id) {
    const auto it = std::find_if(preset.graph.nodes.begin(), preset.graph.nodes.end(),
                                 [&](const NodeSpec &n) { return n.instanceId == id; });
    return it == preset.graph.nodes.end() ? nullptr : &*it;
}
void adopt(CodecResult<RigPreset> edited, RigPreset &candidate) {
    if (!edited) throw std::runtime_error(diagnostic(edited.diagnostics));
    candidate = std::move(*edited.value);
}
// The single audio connection leaving a module: where a new module is inserted.
// File picker contract for the modules named "amp" / "cab": an empty path removes the module (its
// track closes), a path on an existing module replaces its file in place, otherwise the module
// goes on track A (the one IN 1 feeds): the amp in its first empty cell, the cab in the first
// empty cell after the amp. An older rig is laid out on tracks first (same sound), or refused.
void applyNamedAsset(RigPreset &candidate, const char *id, bool amp, const std::string &path,
                     std::uint32_t channels) {
    hideLevels(candidate.graph);
    auto *node = findNode(candidate, id);
    // Only adding or removing the module touches the routing; a file replaced in place does not,
    // so it works on an older rig whose routing is locked too.
    if ((path.empty() && node) || (!path.empty() && !node)) adopt(normalizeTracks(candidate), candidate);
    node = findNode(candidate, id);
    if (path.empty()) {
        if (node) adopt(removeFromTrack(candidate, id), candidate);
        return;
    }
    if (!node) {
        const auto layout = trackLayout(candidate.graph);
        if (!layout) throw std::runtime_error(diagnostic(layout.diagnostics));
        std::int32_t row = 0, from = 0;
        for (std::int32_t r = 0; r < gridRows; ++r)
            if (layout.value->rows[static_cast<std::size_t>(r)].source == TrackSource::input &&
                layout.value->rows[static_cast<std::size_t>(r)].inputPair == 0) row = r;
        if (const auto *ampNode = amp ? nullptr : findNode(candidate, "amp"); ampNode && ampNode->layoutSlot >= 0 && ampNode->layoutSlot < gridSlots) {
            row = gridRow(ampNode->layoutSlot);
            from = gridColumn(ampNode->layoutSlot) + 1;
        }
        std::int32_t slot = -1;
        for (auto column = from; column < gridColumns && slot < 0; ++column) {
            const auto &items = layout.value->rows[static_cast<std::size_t>(row)].items;
            if (std::none_of(items.begin(), items.end(), [&](const TrackItem &i) { return !i.junction && i.at == column; }))
                slot = gridSlot(row, column);
        }
        if (slot < 0) throw std::runtime_error("Track " + std::string(1, static_cast<char>('A' + row)) + " has no empty cell for it");
        auto selected = readSelectedAsset(path, id);
        NodeSpec added{id, amp ? ampTypeOf(selected.bytes) : std::string("cab.ir"), channels};
        added.layoutSlot = slot;
        adopt(addToTrack(candidate, std::move(added), std::move(selected.reference)), candidate);
        return;
    }
    auto selected = readSelectedAsset(path, id);
    // An IR Player stays one; the file only replaces its response.
    if (amp || node->typeId != "ir.player") node->typeId = amp ? ampTypeOf(selected.bytes) : std::string("cab.ir");
    // A Cab keeps its microphone B; any other module has only its main file.
    const bool keepB = node->typeId == "cab.ir";
    std::erase_if(candidate.assets, [&](const AssetReference &a) { return a.nodeId == id && (a.role.empty() || !keepB); });
    candidate.assets.push_back(std::move(selected.reference));
}
// A Cab's microphone B file: replaced, or removed with an empty path.
void applyMicB(RigPreset &candidate, const std::string &id, const std::string &path) {
    const auto *node = findNode(candidate, id.c_str());
    if (!node || node->typeId != "cab.ir") throw std::runtime_error("Only a Cab takes a microphone B file");
    std::erase_if(candidate.assets, [&](const AssetReference &a) { return a.nodeId == id && !a.role.empty(); });
    if (path.empty()) return;
    auto selected = readSelectedAsset(path, id.c_str());
    selected.reference.role = std::string{assetRoleMicB};
    candidate.assets.push_back(std::move(selected.reference));
}
} // namespace
struct BesselProcessor::Impl {
    // Cleared on destruction, for work posted to the message thread.
    std::shared_ptr<std::atomic<bool>> alive{std::make_shared<std::atomic<bool>>(true)};
    // One audio writer; lifecycle resets require the same stopped/joined contract
    // as prepare/release. All fields are SC atomics, so a bounded reader either
    // observes one entire publication or returns the unavailable sequence 0.
    // Recent main input for the tuner: one audio writer, any reader. A reader
    // may see a block half written, which a pitch estimate over thousands of
    // samples does not notice.
    static constexpr std::uint32_t tunerFrames = 1u << 15;
    std::unique_ptr<std::atomic<float>[]> tunerRing{new std::atomic<float>[tunerFrames]()};
    std::atomic<std::uint32_t> tunerCursor{};
    std::atomic<double> tunerRate{};
    std::atomic<double> tunerReference{440};
    std::atomic<bool> tunerMuted{};
    float tunerOutputGain{1}; // Audio thread only.
    void captureTuner(const juce::AudioBuffer<float> &input) noexcept {
        const int channels = input.getNumChannels(), frames = input.getNumSamples();
        if (channels == 0) return;
        auto cursor = tunerCursor.load(std::memory_order_relaxed);
        const float scale = 1.f / static_cast<float>(channels);
        for (int f = 0; f < frames; ++f) {
            float sum = 0;
            for (int c = 0; c < channels; ++c) sum += input.getSample(c, f);
            tunerRing[cursor].store(std::isfinite(sum) ? sum * scale : 0.f, std::memory_order_relaxed);
            cursor = (cursor + 1) & (tunerFrames - 1);
        }
        tunerCursor.store(cursor, std::memory_order_release);
    }
    std::array<std::atomic<float>, 4> meterValues{};
    std::array<std::atomic<float>, 8> pairPeaks{}; // IN1-4, then OUT1-4.
    std::atomic<std::uint64_t> meterSequence{};
    std::atomic<bool> metersAvailable{};
    std::array<float, 8> pendingPairPeaks{}; // Audio thread only: measured before publishMeters.
    void publishMeters(std::pair<float, float> in, std::pair<float, float> out) noexcept {
        meterSequence.fetch_add(1);
        meterValues[0].store(in.first);
        meterValues[1].store(in.second);
        meterValues[2].store(out.first);
        meterValues[3].store(out.second);
        for (std::size_t i = 0; i < pairPeaks.size(); ++i) pairPeaks[i].store(pendingPairPeaks[i]);
        metersAvailable.store(true);
        meterSequence.fetch_add(1);
    }
    void clearMeters() noexcept {
        meterSequence.fetch_add(1);
        for (auto &value : meterValues) value.store(0);
        for (auto &value : pairPeaks) value.store(0);
        metersAvailable.store(false);
        meterSequence.fetch_add(1); // Keep epochs monotonic across prepare/release.
    }
    mutable std::mutex mutex;
    // Lifecycle callers take assetLifecycle, invalidate/join without mutex,
    // then take mutex. The owned worker never takes assetLifecycle.
    std::mutex assetLifecycle;
    std::thread assetWorker;
    std::atomic<bool> assetLoading{};
    std::atomic<bool> editorBusy{};
    std::atomic<std::uint64_t> assetEpoch{};
    std::atomic<std::uint64_t> soundEpoch{};
    const std::uint64_t saveSnapshotOwner{nextSaveSnapshotOwner.fetch_add(1) + 1};
    const std::shared_ptr<const EditorPresetSaveSnapshot::Authority> saveSnapshotAuthority =
        std::make_shared<const EditorPresetSaveSnapshot::Authority>();
    enum class EditorJob { none, assets, bank, save, load };
    std::atomic<EditorJob> editorJob{EditorJob::none};
    std::string bankRoot, activePresetName, presetStatus;
    std::shared_ptr<const PresetBankSnapshot> bank;
    std::shared_ptr<const PresetTagSet> presetTags;
    std::string presetTagsError;
    // Writes tags for a position in the background job (no lock held); the result is published by
    // publishTags under the main lock. Empty: written; otherwise why not.
    std::string writeTags(const std::string &root, std::uint32_t slot, std::optional<TagMask> tags,
                          std::shared_ptr<const PresetTagSet> &written, TagMask bits = ~TagMask{}) {
        if (!tags) return {};
        std::string why;
        auto set = storePresetTags(root, slot, *tags, &why, bits);
        if (!set) return why.empty() ? std::string("tags not saved") : why;
        written = std::make_shared<const PresetTagSet>(std::move(*set));
        return {};
    }
    std::shared_ptr<const PerformanceSet> performance = std::make_shared<const PerformanceSet>();
    std::string performanceError;
    std::string performanceBytes; // The set's file as last read or written here (compared before writing).
    std::optional<SetlistPosition> setlistPosition;
    std::optional<std::uint32_t> activePresetSlot;
    PresetSlotToken activePresetToken;
    struct BankBinding {
        std::string root, name;
        std::uint32_t slot{};
        PresetSlotToken token;
        PlanTicket ticket;
        std::uint64_t previousHostWord{}, restoredHostWord{};
        bool restoredHostCache{};
    };
    std::optional<BankBinding> pendingBankBinding;
    std::string requestedAmpPath, requestedCabPath;
    mutable std::mutex editorCacheMutex;
    mutable EditorState editorCache;
    void cancelAndJoinAssetWork() {
        const auto previousJob = editorJob.load();
        soundEpoch.fetch_add(1);
        assetEpoch.fetch_add(1);
        if (assetWorker.joinable()) assetWorker.join();
        assetLoading.store(false);
        editorBusy.store(false);
        editorJob = EditorJob::none;
        if (previousJob == EditorJob::load) {
            std::lock_guard lock(mutex);
            if (!pendingBankBinding) presetStatus = "Preset load canceled before audio application";
        }
    }
    HostState configured{builtin({})};
    bool custom{};
    // Only configurations edited by this live picker may follow newly
    // negotiated buses. Explicit host states/presets retain their interfaces.
    std::optional<BusLayout> pickerLayout;
    std::string error;
    std::array<HostParameter *, hostSlotCount> parameters{};
    std::array<std::uint32_t, hostSlotCount> consumed{}; // audio only
    std::array<std::atomic<std::uint32_t>, hostSlotCount> restoreBaseline{};
    std::array<HostValueEvent, hostSlotCount> events{};
    // MIDI CC positions of this block for the Control Map (audio thread), one
    // per channel and controller (the last of the block), and the CC last
    // heard for Learn: (count << 32) | midiCcKey, read by the editor.
    std::array<PhysicalEvent, 128> physical{};
    std::size_t physicalCount{};
    std::uint32_t ccHeard{};
    std::atomic<std::uint64_t> lastCc{};
    std::atomic<std::int32_t> pendingProgram{-1}, actedProgram{-1};
    // The foot controller of the library's set (read by the audio thread): its channel (0:
    // none) and each switch's controller (-1: none). A switch's CC never reaches the Control
    // Map; its downs and ups go to the program thread through switchEdges (one producer,
    // one consumer): bit 7 down, bits 0-6 the switch.
    std::atomic<std::uint32_t> footChannel{0};
    std::array<std::atomic<std::int32_t>, switchesPerPage> footControllers{-1, -1, -1, -1, -1, -1, -1, -1};
    std::array<std::atomic<bool>, switchesPerPage> footLatching{}; // Every message is a press: none dropped as a repeat.
    static constexpr std::uint32_t edgeCapacity = 64;
    std::array<std::uint8_t, edgeCapacity> switchEdges{};
    std::atomic<std::uint32_t> edgeWrite{}, edgeRead{};
    std::array<bool, switchesPerPage> footDown{}; // Audio thread: the last state of each switch.
    std::atomic<std::uint32_t> footGeneration{};  // Changes with the foot controller: footDown starts again.
    std::uint32_t footSeen{};                     // Audio thread.
    std::uint32_t footLayout{}, footPage{};       // mutex: the layout and page shown.
    std::atomic<std::uint32_t> tunerToggles{};    // Switches asking the editor to show / hide the tuner.
    // Caller holds mutex: the set's foot controller for the audio thread.
    void armFootswitches() {
        // Only a changed foot controller starts the switches' states again (a switch held down
        // through an unrelated edit still has its release heard).
        bool changed = footChannel.load(std::memory_order_relaxed) != performance->switchChannel;
        for (std::size_t k = 0; k < switchesPerPage; ++k) {
            changed |= footControllers[k].load(std::memory_order_relaxed) != performance->switchControllers[k];
            footLatching[k].store(performance->switchLatching[k], std::memory_order_relaxed);
        }
        if (!changed) return;
        footChannel.store(0, std::memory_order_release);
        footGeneration.fetch_add(1, std::memory_order_release);
        for (std::size_t k = 0; k < switchesPerPage; ++k)
            footControllers[k].store(performance->switchControllers[k], std::memory_order_relaxed);
        footChannel.store(performance->switchChannel, std::memory_order_release);
    }
    // Caller holds mutex: preset position `slot` was loaded. One with its own layout shows it;
    // after one, a position without goes back to the startup layout; otherwise the layout stays.
    bool footFromPreset{};
    void showPresetLayout(std::uint32_t slot) {
        const bool own = std::any_of(performance->presetLayouts.begin(), performance->presetLayouts.end(),
                                     [slot](const PerformanceSet::PresetLayout &o) { return o.slot == slot; });
        if (!own && !footFromPreset) return;
        const auto layout = layoutForSlot(*performance, slot);
        if (layout < performance->layouts.size() && layout != footLayout) { // The page stays on the same layout.
            footLayout = layout;
            footPage = 0;
        }
        footFromPreset = own;
    }
    // Caller holds mutex: a library opened: its startup layout, first page.
    void showStartupLayout() {
        footFromPreset = false;
        footLayout = performance->layouts.empty() ? 0 : performance->startupLayout;
        footPage = 0;
    }
    void takeMidi(const juce::MidiBuffer &midi) noexcept {
        // The raw bytes: a MidiMessage of a long (SysEx) event would allocate.
        for (const auto metadata : midi) {
            if (metadata.numBytes < 2 || !metadata.data) continue;
            const auto status = metadata.data[0] & 0xf0u, channel = (metadata.data[0] & 0x0fu) + 1u;
            if (status == 0xc0u) {
                pendingProgram.store(metadata.data[1] & 0x7f, std::memory_order_release);
                continue;
            }
            if (status != 0xb0u || metadata.numBytes < 3) continue;
            const auto controller = static_cast<std::uint32_t>(metadata.data[1] & 0x7fu);
            const auto key = midiCcKey(channel, controller);
            if (key == 0) continue;
            const float position = static_cast<float>(metadata.data[2] & 0x7f) / 127.f;
            if (const auto generation = footGeneration.load(std::memory_order_acquire); generation != footSeen) {
                footSeen = generation;
                footDown = {};
            }
            if (channel == footChannel.load(std::memory_order_acquire)) {
                std::size_t k = 0;
                while (k < switchesPerPage &&
                       footControllers[k].load(std::memory_order_relaxed) != static_cast<std::int32_t>(controller))
                    ++k;
                if (k < switchesPerPage) {
                    lastCc.store((static_cast<std::uint64_t>(++ccHeard) << 32) | key, std::memory_order_release);
                    const bool down = (metadata.data[2] & 0x7f) >= 64;
                    // Repeats of the same state (a latching pedal's every message counts: one left
                    // latched sends "up" first).
                    if (down == footDown[k] && !footLatching[k].load(std::memory_order_relaxed)) continue;
                    footDown[k] = down;
                    const auto write = edgeWrite.load(std::memory_order_relaxed);
                    if (write - edgeRead.load(std::memory_order_acquire) < edgeCapacity) {
                        switchEdges[write % edgeCapacity] = static_cast<std::uint8_t>(k | (down ? 0x80u : 0u));
                        edgeWrite.store(write + 1, std::memory_order_release);
                    }
                    continue;
                }
            }
            // Channel-mode messages (120-127) and Bank Select (0, 32) are not
            // controls: a host's stop button sends some of them.
            if (controller >= 120 || controller == 0 || controller == 32) continue;
            lastCc.store((static_cast<std::uint64_t>(++ccHeard) << 32) | key, std::memory_order_release);
            std::size_t i = 0;
            while (i < physicalCount && physical[i].key != key) ++i;
            if (i < physicalCount) physical[i].position = position;
            else if (physicalCount < physical.size()) physical[physicalCount++] = {key, position};
        }
    }
    std::atomic<std::uint64_t> gate{};
    std::atomic<bool> processing{};
    // Who is running the engine: the host's audio callback or, when the host
    // sends none, the idle apply (non-RT, under mutex).
    enum { consumerFree, consumerAudio, consumerIdle };
    std::atomic<int> consumer{consumerFree};
    std::atomic<std::uint64_t> audioBlocks{};
    std::uint64_t seenBlocks{};                       // mutex
    std::chrono::steady_clock::time_point seenAt{};   // mutex
    juce::AudioBuffer<float> idleBuffer;              // Sized by prepareToPlay.
    std::uint64_t settlingRequest{};
    std::uint32_t settledFrames{};
    std::atomic<double> tailSeconds{};
    std::unique_ptr<RealtimeEngine> engine;
    std::unique_ptr<RigService> service;
    // The analyser modules' signals by instance ID, kept across edits (each plan's modules write
    // to the tap of their ID).
    std::shared_ptr<TapBoard> taps{std::make_shared<TapBoard>()};
    double captureRate{}; // The rate the tone matches' captures are counted at (the last prepare's).
    std::atomic<std::uint64_t> blocks{0}; // processBlock calls so far.
    RegistryExtension analysers() const {
        return [board = taps](ModuleRegistry &registry) {
            registry.add("analysis.rta", [board](const NodeSpec &node, const ProcessSpec &spec) {
                return makeRtaModule(node, spec, board->tapFor(node.instanceId));
            });
            // A Parametric EQ's curve shows the spectrum of what it passes on (readAnalyser).
            registry.add("eq.parametric", [board](const NodeSpec &node, const ProcessSpec &spec) {
                return makeParametricEqModule(node, spec, board->tapFor(node.instanceId));
            });
            registry.add("eq.tonematch", [board](const NodeSpec &node, const ProcessSpec &spec) {
                return makeToneMatchModule(node, spec, board->toneMatchFor(node.instanceId));
            });
            registry.add("tool.looper", [board](const NodeSpec &node, const ProcessSpec &spec) {
                return makeLooperModule(node, spec, board->looperFor(node.instanceId));
            }, [](const NodeSpec &node, const ProcessSpec &) { return 2ull * node.channels * looperMaximumFrames; });
        };
    }
    RigService::Task deferred;
    PlanTicket latest;
    PlanTicket explicitRestore;
    // DI audition. The player belongs to the audio thread (render) and its prepare to
    // prepareToPlay. Under mutex: auditionOriginal, the rig from before the first A/B switch, and
    // its bank binding; auditionHeard, the key of the slot that switch plays. It is held while
    // latest is still the request that switch made (auditionTicket) and the rig still sounds as
    // that slot; while it is held, getStateInformation writes the original and preset saves are
    // refused. Any other change (a knob, automation, a Scene, an edit, a preset, a host state)
    // lets it go: that rig is the user's again.
    struct AuditionBinding {
        std::string root, name;
        std::optional<std::uint32_t> slot;
        PresetSlotToken token;
        bool operator==(const AuditionBinding &) const = default;
    };
    AuditionBinding binding() const { return {bankRoot, activePresetName, activePresetSlot, activePresetToken}; }
    AuditionPlayer audition;
    std::string auditionOriginal, auditionHeard;
    AuditionBinding auditionOriginalBinding;
    PlanTicket auditionTicket;
    // While the switch is still on its way (assets preparing, no audio yet) saved() may still give
    // the rig before it: it is held then without comparing. Once let go it stays let go (a knob
    // turned back is still the user's rig). Caller holds mutex.
    bool auditionHeld() {
        if (auditionOriginal.empty()) return false;
        if (latest == auditionTicket && (graphPending() || auditionKey(saved()) == auditionHeard)) return true;
        auditionOriginal.clear();
        return false;
    }
    // Binds the rig to b's bank preset (when it is in the open library), else to none.
    void bindAudition(const AuditionBinding &b) {
        if (b.slot && b.root == bankRoot) {
            activePresetSlot = b.slot;
            activePresetToken = b.token;
            activePresetName = b.name;
            pendingBankBinding.reset();
        } else
            clearBankBinding();
    }
    // The session, message thread only, under auditionMutex (taken before the locks above, never
    // inside them).
    std::mutex auditionMutex;
    struct AuditionSession {
        AuditionReading::Clip clip{AuditionReading::Clip::none};
        std::string name, error, note;
        std::optional<std::string> loading;          // The file being loaded (prepare loads it again).
        std::shared_ptr<const AuditionClip> source; // As decoded, at its own rate.
        std::uint64_t hash{};
        std::array<std::string, 2> slots;            // Host-state bytes of A and B.
        std::array<std::string, 2> slotKeys;         // auditionKey of each.
        std::array<AuditionBinding, 2> slotBinding;  // The bank preset each was captured on.
        std::array<std::uint64_t, 2> slotApplied{};  // The request each sounds under.
        std::array<std::optional<AuditionLevel>, 2> slotLevel;
        std::int32_t slot{-1};
        std::uint32_t slotGeneration{};
        bool matching{}, candidate{};
        // Match's trim for the sounding slot: B to A's level, A (and a slot too quiet) at 0.
        float matchTrim() const {
            if (slot != 1 || !slotLevel[0] || !slotLevel[1]) return 0;
            if (slotLevel[0]->averageDb < auditionSilentDb || slotLevel[1]->averageDb < auditionSilentDb) return 0;
            return std::clamp(slotLevel[0]->averageDb - slotLevel[1]->averageDb, -auditionTrimLimitDb, auditionTrimLimitDb);
        }
    } auditionSession;
    // The loader decodes and converts in the background. auditionLoaderMutex owns the thread: it is
    // taken first (before auditionMutex), and nothing joins the loader while holding
    // auditionMutex, which the loader takes when it finishes. Prepare and destruction stop it.
    std::mutex auditionLoaderMutex;
    std::jthread auditionLoader;
    void stopAuditionLoader() {
        if (!auditionLoader.joinable()) return;
        auditionLoader.request_stop();
        auditionLoader.join();
    }
    // Caller holds auditionLoaderMutex (the loader stopped), not auditionMutex: loads the session's
    // file being loaded, else converts its decoded source, to rate. Nothing to do: nothing.
    void startAuditionLoader(double rate);
    ProcessSpec spec;
    BusLayout layout;
    HostClock clock;
    // Tap tempo: held here (a clock reset puts the clock back to 120) and handed to the clock
    // at each block; what the clock used last, and whether the host sent it.
    std::atomic<double> tappedTempo{0}, lastTempo{0};
    std::atomic<bool> hostTempo{};
    std::uint64_t revision{};
    std::uint64_t editEpoch{}; // Guarded by mutex; advances with every accepted rig change.
    // Latest requested value per target that the bounded control queue has not
    // accepted yet. Guarded by mutex; dropped whenever the rig is replaced.
    std::vector<ControlCommand> parameterBacklog; // manual, bindHost or releaseHost, in order.
    // Mapping changes handed to the engine that no audio block has run yet.
    std::vector<ControlCommand> inFlight;
    // The last manual edit posted to the engine: until the engine has applied it (in that
    // generation), a host that sends no audio still gets silent blocks to apply it.
    std::uint64_t manualGeneration{}, manualSequence{};
    bool manualWaiting() const {
        if (!manualSequence || !engine) return false;
        const auto frame = engine->readDawState();
        return frame && frame->applied.generation == manualGeneration && frame->applied.lastSequence < manualSequence;
    }
    std::optional<std::string> wantedScene; // Asked for while Scenes were being turned on.
    // Message thread only: the host gestures left open (instance, parameter, host slot).
    struct OpenGesture { std::string instanceId, parameterId; std::int32_t slot; };
    std::vector<OpenGesture> gestures;
    std::uint64_t controlSequence{};
    // Caller holds mutex. Posts as much of the backlog as the engine accepts.
    void flushParameters() {
        if (!engine || graphPending()) return;
        const auto frame = engine->readDawState();
        if (!frame) return;
        std::erase_if(inFlight, [&](const ControlCommand &c) {
            return c.sequence <= frame->applied.lastSequence;
        });
        if (parameterBacklog.empty()) return;
        engine->collectControlReceipts();
        controlSequence = std::max(controlSequence, frame->applied.lastSequence);
        while (!parameterBacklog.empty()) {
            ControlCommand command = parameterBacklog.front();
            command.generation = frame->applied.generation;
            command.sequence = controlSequence + 1;
            const auto posted = engine->postControl(command);
            if (posted.outcome == ControlOutcome::busy) return; // Retried on the next read.
            if (posted.outcome == ControlOutcome::accepted) {
                ++controlSequence;
                if (command.kind != ControlCommandKind::manual) inFlight.push_back(std::move(command));
                else { manualGeneration = command.generation; manualSequence = command.sequence; }
            }
            // Rejected: the target vanished or is owned elsewhere; do not retry.
            parameterBacklog.erase(parameterBacklog.begin());
        }
    }

    NativeEditToken editToken() const {
        return {saveSnapshotOwner, soundEpoch.load(), editEpoch,
                engine ? engine->readApplied().generation : 0, latest.requestId};
    }
    // Caller holds assetLifecycle and mutex and has verified an editable,
    // settled rig. prepare runs on the owned worker without any lock (file
    // reads, pure graph commands); publication then linearizes under mutex.
    // Rig edits of this editor session, as complete presets. An entry is the
    // rig as it was before an edit; undoing publishes it through the same job.
    enum class History { record, undo, redo, none }; // none: not a step (turning Scenes on).
    static constexpr std::size_t historyLimit = 32;
    std::vector<RigPreset> undoStack, redoStack;
    History nextHistory{History::record};
    void clearHistory() { undoStack.clear(); redoStack.clear(); }
    // The sound as last loaded or saved (12-09): what the preset browser's "unsaved edits" are
    // measured against. Dropped only once another document (a preset, a blank rig, a host state)
    // has been taken (a load that fails leaves the edited sound edited), then taken again from it
    // when it has settled; set again by a save.
    std::optional<RigPreset> savedSound;
    RigPreset historyPoint() const {
        if (engine)
            if (const auto frame = engine->readDawState())
                return makePresetForSave(frame->committed, frame->applied);
        if (const auto *daw = std::get_if<DawState>(&configured.core))
            return makePresetForSave(daw->committed, daw->applied);
        return presetOf(configured);
    }
    // Caller holds mutex; the job that moved through history succeeded or not.
    void settleHistory(History kind, RigPreset before, bool succeeded) {
        if (kind == History::none) return;
        auto &taken = kind == History::undo ? undoStack : redoStack;
        if (kind != History::record && !taken.empty()) taken.pop_back(); // Used, or unusable.
        if (!succeeded) return;
        auto &kept = kind == History::undo ? redoStack : undoStack;
        if (kind == History::record) redoStack.clear();
        kept.push_back(std::move(before));
        if (kept.size() > historyLimit) kept.erase(kept.begin());
    }
    bool startGraphJob(BusLayout buses, const EditorState &shown, RigPreset candidate,
                       std::string ampPath, std::string cabPath, bool loadsAssets,
                       std::function<void(RigPreset &)> prepare) {
        if (assetWorker.joinable()) assetWorker.join();
        const auto history = std::exchange(nextHistory, History::record);
        auto before = historyPoint();
        // Scenes are never dropped by an edit (an older history entry has
        // none): the candidate keeps the current ones, completed for its modules.
        auto scenes = before.controls.scenes;
        auto defaultScene = before.controls.defaultScene;
        // Nor is the output level: stepping back to a rig from before it was
        // added must not jump the volume.
        const bool keepOutputLevel = hasNode(before.graph, outputLevelId);
        std::vector<ParameterValue> outputLevelValues;
        for (const auto &value : before.controls.baseValues)
            if (value.address.instanceId == outputLevelId) outputLevelValues.push_back(value);
        hideLevels(candidate.graph);
        {
            // An edit keeps the captures of the tone matches it keeps; a removed one's end (one
            // added later on its ID starts empty).
            std::vector<std::string> kept;
            for (const auto &node : candidate.graph.nodes) kept.push_back(node.instanceId);
            taps->forgetToneMatches(kept);
        }
        const auto epoch = assetEpoch.fetch_add(1) + 1;
        assetLoading.store(loadsAssets);
        editorBusy.store(true); editorJob = EditorJob::assets;
        requestedAmpPath = ampPath;
        requestedCabPath = cabPath;
        error.clear();
        {
            std::lock_guard cache(editorCacheMutex);
            editorCache = shown;
            editorCache.error.clear();
            editorCache.requestedAmpPath = std::move(ampPath);
            editorCache.requestedCabPath = std::move(cabPath);
            editorCache.assetLoading = loadsAssets;
            editorCache.editorBusy = true;
            editorCache.supportedGain = false;
            editorCache.assetEditingAvailable = false;
            editorCache.editToken.reset();
            editorCache.swapToken.reset();
        }
        const auto finish = [this] {
            assetLoading.store(false);
            editorBusy.store(false); editorJob = EditorJob::none;
        };
        try {
            assetWorker = std::thread([this, epoch, buses, finish, history, before = std::move(before),
                                       candidate = std::move(candidate), scenes = std::move(scenes),
                                       keepOutputLevel, outputLevelValues = std::move(outputLevelValues),
                                       defaultScene = std::move(defaultScene),
                                       prepare = std::move(prepare)]() mutable {
                try {
                    prepare(candidate);
                    hideLevels(candidate.graph);
                    inputLevelFirst(candidate.graph);
                    if (keepOutputLevel && !hasNode(candidate.graph, outputLevelId)) {
                        addOutputLevel(candidate, buses.mainInputs);
                        for (auto &value : outputLevelValues)
                            candidate.controls.baseValues.push_back(std::move(value));
                    }
                    if (candidate.controls.scenes.empty() && !scenes.empty()) {
                        candidate.controls.scenes = std::move(scenes);
                        candidate.controls.defaultScene = std::move(defaultScene);
                        // Kept Scenes may choose Channels this point has not got (an Undo to before
                        // Channels were turned on).
                        auto &c = candidate.controls;
                        for (auto &scene : c.scenes)
                            std::erase_if(scene.channels, [&](const ChannelChoice &choice) {
                                return std::none_of(c.channels.begin(), c.channels.end(), [&](const ChannelSet &set) {
                                    return set.instanceId == choice.instanceId && choice.channel < set.values.size();
                                });
                            });
                    }
                    completeScenes(candidate);
                    dropStaleMaps(candidate);
                    std::sort(candidate.assets.begin(), candidate.assets.end(),
                              [](const AssetReference &a, const AssetReference &b) {
                                  return std::tie(a.nodeId, a.role) < std::tie(b.nodeId, b.role);
                              });
                    candidate.modules.clear();
                    std::lock_guard commit(mutex);
                    if (assetEpoch.load() != epoch) return;
                    if (!engine) {
                        layout = buses;
                        spec = {48000, 128, 2 * interfacePairs};
                    }
                    HostState state{std::move(candidate), values()};
                    const auto mode = engine ? RigLoadMode::sameRigEdit : RigLoadMode::replaceRig;
                    preflight(state, mode, false);
                    if (assetEpoch.load() != epoch) return;
                    if (engine) {
                        // Existing publication linearizes under mutex. A host restore
                        // waiting for this mutex commits later and owns final state.
                        const auto result = publish(state, mode, false, false);
                        if (result.outcome == RequestOutcome::accepted) {
                            custom = true;
                            explicitRestore = {};
                            pickerLayout = buses;
                            ++editEpoch;
                        }
                        settleHistory(history, std::move(before),
                                      result.outcome == RequestOutcome::accepted);
                    } else {
                        configured = std::move(state);
                        custom = true;
                        pickerLayout = buses;
                        ++editEpoch;
                        error.clear();
                        settleHistory(history, std::move(before), true);
                    }
                    finish();
                } catch (const std::exception &failure) {
                    std::lock_guard failed(mutex);
                    if (assetEpoch.load() == epoch) {
                        error = failure.what();
                        settleHistory(history, {}, false);
                        finish();
                    }
                } catch (...) {
                    std::lock_guard failed(mutex);
                    if (assetEpoch.load() == epoch) {
                        error = "Unknown rig edit error";
                        settleHistory(history, {}, false);
                        finish();
                    }
                }
            });
            return true;
        } catch (const std::exception &failure) {
            finish();
            error = failure.what();
            return false;
        }
    }

    DeviceProfile profile() const {
        DeviceProfile p;
        // Every interface pair, whatever the host carries: missing inputs
        // read silence and outputs beyond the host's are not written.
        p.inputChannels = 2 * interfacePairs;
        p.outputChannels = 2 * interfacePairs;
        return p;
    }
    void shutdown() {
        if (service)
            service->close();
        deferred = {};
        service.reset();
        if (engine) {
            engine->requestStop();
            engine->finishShutdownAfterAudioStopped();
            engine.reset();
        }
        gate.store(0, std::memory_order_release);
        explicitRestore = {};
        pendingBankBinding.reset();
        parameterBacklog.clear();
        manualGeneration = manualSequence = 0;
        inFlight.clear();
        controlSequence = 0;
        clearMeters();
    }
    HostValues values() const {
        HostValues result;
        for (std::size_t i = 0; i < hostSlotCount; ++i)
            result[i] = parameters[i]->getValue();
        return result;
    }
    HostWords parameterWords() const {
        HostWords result{};
        for (std::size_t i = 0; i < hostSlotCount; ++i) result[i] = parameters[i]->snapshot();
        return result;
    }
    void clearBankBinding() {
        activePresetSlot.reset(); activePresetToken = {}; activePresetName.clear();
        pendingBankBinding.reset();
    }
    void bindBank(const BankBinding &binding) {
        activePresetSlot = binding.slot;
        activePresetToken = binding.token;
        activePresetName = binding.name;
    }
    void resolveBankBinding() {
        if (!pendingBankBinding) return;
        if (!engine || pendingBankBinding->root != bankRoot || latest != pendingBankBinding->ticket) {
            pendingBankBinding.reset(); return;
        }
        const auto applied = engine->readApplied();
        const auto frame = engine->readDawState();
        if (applied.ticket == pendingBankBinding->ticket && frame &&
            frame->applied.generation == applied.generation) {
            bindBank(*pendingBankBinding);
            presetStatus = "Loaded " + std::to_string(*activePresetSlot + 1) + ": " + activePresetName;
            pendingBankBinding.reset();
        }
    }
    // Only stopped/joined lifecycle callers use this. A live accepted external
    // restore still owns its existing publication and HostParameter semantics.
    void cancelStoppedBankLoad() {
        resolveBankBinding();
        if (!pendingBankBinding) return;
        if (service) service->cancel(pendingBankBinding->ticket);
        if (pendingBankBinding->restoredHostCache)
            parameters[0]->restore(HostParameter::valueOf(pendingBankBinding->previousHostWord),
                                   pendingBankBinding->restoredHostWord);
        pendingBankBinding.reset();
        presetStatus = "Preset load canceled before audio application";
    }
    struct SoundToken {
        std::uint64_t epoch{}, hostWord{}, generation{}, controlRevision{};
        PlanTicket ticket;
        bool prepared{};
        bool operator==(const SoundToken &) const = default;
    };
    struct SoundCapture { RigPreset preset; SoundToken token; };
    CodecResult<SoundCapture> captureSound(BusLayout buses, bool ownSave = false) const {
        const auto fail = [](const char *code, const char *message) -> CodecResult<SoundCapture> {
            return {std::nullopt, {{code, "", "", message}}};
        };
        if ((editorBusy.load() && !ownSave) || assetLoading.load() || gate.load() != 0)
            return fail("editor.busy", "Wait for pending editor changes before saving");
        SoundCapture captured;
        captured.token.epoch = soundEpoch.load();
        captured.token.hostWord = parameters[0]->snapshot();
        if (engine) {
            const auto applied = engine->readApplied();
            const auto frame = engine->readDawState();
            if (applied.ticket != latest || !frame || frame->applied.generation != applied.generation)
                return fail("editor.busy", "Wait for the pending Rig to apply before saving");
            const auto normalized = HostParameter::valueOf(captured.token.hostWord);
            const auto slot = std::find_if(frame->applied.document.hostSlots.begin(),
                frame->applied.document.hostSlots.end(), [](const HostSlot &s) { return s.slot == 0; });
            const auto gain = std::find_if(frame->applied.state.parameters.begin(),
                frame->applied.state.parameters.end(), [](const ParameterReadback &p) {
                    return p.address.instanceId == "g" && p.address.parameterId == "gain";
                });
            if (slot == frame->applied.document.hostSlots.end() ||
                gain == frame->applied.state.parameters.end() ||
                slot->normalizedValue != normalized ||
                std::abs(gain->effectiveValue - (normalized * 32.f - 16.f)) > .0001f)
                return fail("editor.busy", "Wait for the requested Gain to apply before saving");
            captured.preset = currentPreset(frame->committed, frame->applied);
            captured.token.prepared = true;
            captured.token.ticket = applied.ticket;
            captured.token.generation = frame->applied.generation;
            captured.token.controlRevision = frame->applied.controlRevision;
        } else {
            if (const auto *daw = std::get_if<DawState>(&configured.core))
                captured.preset = currentPreset(daw->committed, daw->applied);
            else captured.preset = std::get<RigPreset>(configured.core);
            for (auto &slot : captured.preset.controls.hostSlots)
                if (slot.occupied && slot.slot < hostSlotCount)
                    slot.normalizedValue = parameters[slot.slot]->getValue();
        }
        if (!nativeControls(captured.preset.controls) ||
            !inspectRig(captured.preset, captured.preset.controls, buses).supported)
            return fail("editor.unsupported", "Native presets require a main input/output rig with Host Slot 001 on Gain, without Scenes or Stomps");
        if (parameters[0]->snapshot() != captured.token.hostWord)
            return fail("editor.busy", "Gain changed during the save snapshot; retry saving");
        auto normalized = validatePreset(captured.preset);
        if (!normalized) return {std::nullopt, std::move(normalized.diagnostics)};
        captured.preset = std::move(*normalized.value);
        return {std::move(captured), {}};
    }
    // Caller holds mutex. The sound now, if it can be read whole (not while busy or applying).
    std::optional<RigPreset> settledSound(BusLayout buses) const {
        auto captured = captureSound(buses);
        if (!captured) return std::nullopt;
        return std::move(captured.value->preset);
    }
    void adoptSound(BusLayout buses) {
        if (!savedSound) savedSound = settledSound(buses);
    }
    CodecResult<std::string> identityFor(const SoundCapture &captured) const {
        auto encoded = encodePreset(captured.preset);
        if (!encoded) return {std::nullopt, std::move(encoded.diagnostics)};
        const auto &token = captured.token;
        const auto source = std::to_string(saveSnapshotOwner) + ":" +
            std::to_string(token.epoch) + ":" + std::to_string(token.hostWord) + ":" +
            std::to_string(token.generation) + ":" + std::to_string(token.controlRevision) + ":" +
            std::to_string(token.ticket.slot) + ":" + std::to_string(token.ticket.serial) + ":" +
            std::to_string(token.ticket.requestId) + ":" + std::to_string(token.prepared);
        return {"v1:" + sha256(source) + ":" + sha256(*encoded.value), {}};
    }
    CodecResult<EditorPresetSaveSnapshotPtr> captureSaveSnapshot(BusLayout buses) const {
        if (!bank || bankRoot.empty())
            return {std::nullopt, {{"editor.library", "", "", "Choose a preset library before saving"}}};
        auto captured = captureSound(buses);
        if (!captured) return {std::nullopt, std::move(captured.diagnostics)};
        auto identity = identityFor(*captured.value);
        if (!identity) return {std::nullopt, std::move(identity.diagnostics)};
        return {EditorPresetSaveSnapshotPtr(new EditorPresetSaveSnapshot(
            std::move(captured.value->preset), std::move(*identity.value), bankRoot,
            saveSnapshotAuthority)), {}};
    }
    // Caller holds both editor lifecycle and processor mutexes. The payload is
    // copied/validated here; the worker never recaptures the content at confirm.
    bool queuePresetSave(EditorPresetSaveSnapshotPtr captured, std::uint32_t slot,
                         std::string name, PresetSlotToken expected, bool replaceOccupied,
                         BusLayout buses, std::optional<TagMask> tags = std::nullopt) {
        if (!captured || !bank || bankRoot.empty() || slot >= presetBankSlotCount) {
            error = presetStatus = "Choose a library, valid saved snapshot and position 001..120";
            return false;
        }
        if (captured->authority_ != saveSnapshotAuthority) {
            error = presetStatus = "Saved snapshot belongs to another processor"; return false;
        }
        if (captured->bankRoot_ != bankRoot) {
            error = presetStatus = "Preset library changed; open Save As again"; return false;
        }
        auto payload = validatePreset(captured->preset_);
        if (!payload) { error = presetStatus = diagnostic(payload.diagnostics); return false; }
        if (!nativeLayout(*payload.value)) {
            error = presetStatus = "Saved snapshot is not a supported native preset"; return false;
        }
        const auto &identity = captured->soundIdentity_;
        SaveSlotRequest request{slot, std::move(name), std::move(*payload.value),
                                std::move(expected), replaceOccupied, {}};
        const auto root = bankRoot;
        presetStatus = "Saving preset " + std::to_string(slot + 1);
        return startEditorJob(EditorJob::save,
            [this, root, request = std::move(request), originalIdentity = identity, buses, tags](std::uint64_t) {
                auto saved = PresetBank(root).saveSlot(request);
                if (!saved) throw std::runtime_error(diagnostic(saved.diagnostics));
                auto snapshot = std::make_shared<const PresetBankSnapshot>(std::move(saved.value->snapshot));
                const auto entry = snapshot->slots[saved.value->slot];
                if (!entry) throw std::runtime_error("Saved preset readback is missing");
                std::shared_ptr<const PresetTagSet> written;
                const auto tagProblem = writeTags(root, saved.value->slot, tags, written);
                std::lock_guard commit(mutex);
                if (bankRoot != root) return;
                bank = std::move(snapshot); error.clear();
                if (written) { presetTags = std::move(written); presetTagsError.clear(); }
                const auto current = captureSound(buses, true);
                const auto currentIdentity = current ? identityFor(*current.value)
                    : CodecResult<std::string>{std::nullopt, {}};
                if (currentIdentity && *currentIdentity.value == originalIdentity) {
                    bindBank({root, entry->name, saved.value->slot, saved.value->token, {}});
                    savedSound = current.value->preset;
                    presetStatus = "Saved " + std::to_string(saved.value->slot + 1) + ": " + entry->name;
                } else if (activePresetSlot == request.slot && activePresetToken == request.expected) {
                    // Advance our own bound Save version without binding a
                    // different program to later changes of the sound.
                    bindBank({root, entry->name, saved.value->slot, saved.value->token, {}});
                    savedSound = request.preset; // What was saved; the later edits stay unsaved.
                    presetStatus = "Saved " + std::to_string(saved.value->slot + 1) +
                        "; later sound edits remain unsaved";
                } else {
                    presetStatus = "Saved " + std::to_string(saved.value->slot + 1) +
                        "; current sound changed and was not linked";
                }
                if (!tagProblem.empty()) presetStatus += "; tags not saved: " + tagProblem;
            });
    }
    bool startEditorJob(EditorJob kind, std::function<void(std::uint64_t)> work) {
        if (assetWorker.joinable()) assetWorker.join();
        const auto epoch = assetEpoch.fetch_add(1) + 1;
        editorBusy.store(true); assetLoading.store(false); editorJob = kind; error.clear();
        {
            std::lock_guard cache(editorCacheMutex);
            editorCache.editorBusy = true; editorCache.assetLoading = false;
            editorCache.assetEditingAvailable = false;
            editorCache.presetStatus = presetStatus; editorCache.error.clear();
            if (kind == EditorJob::load) {
                editorCache.pending = true; editorCache.supportedGain = false;
            }
        }
        try {
            assetWorker = std::thread([this, epoch, work = std::move(work)] {
                try { work(epoch); }
                catch (const std::exception &failure) {
                    std::lock_guard lock(mutex);
                    if (assetEpoch.load() == epoch) error = presetStatus = failure.what();
                } catch (...) {
                    std::lock_guard lock(mutex);
                    if (assetEpoch.load() == epoch) error = presetStatus = "Unknown preset operation failure";
                }
                std::lock_guard lock(mutex);
                if (assetEpoch.load() == epoch) {
                    editorBusy.store(false); assetLoading.store(false); editorJob = EditorJob::none;
                }
            });
            return true;
        } catch (const std::exception &failure) {
            editorBusy.store(false); editorJob = EditorJob::none;
            error = presetStatus = failure.what(); return false;
        }
    }
    std::optional<HostState> awaited; // The rig most recently published to the engine.
    bool graphPending() const {
        if (gate.load() != 0) return true;
        if (!engine) return false;
        const auto applied = engine->readApplied();
        const auto frame = engine->readDawState();
        return applied.ticket != latest || !frame || frame->applied.generation != applied.generation;
    }
    bool nativeCurrent(BusLayout buses) const {
        if (graphPending()) return false;
        if (engine) {
            const auto frame = engine->readDawState();
            return frame && nativeControls(frame->applied.document) &&
                inspectRig(frame->committed, frame->applied.document, buses).supported;
        }
        return nativeControls(controlsOf(configured)) &&
            inspectRig(presetOf(configured), controlsOf(configured), buses).supported;
    }
    HostState saved() const {
        HostState result = configured;
        // A project state the host restored, fully prepared and only waiting
        // for an audio block (a stopped host may never send one), is still the
        // project's state: saving now must write it back, not the rig it is
        // about to replace.
        if (engine && awaited && latest && explicitRestore == latest && graphPending()) {
            const auto request = service->readRequest(latest);
            if (request.state == RequestState::ready || request.state == RequestState::commitQueued) {
                result = *awaited;
                result.hostValues = values();
                return result;
            }
        }
        if (engine) {
            if (auto applied = engine->readDawState()) {
                if (latest && applied->committed.graph.rigId.size()) {
                    const auto request = service->readRequest(latest);
                    if (request.state == RequestState::preparing ||
                        request.state == RequestState::ready ||
                        request.state == RequestState::commitQueued)
                        applied->recoveryDraft = service->readDraft(latest);
                }
                result.core = std::move(*applied);
            }
        }
        result.hostValues = values();
        // An unprepared rig has no applied control frame: its preset is the only
        // carrier of mapped values, so it must hold the latest host values or a
        // new instance would start from the stale ones.
        if (!engine)
            if (auto *preset = std::get_if<RigPreset>(&result.core))
                for (auto &slot : preset->controls.hostSlots)
                    if (slot.occupied && slot.slot < hostSlotCount)
                        slot.normalizedValue = result.hostValues[slot.slot];
        return result;
    }
    HostState lifecycleState() const {
        // Saving a project still reports the applied frame plus a recovery draft.
        // A stopped/reprepared processor must also retain an explicit restore
        // accepted by this instance but not yet reached by its audio consumer.
        if (engine && explicitRestore && latest == explicitRestore &&
            engine->readApplied().ticket != explicitRestore) {
            auto state = configured;
            state.hostValues = values();
            return state;
        }
        return saved();
    }
    void preflight(const HostState &state, RigLoadMode mode, bool adopt) {
        const auto &p = presetOf(state);
        checkInterfaces(p, layout);
        auto valid = validatePreset(p);
        if (!valid)
            throw std::runtime_error(diagnostic(valid.diagnostics));
        auto compiled = compilePreset(*valid.value, profile(), spec, analysers());
        if (!compiled)
            throw std::runtime_error(diagnostic(compiled.diagnostics));
        const auto catalog = compiled.plan->parameterCatalog();
        if (catalog.size() > editorParameterCapacity)
            throw std::runtime_error("The rig has too many module parameters (" + std::to_string(catalog.size()) +
                                     " of " + std::to_string(editorParameterCapacity) + ")");
        ControlLimits limits;
        limits.maxParameters = static_cast<std::uint32_t>(editorParameterCapacity);
        auto control = compileControl(*valid.value, catalog, limits, mode, restoreOf(state), adopt);
        if (!control)
            throw std::runtime_error(diagnostic(control.diagnostics));
        // A different latency is allowed while running: the host is told the
        // new value from readEditorState() once the audio thread has applied it.
    }
    BeginResult publish(const HostState &state, RigLoadMode mode, bool adopt, bool restoring,
                        bool restoreParameters = true, const HostWords *acceptedBaseline = nullptr) {
        engine->collectRetired();
        auto result =
            std::holds_alternative<DawState>(state.core)
                ? service->beginRestore(std::get<DawState>(state.core), profile(), ++revision)
                : service->beginPreset(std::get<RigPreset>(state.core), profile(), ++revision, mode,
                                       {}, adopt);
        if (result.outcome != RequestOutcome::accepted) {
            error = "request not accepted";
            return result;
        }
        const auto oldGate = gate.load(std::memory_order_acquire);
        const bool protect = restoring || oldGate != 0;
        struct GateRollback {
            std::atomic<std::uint64_t> &gate;
            std::uint64_t previous;
            bool armed;
            ~GateRollback() {
                if (armed)
                    gate.store(previous, std::memory_order_release);
            }
        } rollback{gate, oldGate, protect};
        std::array<std::uint64_t, hostSlotCount> before{};
        if (protect) {
            gate.store(preparing, std::memory_order_seq_cst);
            // Close the event-delivery epoch before publication. Only this non-RT
            // caller waits; a callback entering later observes the closed gate.
            while (processing.load(std::memory_order_seq_cst))
                std::this_thread::yield();
            for (std::size_t i = 0; i < hostSlotCount; ++i)
                before[i] = acceptedBaseline ? (*acceptedBaseline)[i] : parameters[i]->snapshot();
        }
        auto work = std::move(deferred);
        if (work)
            work();
        const auto receipt = service->readRequest(result.ticket);
        if (receipt.state != RequestState::commitQueued && receipt.state != RequestState::ready &&
            receipt.state != RequestState::applied) {
            error = diagnostic(receipt.diagnostics);
            return {RequestOutcome::rejected, result.ticket};
        }
        latest = result.ticket;
        // Shown by the editor until the audio thread has applied it: a host
        // that is not running audio (a stopped, unselected track) would
        // otherwise show the previous rig indefinitely.
        awaited = state;
        if (restoring) {
            for (std::size_t i = 0; i < hostSlotCount; ++i) {
                restoreBaseline[i].store(static_cast<std::uint32_t>(before[i] >> 32),
                                         std::memory_order_relaxed);
                if (restoreParameters)
                    parameters[i]->restore(state.hostValues[i], before[i]);
            }
        }
        // A later accepted preset owns any existing mute gate too; never leave
        // it waiting for a superseded request that can no longer become active.
        if (protect)
            gate.store(result.ticket.requestId, std::memory_order_release);
        rollback.armed = false;
        error.clear();
        return result;
    }
};
juce::AudioProcessor::BusesProperties BesselProcessor::busesFor(Interfaces interfaces) {
    auto buses = BusesProperties()
                     .withInput("Input", juce::AudioChannelSet::stereo(), true)
                     .withOutput("Output", juce::AudioChannelSet::stereo(), true);
    if (interfaces == BesselProcessor::Interfaces::plugin)
        return buses.withInput("Aux", juce::AudioChannelSet::stereo(), false);
    return buses.withInput("Aux", juce::AudioChannelSet::stereo(), true)
        .withInput("In 3", juce::AudioChannelSet::stereo(), true)
        .withInput("In 4", juce::AudioChannelSet::stereo(), true)
        .withOutput("Out 2", juce::AudioChannelSet::stereo(), true)
        .withOutput("Out 3", juce::AudioChannelSet::stereo(), true)
        .withOutput("Out 4", juce::AudioChannelSet::stereo(), true);
}
BesselProcessor::BesselProcessor(Interfaces interfaces, bool midiInput)
    : AudioProcessor(busesFor(interfaces)), interfaces_(interfaces), midiInput_(midiInput),
      impl_(std::make_unique<Impl>()) {
    for (std::size_t i = 0; i < hostSlotCount; ++i) {
        auto *p = new HostParameter(static_cast<std::uint32_t>(i), i == 0 ? .53125f : .5f);
        impl_->parameters[i] = p;
        addParameter(p);
    }
    impl_->configured.hostValues[0] = .53125f;
}
BesselProcessor::~BesselProcessor() {
    stopProgramChanges();
    {
        std::lock_guard loader(impl_->auditionLoaderMutex);
        impl_->stopAuditionLoader();
    }
    impl_->alive->store(false);
    std::lock_guard lifecycle(impl_->assetLifecycle);
    impl_->cancelAndJoinAssetWork();
    impl_->shutdown();
}
const juce::String BesselProcessor::getName() const { return "BESSEL Development"; }
juce::AudioProcessorEditor *BesselProcessor::createEditor() { return new BesselEditor(*this); }
bool BesselProcessor::isBusesLayoutSupported(const BusesLayout &buses) const {
    if (interfaces_ == Interfaces::plugin)
        return buses.inputBuses.size() == 2 && buses.outputBuses.size() == 1 &&
               isSupported(layoutOf(buses));
    // Standalone: a fixed layout but for the width of the main pair.
    if (buses.inputBuses.size() != 4 || buses.outputBuses.size() != 4) return false;
    for (int bus = 1; bus < 4; ++bus)
        if (buses.getNumChannels(true, bus) != 2 || buses.getNumChannels(false, bus) != 2) return false;
    return isSupported(layoutOf(buses));
}
void BesselProcessor::prepareToPlay(double rate, int block) {
    stopProgramChanges(); // Joined before the locks below; restarted once prepared.
    impl_->tunerRate.store(0, std::memory_order_release); // No reading across a rate change.
    impl_->tunerOutputGain = 1; // Callbacks are stopped here.
    for (std::uint32_t n = 0; n < Impl::tunerFrames; ++n)
        impl_->tunerRing[n].store(0.f, std::memory_order_relaxed);

    auto &x = *impl_;
    // The DI is converted again for this rate (its loader joined before the player is prepared:
    // callbacks are stopped here). Nothing plays until asked again.
    {
        std::lock_guard loader(x.auditionLoaderMutex);
        x.stopAuditionLoader();
        x.audition.prepare(rate);
        if (std::isfinite(rate) && rate >= 8000 && rate <= 384000) x.startAuditionLoader(rate);
    }
    std::lock_guard lifecycle(x.assetLifecycle);
    x.cancelAndJoinAssetWork();
    std::lock_guard lock(x.mutex);
    try {
        x.cancelStoppedBankLoad();
        const bool auditionHeld = x.auditionHeld();
        if (x.engine)
            x.configured = x.lifecycleState();
        x.shutdown();
        if (!std::isfinite(rate) || rate <= 0 || block <= 0)
            throw std::runtime_error("Invalid host process specification");
        x.layout = layoutOf(getBusesLayout());
        if (!isSupported(x.layout))
            throw std::runtime_error("Unsupported host bus layout");
        if (x.captureRate != rate) x.taps->forgetToneMatches(); // Frames counted at another rate.
        x.captureRate = rate;
        x.spec = {rate, static_cast<std::uint32_t>(block), 2 * interfacePairs};
        x.idleBuffer.setSize(std::max(getTotalNumInputChannels(), getTotalNumOutputChannels()), block);
        if (!x.custom) {
            if (auto *daw = std::get_if<DawState>(&x.configured.core)) {
                daw->committed.graph = builtin(x.layout).graph;
                daw->committed.modules.clear();
            } else
                x.configured.core = builtin(x.layout);
        } else if (x.pickerLayout) {
            auto &preset = presetOf(x.configured);
            // Follow the renegotiated buses without rebuilding: module order,
            // wiring and grid cells of the edited rig are retained.
            auto adapted = inspectRig(preset, preset.controls, *x.pickerLayout).supported
                ? adaptMainBus(preset, x.layout.mainInputs, x.layout.mainOutputs)
                : CodecResult<RigPreset>{};
            if (adapted) {
                preset.graph = std::move(adapted.value->graph);
                preset.modules.clear();
                x.pickerLayout = x.layout;
            } else x.pickerLayout.reset();
        }

        const auto mode = std::holds_alternative<DawState>(x.configured.core)
                              ? RigLoadMode::restoreDaw
                              : RigLoadMode::replaceRig;
        x.preflight(x.configured, mode, true);
        RealtimeOptions options;
        options.parameterCapacity = editorParameterCapacity; // The engine's default (64) fills at about 13 modules.
        x.engine = std::make_unique<RealtimeEngine>(x.spec, options);
        x.service = std::make_unique<RigService>(
            *x.engine, [&x](RigService::Task task) { x.deferred = std::move(task); });
        x.service->setRegistryExtension(x.analysers());
        // Configured state has already restored the cache. A later host write must
        // survive prepare, including a write racing this non-RT preparation.
        auto result = x.publish(x.configured, mode, true, true, false);
        if (result.outcome != RequestOutcome::accepted)
            throw std::runtime_error(x.error);
        if (auditionHeld) x.auditionTicket = x.latest; // The same candidate, prepared again.
        // Sequential pre-roll before the host owns the audio consumer. Settle all utility
        // 64-frame parameter ramps on silence without consuming host input or clock.
        std::array<std::array<float, 128>, 4> samples{};
        const float *inputs[] = {samples[0].data(), samples[1].data(), samples[2].data(),
                                 samples[3].data()};
        float *outputs[] = {samples[0].data(), samples[1].data()};
        std::size_t pending = 0;
        for (std::size_t i = 0; i < hostSlotCount; ++i) {
            const auto word = x.parameters[i]->snapshot();
            const auto version = static_cast<std::uint32_t>(word >> 32);
            if (version != x.consumed[i]) {
                x.events[pending++] = {static_cast<std::uint32_t>(i), HostParameter::valueOf(word)};
                x.consumed[i] = version;
            }
        }
        x.engine->process({inputs, {outputs, x.layout.mainOutputs}, 128}, {}, {},
                          {x.events.data(), pending});
        (void)x.engine->takeSceneMidi(); // A pre-roll, not host audio.
        for (std::size_t i = 0; i < hostSlotCount; ++i) {
            const auto word = x.parameters[i]->snapshot();
            if (static_cast<std::uint32_t>(word >> 32) == x.consumed[i])
                if (auto value = x.engine->audioHostValue(static_cast<std::uint32_t>(i)))
                    x.parameters[i]->restore(*value, word);
        }
        auto applied = x.engine->readApplied();
        if (applied.ticket != result.ticket)
            throw std::runtime_error("Initial Rig did not apply");
        setLatencySamples(static_cast<int>(applied.latencyFrames));
        x.tunerRate.store(rate, std::memory_order_release);
        x.tailSeconds.store(applied.tailFrames / rate, std::memory_order_release);
        x.gate.store(0, std::memory_order_release);
        x.settlingRequest = 0;
        x.settledFrames = 0;
        x.clock.reset();
        x.error.clear();
        // Its first look is after this returns: it takes the locks held here.
        startProgramChanges();
    } catch (const std::exception &e) {
        x.error = e.what();
        x.shutdown();
    }
}
void BesselProcessor::releaseResources() {
    stopProgramChanges();
    auto &x = *impl_;
    std::lock_guard lifecycle(x.assetLifecycle);
    x.cancelAndJoinAssetWork();
    std::lock_guard lock(x.mutex);
    x.cancelStoppedBankLoad();
    if (x.engine)
        x.configured = x.lifecycleState();
    x.shutdown();
}
double BesselProcessor::getTailLengthSeconds() const {
    return impl_->tailSeconds.load(std::memory_order_acquire);
}
void BesselProcessor::processBlock(juce::AudioBuffer<float> &buffer, juce::MidiBuffer &midi) {
    impl_->blocks.fetch_add(1, std::memory_order_relaxed); // Read by the editor (a button's release).
    auto &x = *impl_;
    // MIDI out is only ever Scene MIDI: what came in is never passed on.
    if (!buffer.getNumSamples()) {
        if (producesMidi()) midi.clear();
        return;
    }
    // One consumer at a time. The only other one is the idle apply in
    // readEditorState(), which runs solely after the host has sent no audio
    // for a while; should the host resume in that instant, this block is
    // silent rather than waited for.
    int free = Impl::consumerFree;
    if (!x.consumer.compare_exchange_strong(free, Impl::consumerAudio, std::memory_order_seq_cst)) {
        buffer.clear();
        if (producesMidi()) midi.clear();
        return;
    }
    x.audioBlocks.fetch_add(1, std::memory_order_relaxed);
    x.physicalCount = 0;
    if (midiInput_) x.takeMidi(midi);
    render(buffer, false);
    // Scene MIDI out, at the block's start, from the plug-ins that send MIDI (the input MIDI
    // was taken above); the others drop it.
    if (producesMidi()) {
        midi.clear();
        if (x.engine)
            for (const auto &m : x.engine->takeSceneMidi())
                midi.addEvent(m.kind == SceneMidiKind::programChange
                                  ? juce::MidiMessage::programChange(static_cast<int>(m.channel), static_cast<int>(m.number))
                                  : juce::MidiMessage::controllerEvent(static_cast<int>(m.channel), static_cast<int>(m.number),
                                                                       static_cast<int>(m.value)),
                              0);
    } else if (x.engine)
        (void)x.engine->takeSceneMidi();
    x.consumer.store(Impl::consumerFree, std::memory_order_seq_cst);
}
void BesselProcessor::render(juce::AudioBuffer<float> &buffer, bool idle) {
    auto &x = *impl_;
    const auto frames = buffer.getNumSamples();
    // DI audition: in place of every live input while it sounds, before the meters and the tuner
    // read the input. Host audio only: never in an idle apply or an offline render.
    const bool auditioning = !idle && !isNonRealtime() && x.engine;
    if (auditioning) {
        std::array<float *, 2> main{};
        std::array<float *, 8> others{};
        std::size_t mains = 0, rest = 0;
        for (int bus = 0; bus < getBusCount(true); ++bus) {
            auto view = getBusBuffer(buffer, true, bus);
            for (int c = 0; c < view.getNumChannels(); ++c) {
                if (bus == 0 && mains < main.size()) main[mains++] = view.getWritePointer(c);
                else if (rest < others.size()) others[rest++] = view.getWritePointer(c);
            }
        }
        x.audition.processInput({main.data(), mains}, {others.data(), rest}, static_cast<std::uint32_t>(frames));
    }
    auto meterInput = getBusBuffer(buffer, true, 0);
    auto meterOutput = getBusBuffer(buffer, false, 0);
    // An idle apply is not host audio: no meters, tuner or host clock.
    struct MeterPublication {
        Impl &impl;
        bool active;
        std::pair<float, float> input;
        const juce::AudioBuffer<float> &output;
        BesselProcessor &processor;
        juce::AudioBuffer<float> &buffer;
        ~MeterPublication() {
            if (!active) return;
            // Each OUT pair's bus (output bus n is OUT n+1), after processing; the IN pairs were
            // measured before it (the buffer is processed in place).
            for (std::size_t i = 4; i < impl.pendingPairPeaks.size(); ++i) {
                const bool input = false;
                const auto bus = static_cast<int>(i % 4);
                float peak = 0;
                if (bus < processor.getBusCount(input)) {
                    const auto view = processor.getBusBuffer(buffer, input, bus);
                    for (int c = 0; c < view.getNumChannels(); ++c) peak = std::max(peak, view.getMagnitude(c, 0, view.getNumSamples()));
                }
                impl.pendingPairPeaks[i] = peak;
            }
            impl.publishMeters(input, measure(output));
        }
    } meterPublication{x, !idle, idle ? std::pair<float, float>{} : measure(meterInput), meterOutput, *this, buffer};
    if (!idle) // Each IN pair's bus (input bus n is IN n+1), before the engine writes the buffer.
        for (int bus = 0; bus < 4; ++bus) {
            float peak = 0;
            if (bus < getBusCount(true)) {
                const auto view = getBusBuffer(buffer, true, bus);
                for (int c = 0; c < view.getNumChannels(); ++c) peak = std::max(peak, view.getMagnitude(c, 0, view.getNumSamples()));
            }
            x.pendingPairPeaks[static_cast<std::size_t>(bus)] = peak;
        }
    // Tuner mute: a fade over this block whenever it starts or ends. Applied
    // on every way out, before the meters read the output (destroyed first).
    // Never in an offline render, which must not come out silent.
    // Every output bus (the Standalone's OUT2-OUT4 too) is muted alike.
    struct TunerMute {
        Impl &impl;
        BesselProcessor &processor;
        juce::AudioBuffer<float> &buffer;
        bool active;
        ~TunerMute() {
            if (!active) return;
            const float target = impl.tunerMuted.load(std::memory_order_relaxed) ? 0.f : 1.f;
            if (target == 1.f && impl.tunerOutputGain == 1.f) return;
            for (int bus = 0; bus < processor.getBusCount(false); ++bus) {
                auto output = processor.getBusBuffer(buffer, false, bus);
                for (int c = 0; c < output.getNumChannels(); ++c)
                    output.applyGainRamp(c, 0, output.getNumSamples(), impl.tunerOutputGain, target);
            }
            impl.tunerOutputGain = target;
        }
    } tunerMute{x, *this, buffer, !idle && !isNonRealtime()};
    if (!idle) x.captureTuner(meterInput);
    if (!x.engine) {
        buffer.clear();
        return;
    }
    x.processing.store(true, std::memory_order_seq_cst);
    struct Exit {
        std::atomic<bool> &active;
        ~Exit() { active.store(false, std::memory_order_seq_cst); }
    } exit{x.processing};
    auto main = getBusBuffer(buffer, true, 0), aux = getBusBuffer(buffer, true, 1),
         out = getBusBuffer(buffer, false, 0);
    std::array<const float *, 2> ins{}, auxiliaries{};
    std::array<float *, 2> outs{};
    std::array<const float *, 4> extraIns{};
    std::array<float *, 6> extraOuts{};
    for (std::uint32_t c = 0; c < x.layout.mainInputs; ++c)
        ins[c] = main.getReadPointer(static_cast<int>(c));
    for (std::uint32_t c = 0; c < x.layout.auxInputs; ++c)
        auxiliaries[c] = aux.getReadPointer(static_cast<int>(c));
    for (std::uint32_t c = 0; c < x.layout.mainOutputs; ++c)
        outs[c] = out.getWritePointer(static_cast<int>(c));
    // The Standalone's extra pairs: IN3-IN4 are input buses 2-3, OUT2-OUT4
    // output buses 1-3.
    for (std::uint32_t p = 0; p < x.layout.extraInputPairs; ++p) {
        auto bus = getBusBuffer(buffer, true, static_cast<int>(2 + p));
        for (int c = 0; c < 2; ++c) extraIns[2 * p + c] = bus.getReadPointer(c);
    }
    for (std::uint32_t p = 0; p < x.layout.extraOutputPairs; ++p) {
        auto bus = getBusBuffer(buffer, false, static_cast<int>(1 + p));
        for (int c = 0; c < 2; ++c) extraOuts[2 * p + c] = bus.getWritePointer(c);
    }
    // A mono main output with extra pairs: core channel 1 takes the main
    // output's own channel. No endpoint writes it (checkInterfaces refuses a
    // main endpoint wider than the bus), and the engine clears its outputs
    // before writing any, so channel 0 keeps what its endpoint writes.
    float *spare = x.layout.mainOutputs == 1 ? outs[0] : nullptr;
    const auto buses = mapBuses(
        x.layout, {ins.data(), x.layout.mainInputs}, {auxiliaries.data(), x.layout.auxInputs},
        {extraIns.data(), 2 * x.layout.extraInputPairs}, {outs.data(), x.layout.mainOutputs},
        {extraOuts.data(), 2 * x.layout.extraOutputPairs}, spare, static_cast<std::uint32_t>(frames));
    if (!buses.valid) {
        for (int bus = 0; bus < getBusCount(false); ++bus) getBusBuffer(buffer, false, bus).clear();
        return;
    }
    HostClockInput time;
    if (auto *playhead = idle ? nullptr : getPlayHead())
        if (auto position = playhead->getPosition()) {
            if (auto bpm = position->getBpm())
                time.tempo = *bpm;
            if (auto samples = position->getTimeInSamples())
                time.samplePosition = *samples;
            time.playing = position->getIsPlaying();
            time.externalSync = true;
        }
    auto gate = x.gate.load(std::memory_order_seq_cst);
    if (isNonRealtime() && gate && gate != preparing) {
        // An offline host may initialize before restoring project state. Settle
        // the accepted Utility plan on silence before consuming its first input
        // block, instead of writing the live restore mute into the export. This
        // stays on the sole audio consumer and does not advance the host clock.
        std::array<std::array<float, 128>, 4> silence{};
        const float *inputs[] = {silence[0].data(), silence[1].data(), silence[2].data(),
                                 silence[3].data()};
        float *outputs[] = {silence[0].data(), silence[1].data()};
        x.engine->process({inputs, {outputs, x.layout.mainOutputs}, 128});
        (void)x.engine->takeSceneMidi(); // Not host audio: nothing to send it with.
        if (x.engine->audioApplied().requestId == gate) {
            auto expected = gate;
            if (x.gate.compare_exchange_strong(expected, 0, std::memory_order_acq_rel)) {
                for (std::size_t i = 0; i < hostSlotCount; ++i)
                    x.consumed[i] = x.restoreBaseline[i].load(std::memory_order_relaxed);
                gate = 0;
            }
        }
    }
    std::array<std::uint64_t, hostSlotCount> before{};
    for (std::size_t i = 0; i < hostSlotCount; ++i)
        before[i] = x.parameters[i]->snapshot();
    std::size_t count = 0;
    if (gate == 0)
        for (std::size_t i = 0; i < hostSlotCount; ++i) {
            auto word = before[i];
            auto revision = static_cast<std::uint32_t>(word >> 32);
            if (revision != x.consumed[i]) {
                x.events[count++] = {static_cast<std::uint32_t>(i), HostParameter::valueOf(word)};
                x.consumed[i] = revision;
            }
        }
    if (const auto tapped = x.tappedTempo.load(std::memory_order_relaxed); tapped > 0) x.clock.tap(tapped);
    const auto context = x.clock.resolve(time, static_cast<std::uint32_t>(frames));
    x.lastTempo.store(context.tempo, std::memory_order_relaxed);
    // A host clock (a playhead), with or without a tempo, owns the tempo: Tap is refused then.
    x.hostTempo.store(time.externalSync, std::memory_order_relaxed);
    x.engine->process(buses.block(), {}, context,
                      {x.events.data(), count},
                      // Held back during a restore, as host values are.
                      {x.physical.data(), idle || gate ? 0 : x.physicalCount});
    x.tailSeconds.store(x.engine->audioApplied().tailFrames / x.spec.sampleRate,
                        std::memory_order_release);
    const auto after = x.gate.load(std::memory_order_acquire);
    // The audition trim at the end of the main output, measured before it (never while gated).
    if (auditioning)
        x.audition.processOutput({outs.data(), x.layout.mainOutputs}, static_cast<std::uint32_t>(frames),
                                 x.engine->audioApplied().requestId, gate || after,
                                 x.engine->audioApplied().controlRevision);
    const bool cacheReady =
        (gate == 0 && after == 0) ||
        (after != 0 && after != preparing && x.engine->audioApplied().requestId == after);
    if (cacheReady)
        for (std::size_t i = 0; i < hostSlotCount; ++i) {
            const auto baseline =
                gate == 0 ? x.consumed[i] : x.restoreBaseline[i].load(std::memory_order_relaxed);
            // Pending host writes during a restore are not delivered yet. Do not
            // replace those newer values with the restored frame before delivery.
            if (static_cast<std::uint32_t>(before[i] >> 32) == baseline)
                if (auto value = x.engine->audioHostValue(static_cast<std::uint32_t>(i)))
                    x.parameters[i]->restore(*value, before[i]);
        }
    if (gate || after) {
        for (int bus = 0; bus < getBusCount(false); ++bus) getBusBuffer(buffer, false, bus).clear();
        if (after && after != preparing && x.engine->audioApplied().requestId == after) {
            if (x.settlingRequest != after) {
                x.settlingRequest = after;
                x.settledFrames = 0;
            }
            x.settledFrames += static_cast<std::uint32_t>(std::min(frames, 64));
            if (x.settledFrames >= 64) {
                for (std::size_t i = 0; i < hostSlotCount; ++i)
                    x.consumed[i] = x.restoreBaseline[i].load(std::memory_order_relaxed);
                auto expected = after;
                x.gate.compare_exchange_strong(expected, 0, std::memory_order_acq_rel);
            }
        }
    }
}
void BesselProcessor::getStateInformation(juce::MemoryBlock &destination) {
    auto &x = *impl_;
    std::lock_guard lock(x.mutex);
    try {
        // An A/B candidate is never saved: the rig from before the first switch is.
        if (x.auditionHeld()) {
            destination.replaceAll(x.auditionOriginal.data(), x.auditionOriginal.size());
            return;
        }
        auto encoded = encodeHostState(x.saved());
        if (!encoded) {
            x.error = diagnostic(encoded.diagnostics);
            return;
        }
        destination.replaceAll(encoded.value->data(), encoded.value->size());
    } catch (const std::exception &e) {
        x.error = e.what();
    }
}
void BesselProcessor::setStateInformation(const void *bytes, int size) {
    // The host's state replaces everything, the audition's A/B session too (its DI stays loaded,
    // stopped).
    // The rig from before the first switch is let go only once the host's state is in (restoreState).
    {
        auto &x = *impl_;
        std::lock_guard session(x.auditionMutex);
        x.audition.setPlaying(false);
        x.audition.setTrimDb(0);
        x.auditionSession.slots = {};
        x.auditionSession.slotKeys = {};
        x.auditionSession.slotLevel = {};
        x.auditionSession.slot = -1;
        x.auditionSession.matching = false;
    }
    (void)restoreState(bytes, size, false);
}
std::optional<PlanTicket> BesselProcessor::restoreState(const void *bytes, int size, bool audition) {
    auto &x = *impl_;
    // The restored rig may automate other parameters: refresh the names the
    // host shows even with no editor open. Later and outside every lock here,
    // since the host is notified and may call straight back in.
    struct NamesAfter {
        BesselProcessor *self;
        ~NamesAfter() {
            if (juce::MessageManager::getInstanceWithoutCreating())
                juce::MessageManager::callAsync([alive = self->impl_->alive, self = self] {
                    if (alive->load()) (void)self->readEditorState();
                });
        }
    } namesAfter{this};
    std::lock_guard lifecycle(x.assetLifecycle);
    x.cancelAndJoinAssetWork();
    std::lock_guard lock(x.mutex);
    try {
        if (!bytes || size <= 0)
            throw std::runtime_error("Invalid empty host state");
        auto decoded =
            decodeHostState({static_cast<const char *>(bytes), static_cast<std::size_t>(size)});
        if (!decoded)
            throw std::runtime_error(diagnostic(decoded.diagnostics));
        // Another document: its past is not this session's. An A/B switch plays a version of the
        // same one (the history holds whole rigs, so stepping back from it stays sound).
        if (!audition) x.clearHistory();
        if (!x.engine)
            x.layout = layoutOf(getBusesLayout());
        auto mode = std::holds_alternative<DawState>(decoded.value->core) ? RigLoadMode::restoreDaw
                                                                          : RigLoadMode::replaceRig;
        x.preflight(*decoded.value, mode, true);
        // Nor are its tone matches' captures; a switch keeps those its rig keeps (as an edit does).
        std::vector<std::string> keptMatches;
        if (audition)
            for (const auto &node : presetOf(*decoded.value).graph.nodes) keptMatches.push_back(node.instanceId);
        const auto forgotten = x.taps->forgetToneMatches(keptMatches);
        std::optional<PlanTicket> accepted;
        if (x.engine) {
            const auto result = keepOnThrow(*x.taps, forgotten, [&] { return x.publish(*decoded.value, mode, true, true); });
            if (result.outcome != RequestOutcome::accepted) {
                x.taps->keepToneMatches(forgotten);
                return std::nullopt;
            }
            x.explicitRestore = result.ticket;
            accepted = result.ticket;
        } else if (audition)
            throw std::runtime_error("Not prepared");
        else
            for (std::size_t i = 0; i < hostSlotCount; ++i) {
                const auto before = x.parameters[i]->snapshot();
                x.parameters[i]->restore(decoded.value->hostValues[i], before);
                x.consumed[i] = static_cast<std::uint32_t>(before >> 32);
            }
        x.configured = std::move(*decoded.value);
        ++x.editEpoch;
        x.custom = true;
        x.pickerLayout.reset();
        if (!audition) { // An A/B switch plays another version of the same document.
            x.clearBankBinding();
            x.presetStatus = "Current host sound is not linked to a bank preset";
            x.auditionOriginal.clear(); // The host's state is the rig now.
            x.savedSound.reset();
        }
        const auto requested = inspectRig(presetOf(x.configured), controlsOf(x.configured), x.layout);
        x.requestedAmpPath = requested.ampPath;
        x.requestedCabPath = requested.cabPath;
        x.error.clear();
        return accepted;
    } catch (const std::exception &e) {
        x.error = e.what();
    }
    return std::nullopt;
}
std::optional<DawState> BesselProcessor::readAppliedState() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->engine ? impl_->engine->readDawState() : std::nullopt;
}
std::string BesselProcessor::lastError() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->error;
}
void BesselProcessor::setTapTempo(double beatsPerMinute) noexcept {
    if (std::isfinite(beatsPerMinute) && beatsPerMinute >= 20 && beatsPerMinute <= 300)
        impl_->tappedTempo.store(beatsPerMinute, std::memory_order_relaxed);
}
double BesselProcessor::tempoInForce() const noexcept {
    if (impl_->hostTempo.load(std::memory_order_relaxed)) return impl_->lastTempo.load(std::memory_order_relaxed);
    if (const auto tapped = impl_->tappedTempo.load(std::memory_order_relaxed); tapped > 0) return tapped;
    const auto last = impl_->lastTempo.load(std::memory_order_relaxed);
    return last > 0 ? last : 120.0;
}
bool BesselProcessor::tempoFromHost() const noexcept { return impl_->hostTempo.load(std::memory_order_relaxed); }
MeterFrame BesselProcessor::readMeters() const noexcept {
    for (int attempt = 0; attempt < 3; ++attempt) {
        const auto before = impl_->meterSequence.load();
        if (!before || before % 2) continue;
        MeterFrame frame{impl_->meterValues[0].load(), impl_->meterValues[1].load(),
                         impl_->meterValues[2].load(), impl_->meterValues[3].load(), {}, {}, before};
        for (std::size_t i = 0; i < 4; ++i) {
            frame.inputPairPeaks[i] = impl_->pairPeaks[i].load();
            frame.outputPairPeaks[i] = impl_->pairPeaks[4 + i].load();
        }
        const auto available = impl_->metersAvailable.load();
        if (before == impl_->meterSequence.load()) return available ? frame : MeterFrame{};
    }
    return {};
}
EditorState BesselProcessor::readEditorState() const {
    auto &x = *impl_;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock()) {
        std::lock_guard cache(x.editorCacheMutex);
        auto state = x.editorCache;
        state.requestedGain = x.parameters[0]->getValue() * 32.f - 16.f;
        state.supportedGain = false;
        state.assetEditingAvailable = false;
        state.editToken.reset();
        state.swapToken.reset();
        state.assetLoading = x.assetLoading.load();
        state.editorBusy = x.editorBusy.load();
        state.pending = true;
        state.contended = true;
        return state;
    }
    EditorState state;
    x.resolveBankBinding();
    x.flushParameters();
    // Before any edit can be made on it (edits need the token this read gives).
    x.adoptSound(layoutOf(getBusesLayout()));
    // A host may send no audio at all (Logic: transport stopped and another
    // track selected). Whatever waits for the next audio block would then
    // wait indefinitely, so after a quiet period run silent blocks here.
    if (const int delay = idleApplyMilliseconds.load(); delay >= 0 && x.engine && !isNonRealtime()) {
        const auto waiting = [&] {
            return x.graphPending() || !x.inFlight.empty() || !x.parameterBacklog.empty() || x.manualWaiting();
        };
        const auto blocks = x.audioBlocks.load(std::memory_order_relaxed);
        const auto now = std::chrono::steady_clock::now();
        if (!waiting() || blocks != x.seenBlocks) {
            x.seenBlocks = blocks;
            x.seenAt = now;
        } else if (now - x.seenAt >= std::chrono::milliseconds(delay)) {
            bool audioBack = false;
            for (int pass = 0; pass < 16 && waiting(); ++pass) {
                int free = Impl::consumerFree;
                if (!x.consumer.compare_exchange_strong(free, Impl::consumerIdle, std::memory_order_seq_cst)) {
                    audioBack = true;
                    break;
                }
                x.idleBuffer.clear();
                const_cast<BesselProcessor *>(this)->render(x.idleBuffer, true);
                // No host block to carry it: a Scene entered here sends nothing, now or later.
                (void)x.engine->takeSceneMidi();
                x.consumer.store(Impl::consumerFree, std::memory_order_seq_cst);
                x.flushParameters();
            }
            // A manual edit the engine still has not applied after these blocks was refused when
            // it ran (an owner took the target meanwhile): stop waiting for it.
            if (!audioBack && x.manualWaiting()) x.manualSequence = 0;
        }
    }
    state.error = x.error;
    state.requestedGain = x.parameters[0]->getValue() * 32.f - 16.f;
    const auto active = x.engine ? x.engine->readApplied() : AppliedSnapshot{};
    auto applied = x.engine ? x.engine->readDawState() : std::nullopt;
    state.prepared = applied.has_value();
    state.pending = x.gate.load(std::memory_order_acquire) != 0 ||
        (x.engine && (active.ticket != x.latest || !applied ||
                     applied->applied.generation != active.generation));
    state.assetLoading = x.assetLoading.load();
    state.editorBusy = x.editorBusy.load();
    if (state.editorBusy && x.editorJob.load() == Impl::EditorJob::load) state.pending = true;
    state.namAvailable = BESSEL_ENABLE_NAM;
    // While a restored project state waits for an audio block, show that
    // rig (read only: no edit token is issued while pending) rather than the
    // one it replaces.
    // Only for a state the host restored: an edit made here keeps showing
    // the applied rig until it takes effect, with the request described by
    // the requested paths.
    const bool awaiting = x.engine && x.awaited && x.latest && x.explicitRestore == x.latest &&
                          x.graphPending() && !state.editorBusy;
    const auto &preset = awaiting ? presetOf(*x.awaited)
                       : applied ? applied->committed : presetOf(x.configured);
    const auto &controls = awaiting ? controlsOf(*x.awaited)
                         : applied ? applied->applied.document : preset.controls;
    // The Scene in force: the applied one, else the one a saved frame was left in.
    const std::string *scene = nullptr;
    if (awaiting) { if (const auto *daw = std::get_if<DawState>(&x.awaited->core)) scene = &daw->applied.state.sceneId; }
    else if (applied) scene = &applied->applied.state.sceneId;
    else if (const auto *daw = std::get_if<DawState>(&x.configured.core)) scene = &daw->applied.state.sceneId;
    auto serial = inspectRig(preset, controls, layoutOf(getBusesLayout()), scene);
    state.scenesEnabled = !controls.scenes.empty();
    for (std::size_t i = 0; i < controls.scenes.size(); ++i)
        if (controls.scenes[i].id == (scene ? *scene : controls.defaultScene))
            state.scene = static_cast<std::int32_t>(i);
    // Scenes exist but none is selected (they were just turned on), or the
    // one asked for when turning them on is not in force yet: select it, once.
    if (applied && !awaiting && state.scenesEnabled && !x.graphPending()) {
        if (x.wantedScene && *x.wantedScene == applied->applied.state.sceneId) x.wantedScene.reset();
        const auto wanted = x.wantedScene ? *x.wantedScene
            : applied->applied.state.sceneId.empty() ? controls.defaultScene : std::string{};
        const auto selects = [](const ControlCommand &c) { return c.kind == ControlCommandKind::scene; };
        if (!wanted.empty() && std::none_of(x.parameterBacklog.begin(), x.parameterBacklog.end(), selects) &&
            std::none_of(x.inFlight.begin(), x.inFlight.end(), selects)) {
            ControlCommand select;
            select.kind = ControlCommandKind::scene;
            select.id = wanted;
            x.parameterBacklog.push_back(std::move(select));
            x.flushParameters();
        }
    }
    state.rigName = preset.graph.rigId;
    state.ampPath = serial.ampPath;
    state.cabPath = serial.cabPath;
    bool ampSeen = false, cabSeen = false;
    for (const auto &node : serial.nodes) {
        if (node.instanceId == "amp") ampSeen = true;
        if (node.instanceId == "cab") { cabSeen = true; if (!ampSeen) state.assetOrder = SerialAssetOrder::cabThenAmp; }
    }
    state.nodes = std::move(serial.nodes);
    for (const auto &macro : controls.macros) {
        EditorMacro shown{macro.id, macro.targets};
        for (const auto &map : controls.bindings)
            if (map.macroId == macro.id)
                if (const auto key = midiCcKey(map.sourceId)) {
                    shown.midiChannel = static_cast<std::int32_t>((key - 1) / 128 + 1);
                    shown.midiController = static_cast<std::int32_t>((key - 1) % 128);
                    shown.midiTakeover = map.takeover;
                }
        if (applied && !awaiting)
            for (const auto &readback : applied->applied.state.macros)
                if (readback.id == macro.id) {
                    shown.position = readback.position;
                    shown.hasPosition = readback.hasValue;
                }
        state.macros.push_back(std::move(shown));
    }
    state.modifiers = controls.modifiers;
    for (const auto &scene : controls.scenes) state.sceneMidi.push_back(scene.midi);
    state.sceneMidiResend = controls.sceneMidiResend;
    state.sceneRevert = controls.sceneRevert;
    state.performanceControls = controls.performance;
    // A parameter its MIDI CC is moving shows the value it sounds at.
    const auto heard = [&](const std::string &instance, std::vector<EditorParameter> &parameters) {
        if (!applied || awaiting) return;
        for (auto &parameter : parameters) {
            if (parameter.hostSlot >= 0) continue; // Its own map or a macro's.
            for (const auto &readback : applied->applied.state.parameters)
                if (readback.address == ParameterAddress{instance, parameter.id} &&
                    readback.source == ControlSource::physical) {
                    parameter.value = readback.effectiveValue;
                    parameter.midiOwns = true;
                }
        }
    };
    for (auto &node : state.nodes) heard(node.instanceId, node.parameters);
    for (auto &junction : serial.junctions) heard(junction.instanceId, junction.parameters);
    for (auto &marker : serial.inputs) heard(marker.endpointId, marker.parameters);
    // An automated parameter shows what the host parameter currently asks for, mapped as the
    // engine maps it (a log parameter on its log scale: a frequency's host position is not linear).
    const auto hostShown = [&](EditorParameter &parameter) {
        const auto position = x.parameters[static_cast<std::size_t>(parameter.hostSlot)]->getValue();
        const auto mapped = parameter.logarithmic && parameter.minimum > 0 && parameter.maximum > parameter.minimum
            ? static_cast<float>(parameter.minimum * std::pow(static_cast<double>(parameter.maximum) / parameter.minimum, position))
            : parameter.minimum + position * (parameter.maximum - parameter.minimum);
        parameter.value = parameter.discrete ? std::round(mapped) : std::clamp(mapped, parameter.minimum, parameter.maximum);
    };
    for (auto &node : state.nodes)
        for (auto &parameter : node.parameters)
            if (parameter.hostSlot >= 0) hostShown(parameter);
    for (auto &junction : serial.junctions)
        for (auto &parameter : junction.parameters)
            if (parameter.hostSlot >= 0) hostShown(parameter);
    // A slot whose module was removed keeps occupying its number; free it.
    if (applied && serial.supported && !x.graphPending()) {
        x.flushParameters(); // Drops posted commands the audio thread has applied.
        for (const auto &slot : controls.hostSlots) {
            if (!slot.occupied || slot.targetValid || slot.slot == 0) continue;
            // Once only: a release already queued or posted (not applied yet)
            // must not be repeated, or the repeat could undo a new mapping
            // given this slot number in the meantime.
            const auto releases = [&](const ControlCommand &c) {
                return c.kind == ControlCommandKind::releaseHost && c.hostSlot == slot.slot;
            };
            if (std::any_of(x.parameterBacklog.begin(), x.parameterBacklog.end(), releases) ||
                std::any_of(x.inFlight.begin(), x.inFlight.end(), releases)) continue;
            ControlCommand release;
            release.kind = ControlCommandKind::releaseHost;
            release.hostSlot = slot.slot;
            x.parameterBacklog.push_back(std::move(release));
        }
        x.flushParameters();
    }
    if (serial.supported) {
        state.connections = std::move(serial.connections); // As edits see it (tracks).
        state.junctions = std::move(serial.junctions);
        state.tracks = serial.tracks;
        state.aux = std::move(serial.aux);
        state.routingLocked = std::move(serial.routingLocked);
        state.inputId = serial.inputId;
        state.outputId = serial.outputId;
        state.inputs = std::move(serial.inputs);
        state.outputs = std::move(serial.outputs);
        state.inputRows = preset.graph.inputRows;
        state.outputRows = preset.graph.outputRows;
        for (auto *markers : {&state.inputs, &state.outputs}) // As for modules: an automated value is the host's.
          for (auto &marker : *markers)
            for (auto &parameter : marker.parameters)
                if (parameter.hostSlot >= 0) hostShown(parameter);
    }
    const auto carried = layoutOf(getBusesLayout());
    for (std::int32_t pair = 0; pair < interfacePairs; ++pair) {
        state.inputs[pair].available = interfaceAvailable(true, pair, carried);
        state.outputs[pair].available = interfaceAvailable(false, pair, carried);
    }
    state.requestedAmpPath = state.assetLoading || state.pending ? x.requestedAmpPath : state.ampPath;
    state.requestedCabPath = state.assetLoading || state.pending ? x.requestedCabPath : state.cabPath;
    state.supportedGain = serial.supported && !state.pending && !state.assetLoading;
    state.assetEditingAvailable = state.supportedGain && !state.editorBusy;
    if (state.assetEditingAvailable) {
        state.canUndo = !x.undoStack.empty();
        state.canRedo = !x.redoStack.empty();
        state.editToken = x.editToken();
        if (ampSeen && cabSeen) state.swapToken = state.editToken;
    }
    state.bankRoot = x.bankRoot; state.bank = x.bank;
    state.presetTags = x.presetTags; state.presetTagsError = x.presetTagsError;
    state.performance = x.performance; state.performanceError = x.performanceError;
    state.setlistPosition = x.setlistPosition;
    state.footLayout = x.footLayout; state.footPage = x.footPage;
    state.tunerToggles = x.tunerToggles.load();
    state.activePresetSlot = x.activePresetSlot; state.activePresetToken = x.activePresetToken;
    state.activePresetName = x.activePresetName; state.presetStatus = x.presetStatus;
    if (state.supportedGain && applied)
        for (const auto &value : applied->applied.state.parameters)
            if (value.address.instanceId == "g" && value.address.parameterId == "gain")
                state.appliedGain = value.effectiveValue;
    // What each Host Slot automates in the rig shown, for the host's own
    // parameter list (applied below, outside the lock).
    std::array<std::optional<HostParameter::Target>, hostSlotCount> targets;
    const auto name = [&](const std::string &id, const std::string &type,
                          const std::vector<EditorParameter> &parameters) {
        for (const auto &parameter : parameters)
            if (parameter.hostSlot > 0) {
                juce::StringArray choices;
                for (const auto &choice : parameter.choices) choices.add(choice);
                targets[static_cast<std::size_t>(parameter.hostSlot)] = HostParameter::Target{
                    editorModuleTitle(id, type) + " " + editorParameterCaption(parameter.id),
                    juce::String(parameter.unit), parameter.minimum, parameter.maximum, parameter.discrete,
                    std::move(choices), parameter.logarithmic};
            }
    };
    for (const auto &node : state.nodes) name(node.instanceId, node.typeId, node.parameters);
    for (const auto &junction : state.junctions)
        name(junction.instanceId, "utility.merge", junction.parameters);
    for (const auto &marker : state.inputs)
        if (!marker.endpointId.empty()) name(marker.endpointId, "utility.input", marker.parameters);
    {
        std::lock_guard cache(x.editorCacheMutex);
        x.editorCache = state;
    }
    // Modules may change the rig's latency (a model run at another sample
    // rate, for one). Tell the host once it is applied, outside the lock:
    // host listeners may call back into the processor.
    std::optional<int> latency;
    if (x.engine && !x.graphPending())
        latency = static_cast<int>(x.engine->readApplied().latencyFrames);
    lock.unlock();
    if (latency && *latency != getLatencySamples())
        const_cast<BesselProcessor *>(this)->setLatencySamples(*latency);
    bool renamed = false;
    for (std::size_t i = 1; i < hostSlotCount; ++i)
        renamed |= x.parameters[i]->describe(std::move(targets[i]));
    if (renamed)
        const_cast<BesselProcessor *>(this)->updateHostDisplay(
            ChangeDetails().withParameterInfoChanged(true));
    return state;
}
bool BesselProcessor::requestEditorAssets(std::string ampPath, std::string cabPath) {
    // Prime the short-lived readback cache before the background compiler can
    // hold mutex. A blocked read never waits for asset preparation.
    const auto shown = readEditorState();
    auto &x = *impl_;
    std::unique_lock lifecycle(x.assetLifecycle, std::try_to_lock);
    if (!lifecycle.owns_lock()) return false;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock() || x.editorBusy.load()) return false;
    const auto buses = layoutOf(getBusesLayout());
    auto applied = x.engine ? x.engine->readDawState() : std::nullopt;
    const auto &preset = applied ? applied->committed : presetOf(x.configured);
    const auto &controls = applied ? applied->applied.document : preset.controls;
    if (x.graphPending() || !inspectRig(preset, controls, buses).supported) return false;
    if (!ampPath.empty() && !BESSEL_ENABLE_NAM) {
        x.error = "NAM support is not available in this build";
        return false;
    }
    return x.startGraphJob(buses, shown, preset, ampPath, cabPath, true,
        [ampPath, cabPath, channels = buses.mainInputs](RigPreset &candidate) {
            applyNamedAsset(candidate, "amp", true, ampPath, channels);
            applyNamedAsset(candidate, "cab", false, cabPath, channels);
        });
}
bool BesselProcessor::requestEditorModuleAsset(const std::string &instanceId, std::string path,
                                               NativeEditToken expected, bool micB) {
    const auto shown = readEditorState();
    auto &x = *impl_;
    std::unique_lock lifecycle(x.assetLifecycle, std::try_to_lock);
    if (!lifecycle.owns_lock()) return false;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock() || x.editorBusy.load()) return false;
    const auto buses = layoutOf(getBusesLayout());
    auto applied = x.engine ? x.engine->readDawState() : std::nullopt;
    RigPreset preset = applied ? applied->committed : presetOf(x.configured);
    hideLevels(preset.graph);
    const auto &controls = applied ? applied->applied.document : presetOf(x.configured).controls;
    if (x.graphPending() || !inspectRig(preset, controls, buses).supported ||
        expected != x.editToken()) return false;
    const auto *node = findNode(preset, instanceId.c_str());
    const bool amp = node && isAmpType(node->typeId);
    if (micB) {
        if (!node || node->typeId != "cab.ir") {
            x.error = "Only a Cab takes a microphone B file";
            return false;
        }
        return x.startGraphJob(buses, shown, preset, shown.ampPath, shown.cabPath, true,
            [instanceId, path](RigPreset &candidate) { applyMicB(candidate, instanceId, path); });
    }
    if (!node || path.empty() || (!amp && node->typeId != "cab.ir" && node->typeId != "ir.player")) {
        x.error = "Only a NAM amp, Cab IR or IR Player module takes a file";
        return false;
    }
    if (amp && !BESSEL_ENABLE_NAM) {
        x.error = "NAM support is not available in this build";
        return false;
    }
    return x.startGraphJob(buses, shown, preset, amp ? path : shown.ampPath, amp ? shown.cabPath : path, true,
        [instanceId, amp, path, channels = buses.mainInputs](RigPreset &candidate) {
            applyNamedAsset(candidate, instanceId.c_str(), amp, path, channels);
        });
}
bool BesselProcessor::requestEditorGraphEdit(EditorGraphEdit edit, NativeEditToken expected) {
    const auto shown = readEditorState();
    auto &x = *impl_;
    std::unique_lock lifecycle(x.assetLifecycle, std::try_to_lock);
    if (!lifecycle.owns_lock()) return false;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock() || x.editorBusy.load()) return false;
    const auto buses = layoutOf(getBusesLayout());
    auto applied = x.engine ? x.engine->readDawState() : std::nullopt;
    // Worked on as the editor shows it: the level trims off the grid, an older free-cable rig
    // laid out on tracks with the same cables (the first edit saves it so).
    RigPreset tidy = applied ? applied->committed : presetOf(x.configured);
    hideLevels(tidy.graph);
    const auto &controls = applied ? applied->applied.document : presetOf(x.configured).controls;
    // The edit must target exactly the rig the caller was shown: a newer host
    // restore, preset, edit or lifecycle change invalidates its token.
    if (x.graphPending() || !inspectRig(tidy, controls, buses).supported ||
        expected != x.editToken()) return false;
    auto tracks = normalizeTracks(tidy);
    if (!tracks) {
        x.error = "This preset's routing is an older free-cable layout that does not fit on four tracks: it plays as "
                  "it is, but its routing cannot be edited (" + diagnostic(tracks.diagnostics) + ")";
        return false;
    }
    const RigPreset preset = std::move(*tracks.value);
    using Kind = EditorGraphEdit::Kind;
    // An older rig saved as the tracks it is shown on: the same cables, so the same sound.
    if (edit.kind == Kind::convert) {
        if (preset.graph == tidy.graph) {
            x.error = "This routing is already on tracks";
            return false;
        }
        return x.startGraphJob(buses, shown, preset, shown.ampPath, shown.cabPath, false, [](RigPreset &) {});
    }
    // The level trims and the IN / OUT chains are not grid modules: nothing moves, swaps,
    // replaces or removes them. Utility Gain "g" carries Host Slot 001.
    const bool moduleEdit = edit.kind == Kind::swap || edit.kind == Kind::place || edit.kind == Kind::remove ||
                            edit.kind == Kind::replace;
    if (moduleEdit && (isLevelId(edit.first) || (edit.kind == Kind::swap && isLevelId(edit.second)))) {
        x.error = edit.first == "g" ? "Utility Gain carries Host Slot 001 and stays where it is"
                                    : "The input and output levels stay where they are";
        return false;
    }
    // Its automation slots go with a module that goes.
    const auto dropGone = [](RigPreset &candidate) {
        std::erase_if(candidate.controls.hostSlots, [&](const HostSlot &slot) {
            return slot.slot != 0 && !findNode(candidate, slot.address.instanceId.c_str());
        });
    };
    if (edit.kind == Kind::insert || edit.kind == Kind::replace) {
        const auto &types = editorModuleTypes();
        const auto type = std::find_if(types.begin(), types.end(),
            [&](const EditorModuleType &t) { return t.typeId == edit.typeId; });
        try {
            if (type == types.end()) throw std::runtime_error("Unknown module type");
            if (type->file.empty() != edit.assetPath.empty())
                throw std::runtime_error(type->file.empty() ? "This module takes no file" : "Choose a file for this module");
            // No cell given: the next empty cell after first on its track (after the input level:
            // on the track IN 1 feeds, from its first cell).
            if (edit.kind == Kind::insert && edit.slot < 0) {
                const bool outputLevel = isLevelId(edit.first) && edit.first != inputLevelId;
                if (outputLevel) throw std::runtime_error("Nothing goes behind the output level");
                if (edit.first != inputLevelId && std::none_of(preset.graph.nodes.begin(), preset.graph.nodes.end(),
                                                                [&](const NodeSpec &n) { return n.instanceId == edit.first; }))
                    throw std::runtime_error("Module not found");
                const auto layout = trackLayout(preset.graph);
                if (!layout) throw std::runtime_error(diagnostic(layout.diagnostics));
                std::int32_t row = 0, from = 0;
                for (std::int32_t r = 0; r < gridRows; ++r)
                    if (layout.value->rows[static_cast<std::size_t>(r)].source == TrackSource::input &&
                        layout.value->rows[static_cast<std::size_t>(r)].inputPair == 0) row = r;
                const auto after = std::find_if(preset.graph.nodes.begin(), preset.graph.nodes.end(),
                                                [&](const NodeSpec &n) { return n.instanceId == edit.first; });
                if (after != preset.graph.nodes.end() && after->layoutSlot >= 0 && after->layoutSlot < gridSlots) {
                    row = gridRow(after->layoutSlot);
                    from = gridColumn(after->layoutSlot) + 1;
                }
                const auto &items = layout.value->rows[static_cast<std::size_t>(row)].items;
                for (auto column = from; column < gridColumns && edit.slot < 0; ++column)
                    if (std::none_of(items.begin(), items.end(), [&](const TrackItem &i) { return !i.junction && i.at == column; }))
                        edit.slot = gridSlot(row, column);
                if (edit.slot < 0) throw std::runtime_error("No empty cell after it on its track");
            }
            if (edit.kind == Kind::insert && edit.slot >= gridSlots)
                throw std::runtime_error("Choose an empty cell for the module");
        } catch (const std::exception &failure) {
            x.error = failure.what();
            return false;
        }
        const bool amp = edit.typeId == "amp";
        if (amp && !BESSEL_ENABLE_NAM) {
            x.error = "NAM support is not available in this build";
            return false;
        }
        // The file-backed entries: "amp" (NAM), "cab" (Cab IR) and "ir.player".
        const std::string fileType = edit.typeId == "cab" ? "cab.ir" : edit.typeId;
        const std::string filePrefix = amp ? "amp" : edit.typeId == "cab" ? "cab" : "ir";
        const auto put = [edit](const RigPreset &candidate, NodeSpec node, std::optional<AssetReference> asset) {
            return edit.kind == Kind::replace ? replaceOnTrack(candidate, edit.first, std::move(node), std::move(asset))
                                              : addToTrack(candidate, std::move(node), std::move(asset));
        };
        if (!type->file.empty())
            return x.startGraphJob(buses, shown, preset, shown.ampPath, shown.cabPath, true,
                [edit, amp, fileType, filePrefix, put, dropGone, channels = buses.mainInputs](RigPreset &candidate) {
                    auto selected = readSelectedAsset(edit.assetPath, "");
                    // Replacing the picker's own "amp" / "cab" keeps that name.
                    const bool sameName = edit.kind == Kind::replace && edit.first == filePrefix;
                    NodeSpec node{sameName ? edit.first : freshInstanceId(candidate.graph, filePrefix),
                                  amp ? ampTypeOf(selected.bytes) : fileType, channels};
                    node.layoutSlot = edit.slot;
                    selected.reference.nodeId = node.instanceId;
                    adopt(put(candidate, std::move(node), std::move(selected.reference)), candidate);
                    dropGone(candidate);
                });
        // Readable identities from the catalogue caption: "gate", "eq", "delay"
        // (then "delay2", ...); "utility.gain" -> "gain".
        std::string prefix = edit.typeId.substr(edit.typeId.find('.') + 1);
        for (const auto &effect : effectTypes())
            if (effect.typeId == edit.typeId) {
                prefix.assign(effect.caption);
                for (auto &c : prefix) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
        NodeSpec node{freshInstanceId(preset.graph, prefix), edit.typeId, buses.mainInputs};
        node.layoutSlot = edit.slot;
        auto inserted = put(preset, std::move(node), std::nullopt);
        if (!inserted) {
            x.error = diagnostic(inserted.diagnostics);
            return false;
        }
        dropGone(*inserted.value);
        return x.startGraphJob(buses, shown, std::move(*inserted.value), shown.ampPath, shown.cabPath, false,
                               [](RigPreset &) {});
    }
    // An IN / OUT or an aux source of IN 2-4 / OUT 2-4 the rig has no endpoint for yet adds it
    // (with its level trim) first; one nothing uses afterwards goes again.
    RigPreset base = preset;
    const auto needInterface = [&](bool input, std::int32_t pair) -> bool {
        if (pair <= 0 || pair >= interfacePairs) return true;
        const auto id = interfaceEndpointId(input, pair);
        if (const auto *endpoint = findNode(base, id.c_str())) {
            if (endpoint->typeId == (input ? "utility.input" : "utility.output")) addInterfaceLevel(base, input, pair, buses);
            return true;
        }
        if (!interfaceAvailable(input, pair, buses)) {
            x.error = std::string(input ? "IN " : "OUT ") + std::to_string(pair + 1) + " carries no audio in this plug-in";
            return false;
        }
        try {
            addInterface(base, input, pair, buses);
        } catch (const std::exception &failure) {
            x.error = failure.what();
            return false;
        }
        return true;
    };
    if (edit.kind == Kind::input && !needInterface(true, edit.pair)) return false;
    if (edit.kind == Kind::output && !needInterface(false, edit.pair)) return false;
    if (edit.kind == Kind::aux)
        for (std::int32_t pair = 1; pair < interfacePairs; ++pair)
            if (edit.second == interfaceEndpointId(true, pair) && !needInterface(true, pair)) return false;
    const auto source = edit.pair >= 0 ? TrackSource::input : edit.pair == trackNeighbour ? TrackSource::row : TrackSource::none;
    const auto sink = edit.pair >= 0 ? TrackSink::output
                    : edit.pair == trackNeighbour ? TrackSink::row
                    : edit.pair == trackMerge ? TrackSink::merge : TrackSink::none;
    auto edited = edit.kind == Kind::swap ? swapNodes(base, edit.first, edit.second)
                : edit.kind == Kind::place ? moveOnTracks(base, edit.first, edit.slot)
                : edit.kind == Kind::remove ? removeFromTrack(base, edit.first)
                : edit.kind == Kind::input ? setTrackInput(base, edit.row, source, std::max(edit.pair, -1))
                : edit.kind == Kind::output ? setTrackOutput(base, edit.row, sink, std::max(edit.pair, -1))
                : edit.kind == Kind::split ? addSplit(base, edit.row, edit.gap)
                : edit.kind == Kind::junction ? moveJunction(base, edit.first, edit.gap)
                : edit.kind == Kind::unsplit
                    ? removeSplit(base, edit.first, edit.keep ? SplitRemoval::keepChildInParent : SplitRemoval::discardChild)
                : setAuxInput(base, edit.first, edit.firstPort, edit.second, edit.secondPort);
    if (!edited) {
        x.error = diagnostic(edited.diagnostics);
        return false;
    }
    dropIdleInterfaces(*edited.value); // After any edit: a pair nothing uses goes.
    dropGone(*edited.value);
    return x.startGraphJob(buses, shown, std::move(*edited.value), shown.ampPath, shown.cabPath,
                           false, [](RigPreset &) {});
}
juce::String editorModuleTitle(const std::string &instanceId, const std::string &typeId) {
    if (typeId == "utility.split") return "Split";
    if (typeId == "utility.merge") return "Merge";
    if (typeId == "utility.shunt") return "Shunt";
    if (typeId == "utility.gain" && instanceId == inputLevelId) return "Input Level";
    if (typeId == "utility.gain" && instanceId == outputLevelId) return "Output Level";
    for (std::int32_t pair = 1; pair < interfacePairs; ++pair)
        for (const bool input : {true, false})
            if (typeId == "utility.gain" && instanceId == interfaceLevelId(input, pair))
                return juce::String(input ? "IN" : "OUT") + juce::String(pair + 1) + " Level";
    juce::String title = typeId == "utility.gain" ? "Utility Gain"
        : isAmpType(typeId) ? "NAM Amp" : typeId == "cab.ir" ? "Cab IR" : typeId == "ir.player" ? "IR Player"
        : juce::String(typeId);
    bool catalogued = false;
    for (const auto &type : BesselProcessor::editorModuleTypes())
        if (type.typeId == typeId && type.file.empty() && type.typeId != "utility.gain") {
            title = type.title;
            catalogued = true;
        }
    // Name the instance only where the title alone would be ambiguous: a
    // second module of a kind ("delay2") or one without a catalogue title.
    const bool numbered = !instanceId.empty() && std::isdigit(static_cast<unsigned char>(instanceId.back()));
    if (instanceId != "g" && instanceId != "amp" && instanceId != "cab" && (numbered || !catalogued))
        title += " (" + juce::String(instanceId) + ")";
    return title;
}
juce::String editorParameterCaption(const std::string &id) {
    // Amp heads (schema 10): the Expert page's settings read as the control they are.
    if (id.rfind("ex_", 0) == 0) return editorParameterCaption(id.substr(3));
    if (id.rfind("geq_", 0) == 0 && id != "geq_on") {
        const auto hz = juce::String(id.substr(4)).getIntValue();
        return hz >= 1000 ? juce::String(hz / 1000.0, 1) + " kHz" : juce::String(hz) + " Hz";
    }
    if (id == "geq_on") return "GEQ";
    if (id == "normal") return "Normal vol";
    if (id == "od_drive") return "OD drive";
    if (id == "pab") return "PAB";
    if (id == "aggr") return "Aggression";
    if (id == "rock") return "Jazz/Rock";
    if (id == "cut") return "Tone cut";
    // Catalogue drives (schema 10): the cut-type Bass / Treble of one model, its two switches.
    if (id == "bass_cut") return "Bass";
    if (id == "treble_cut") return "Treble";
    if (id == "hp_lp") return "HP/LP";
    if (id == "low_peak") return "Low";
    if (id == "high_peak") return "High";
    // Catalogue compressors and delays (3C).
    if (id == "fet_attack") return "Attack";
    if (id == "fet_release") return "Release";
    if (id == "fet_ratio") return "Ratio";
    if (id == "wow_flutter") return "Wow/Flutter";
    // Catalogue cabs (Phase 4): each microphone's voicing and placement.
    if (id == "mic_a" || id == "mic_b") return id == "mic_a" ? "Mic A" : "Mic B";
    if (id.rfind("mic_", 0) == 0 && id.size() > 6) return juce::String::charToString(static_cast<juce::juce_wchar>(std::toupper(static_cast<unsigned char>(id[4])))) + " " + juce::String(id.substr(6));
    if (id == "attack_sw") return "Attack";
    if (id == "level_a") return "Upper path";
    if (id == "level_b") return "Lower path";
    // Multiband compressor: its crossovers and "l_" / "m_" / "h_" band parameters.
    if (id == "low_x") return "Low crossover";
    if (id == "high_x") return "High crossover";
    if (id.size() > 2 && id[1] == '_' && (id[0] == 'l' || id[0] == 'm' || id[0] == 'h'))
        return juce::String(id[0] == 'l' ? "Low " : id[0] == 'm' ? "Mid " : "High ") +
               juce::String(id.substr(2)).replaceCharacter('_', ' ');
    // Graphic EQ "band_<centre>": the centre ("31.5 Hz", "1 kHz").
    if (id.rfind("band_", 0) == 0) {
        const auto centre = juce::String(id.substr(5));
        if (centre == "31") return "31.5 Hz";
        return centre.endsWith("k") ? centre.dropLastCharacters(1) + " kHz" : centre + " Hz";
    }
    // Parametric EQ "b<n>_<name>": "Band <n> <name>"; Multitap "t<n>_<name>": "Tap <n> <name>".
    // Resonator "v<n>_<name>": "Voice <n> <name>".
    if (id.size() > 3 && (id[0] == 'b' || id[0] == 't' || id[0] == 'v') && id[1] >= '1' && id[1] <= '9' && id[2] == '_')
        return (id[0] == 'b' ? "Band " : id[0] == 't' ? "Tap " : "Voice ") + juce::String::charToString(id[1]) + " " +
               juce::String(id.substr(3)).replaceCharacter('_', ' ');
    if (id.rfind("ratio_", 0) == 0) return "Line " + juce::String(id.substr(6)) + " ratio"; // Matrix Delay.
    auto words = juce::String(id).replaceCharacter('_', ' ');
    return words.substring(0, 1).toUpperCase() + words.substring(1);
}
const std::vector<EditorModuleType> &BesselProcessor::editorModuleTypes() {
    static const std::vector<EditorModuleType> types = [] {
        std::vector<EditorModuleType> all{{"amp", "NAM Amp", "Amp", "nam"}, {"cab", "Cab IR", "Cab", "wav"},
                                          {"ir.player", "IR Player", "Cab", "wav"}};
        for (const auto &effect : effectTypes())
            all.push_back({std::string(effect.typeId), std::string(effect.title), std::string(effect.category), {}});
        all.push_back({"utility.gain", "Gain", "Utility", {}});
        return all;
    }();
    return types;
}
namespace {
// What the editor may do with one parameter right now. Caller holds the mutex.
struct ParameterTarget {
    ParameterDefinition definition;
    float value{};              // Shown base or host-mapped value.
    std::int32_t hostSlot{-1};  // Applied mapping.
    std::vector<bool> occupied; // Applied slot occupancy, valid or not.
    bool settling{};            // Its mapping change is with the engine but not applied yet.
};
}
struct BesselProcessor::ParameterLookup {
    static std::optional<ParameterTarget> find(BesselProcessor &p, const std::string &instanceId,
                                               const std::string &parameterId) {
        auto &x = *p.impl_;
        if (x.editorBusy.load() || x.graphPending()) return {};
        auto applied = x.engine ? x.engine->readDawState() : std::nullopt;
        const auto &preset = applied ? applied->committed : presetOf(x.configured);
        const auto &controls = applied ? applied->applied.document : controlsOf(x.configured);
        const std::string *scene = nullptr;
        if (applied) scene = &applied->applied.state.sceneId;
        else if (const auto *daw = std::get_if<DawState>(&x.configured.core)) scene = &daw->applied.state.sceneId;
        const auto view = inspectRig(preset, controls, layoutOf(p.getBusesLayout()), scene);
        if (!view.supported) return {};
        const auto node = std::find_if(preset.graph.nodes.begin(), preset.graph.nodes.end(),
            [&](const NodeSpec &n) { return n.instanceId == instanceId; });
        if (node == preset.graph.nodes.end()) return {};
        ParameterTarget target;
        bool found = false;
        for (const auto &definition : editableParameters(*node))
            if (definition.id == parameterId) { target.definition = definition; found = true; }
        if (!found) return {};
        const auto take = [&](const std::string &id, const std::vector<EditorParameter> &parameters) {
            if (id == instanceId)
                for (const auto &parameter : parameters)
                    if (parameter.id == parameterId) {
                        target.value = parameter.value;
                        target.hostSlot = parameter.hostSlot;
                    }
        };
        for (const auto &shown : view.nodes) take(shown.instanceId, shown.parameters);
        for (const auto &junction : view.junctions) take(junction.instanceId, junction.parameters);
        for (const auto &marker : view.inputs) take(marker.endpointId, marker.parameters);
        target.occupied.assign(hostSlotCount, false);
        for (const auto &slot : controls.hostSlots)
            if (slot.occupied && slot.slot < hostSlotCount) target.occupied[slot.slot] = true;
        // Requests not applied yet count as done, so a quick second request
        // neither doubles a mapping nor writes to a slot being released.
        x.flushParameters();
        const auto overlay = [&](const std::vector<ControlCommand> &commands, bool posted) {
            for (const auto &command : commands) {
                if (command.kind == ControlCommandKind::bindHost) {
                    target.occupied[command.hostSlot] = true;
                    if (command.address == ParameterAddress{instanceId, parameterId}) {
                        target.hostSlot = static_cast<std::int32_t>(command.hostSlot);
                        target.settling |= posted;
                    }
                } else if (command.kind == ControlCommandKind::releaseHost) {
                    target.occupied[command.hostSlot] = false;
                    if (target.hostSlot == static_cast<std::int32_t>(command.hostSlot)) {
                        target.hostSlot = -1;
                        target.settling |= posted;
                    }
                }
            }
        };
        overlay(x.inFlight, true);
        overlay(x.parameterBacklog, false);
        if (target.hostSlot >= 0)
            if (const auto mapped = denormalizeParameter(target.definition,
                    x.parameters[static_cast<std::size_t>(target.hostSlot)]->getValue()))
                target.value = *mapped;
        return target;
    }
};
bool BesselProcessor::requestEditorParameter(const std::string &instanceId,
                                            const std::string &parameterId, float value) {
    auto &x = *impl_;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock()) return false;
    const auto target = ParameterLookup::find(*this, instanceId, parameterId);
    // While a mapping change is between the queue and the audio thread, an
    // edit would land on the wrong side of it; the caller's next request works.
    if (!target || target->settling || !acceptsValue(target->definition, value)) return false;
    const ParameterAddress address{instanceId, parameterId};
    if (target->hostSlot >= 0) {
        const auto normalized = normalizeParameter(target->definition, value);
        if (!normalized) return false;
        // A mapping still waiting in the queue starts from the latest value.
        for (auto &command : x.parameterBacklog)
            if (command.kind == ControlCommandKind::bindHost && command.address == address)
                command.value = *normalized;
        auto *parameter = x.parameters[static_cast<std::size_t>(target->hostSlot)];
        lock.unlock(); // Host listeners may call back into the processor.
        parameter->setValueNotifyingHost(*normalized);
        return true;
    }
    if (x.engine) {
        // Coalesce with a queued edit of the same target, but never across a
        // mapping change queued after it.
        auto queued = x.parameterBacklog.end();
        for (auto it = x.parameterBacklog.begin(); it != x.parameterBacklog.end(); ++it)
            if (it->kind != ControlCommandKind::manual) queued = x.parameterBacklog.end();
            else if (it->address == address) queued = it;
        if (queued != x.parameterBacklog.end()) queued->value = value;
        else {
            ControlCommand command;
            command.kind = ControlCommandKind::manual;
            command.address = address;
            command.value = value;
            x.parameterBacklog.push_back(std::move(command));
        }
        x.flushParameters();
        return true;
    }
    // Unprepared: the configured document is the sound. A restored project
    // frame is first folded into a plain preset so the edit has one home.
    if (const auto *daw = std::get_if<DawState>(&x.configured.core))
        x.configured.core = currentPreset(daw->committed, daw->applied);
    storeValue(std::get<RigPreset>(x.configured.core), address, value);
    x.custom = true;
    return true;
}
bool BesselProcessor::requestEditorParameters(const std::string &instanceId,
                                             const std::vector<std::pair<std::string, float>> &values) {
    auto &x = *impl_;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock()) return false;
    // Every value checked first: one that cannot be taken leaves all of them as they were.
    for (const auto &[id, value] : values) {
        const auto target = ParameterLookup::find(*this, instanceId, id);
        if (!target || target->settling || target->hostSlot >= 0 || !acceptsValue(target->definition, value)) return false;
    }
    for (const auto &[id, value] : values) {
        const ParameterAddress address{instanceId, id};
        if (x.engine) {
            auto queued = x.parameterBacklog.end();
            for (auto it = x.parameterBacklog.begin(); it != x.parameterBacklog.end(); ++it)
                if (it->kind != ControlCommandKind::manual) queued = x.parameterBacklog.end();
                else if (it->address == address) queued = it;
            if (queued != x.parameterBacklog.end()) queued->value = value;
            else {
                ControlCommand command;
                command.kind = ControlCommandKind::manual;
                command.address = address;
                command.value = value;
                x.parameterBacklog.push_back(std::move(command));
            }
        } else {
            if (const auto *daw = std::get_if<DawState>(&x.configured.core))
                x.configured.core = currentPreset(daw->committed, daw->applied);
            storeValue(std::get<RigPreset>(x.configured.core), address, value);
            x.custom = true;
        }
    }
    if (x.engine) x.flushParameters();
    return true;
}
std::optional<ToneMatchReading> BesselProcessor::readToneMatch(const std::string &instanceId) const {
    const auto status = impl_->taps->findToneMatch(instanceId);
    if (!status) return std::nullopt;
    const double rate = getSampleRate() > 0 ? getSampleRate() : 48000;
    return ToneMatchReading{static_cast<double>(status->referenceFrames.load(std::memory_order_relaxed)) / rate,
                            static_cast<double>(status->localFrames.load(std::memory_order_relaxed)) / rate,
                            status->capturingReference.load(std::memory_order_relaxed),
                            status->capturingLocal.load(std::memory_order_relaxed)};
}
bool BesselProcessor::requestToneMatch(const std::string &instanceId) {
    const auto status = impl_->taps->findToneMatch(instanceId);
    const auto setError = [&](std::string message) {
        if (std::unique_lock lock(impl_->mutex, std::try_to_lock); lock.owns_lock()) impl_->error = std::move(message);
        return false;
    };
    if (!status) return setError("This module has captured nothing yet");
    const auto referenceFrames = status->referenceFrames.load(), localFrames = status->localFrames.load();
    const double rate = getSampleRate() > 0 ? getSampleRate() : 48000;
    if (static_cast<double>(referenceFrames) < toneMatchMinimumSeconds * rate || static_cast<double>(localFrames) < toneMatchMinimumSeconds * rate)
        return setError("Capture both the reference and the local sound first (at least a second each)");
    std::array<double, toneMatchBands> reference{}, local{};
    for (std::size_t k = 0; k < toneMatchBands; ++k) {
        reference[k] = status->reference[k].load() / static_cast<double>(referenceFrames);
        local[k] = status->local[k].load() / static_cast<double>(localFrames);
    }
    if (*std::max_element(reference.begin(), reference.end()) <= toneMatchFloor || *std::max_element(local.begin(), local.end()) <= toneMatchFloor)
        return setError("The reference or the local capture was silent: capture again with sound on both");
    int smoothing = 0;
    for (const auto &node : readEditorState().nodes)
        if (node.instanceId == instanceId)
            for (const auto &p : node.parameters) if (p.id == "smoothing") smoothing = static_cast<int>(p.value);
    const auto curve = toneMatchCurve(reference, local, smoothing, rate);
    std::vector<std::pair<std::string, float>> values;
    for (std::size_t k = 0; k < toneMatchBands; ++k) values.push_back({"c_" + std::to_string(k), curve[k]});
    if (!requestEditorParameters(instanceId, values)) return setError("The curve could not be applied now; try again");
    return true;
}
bool BesselProcessor::requestEditorAutomation(const std::string &instanceId,
                                             const std::string &parameterId, bool assign) {
    auto &x = *impl_;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock()) return false;
    const auto target = ParameterLookup::find(*this, instanceId, parameterId);
    if (!target) return false;
    if (assign == (target->hostSlot >= 0)) return true;
    const ParameterAddress address{instanceId, parameterId};
    if (assign) { // A Modifier moves it (or an edit that may add one is in hand): the host could only silence it.
        if (x.graphPending()) return false;
        const auto applied = x.engine ? x.engine->readDawState() : std::nullopt;
        if (modulated(applied ? applied->applied.document : controlsOf(x.configured), address)) return false;
    }
    std::uint32_t slot = 0;
    float normalized = 0;
    if (assign) {
        slot = 1;
        while (slot < hostSlotCount && target->occupied[slot]) ++slot;
        const auto mapped = normalizeParameter(target->definition, target->value);
        if (slot == hostSlotCount || !mapped) {
            x.error = "No free host automation slot";
            return false;
        }
        normalized = *mapped;
    } else slot = static_cast<std::uint32_t>(target->hostSlot);
    if (x.engine) {
        ControlCommand command;
        command.kind = assign ? ControlCommandKind::bindHost : ControlCommandKind::releaseHost;
        command.address = address;
        command.hostSlot = slot;
        command.value = normalized;
        x.parameterBacklog.push_back(command);
        if (!assign) {
            // Releasing falls back to the base value: make that the current one.
            command.kind = ControlCommandKind::manual;
            command.value = target->value;
            x.parameterBacklog.push_back(std::move(command));
        }
        x.flushParameters();
        return true;
    }
    if (const auto *daw = std::get_if<DawState>(&x.configured.core))
        x.configured.core = currentPreset(daw->committed, daw->applied);
    auto &controls = std::get<RigPreset>(x.configured.core).controls;
    if (assign) {
        controls.hostSlots.push_back({slot, address, normalized, true, true});
        const auto before = x.parameters[slot]->snapshot();
        x.parameters[slot]->restore(normalized, before);
        x.consumed[slot] = static_cast<std::uint32_t>(before >> 32);
    } else {
        std::erase_if(controls.hostSlots, [&](const HostSlot &s) { return s.slot == slot; });
        storeValue(std::get<RigPreset>(x.configured.core), address, target->value);
    }
    x.custom = true;
    return true;
}
void BesselProcessor::editorParameterGesture(const std::string &instanceId,
                                            const std::string &parameterId, bool begin) {
    auto &x = *impl_;
    if (!begin) {
        const bool all = instanceId.empty() && parameterId.empty();
        for (auto it = x.gestures.begin(); it != x.gestures.end();)
            if (all || (it->instanceId == instanceId && it->parameterId == parameterId)) {
                const auto slot = it->slot;
                it = x.gestures.erase(it);
                x.parameters[static_cast<std::size_t>(slot)]->endChangeGesture();
            } else ++it;
        return;
    }
    if (std::any_of(x.gestures.begin(), x.gestures.end(), [&](const auto &g) {
            return g.instanceId == instanceId && g.parameterId == parameterId; }))
        return;
    std::int32_t slot = -1;
    {
        std::unique_lock lock(x.mutex, std::try_to_lock);
        if (!lock.owns_lock()) return;
        if (const auto target = ParameterLookup::find(*this, instanceId, parameterId)) slot = target->hostSlot;
    }
    // One gesture per host slot (two addresses never share one, but a slot is never opened twice).
    if (slot < 0 || std::any_of(x.gestures.begin(), x.gestures.end(), [&](const auto &g) { return g.slot == slot; })) return;
    x.gestures.push_back({instanceId, parameterId, slot});
    x.parameters[static_cast<std::size_t>(slot)]->beginChangeGesture();
}
bool BesselProcessor::requestEditorScene(std::uint32_t index, NativeEditToken expected) {
    const auto shown = readEditorState();
    auto &x = *impl_;
    std::unique_lock lifecycle(x.assetLifecycle, std::try_to_lock);
    if (!lifecycle.owns_lock()) return false;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock() || x.editorBusy.load() || index >= editorSceneCount) return false;
    const auto buses = layoutOf(getBusesLayout());
    auto applied = x.engine ? x.engine->readDawState() : std::nullopt;
    const auto &preset = applied ? applied->committed : presetOf(x.configured);
    const auto &controls = applied ? applied->applied.document : controlsOf(x.configured);
    if (x.graphPending() || !inspectRig(preset, controls, buses).supported ||
        expected != x.editToken()) return false;
    const auto id = sceneId(index);
    if (controls.scenes.empty()) {
        // First use: every Scene starts as a copy of the sound as it is now.
        // This rebuilds the control program once; selecting never does.
        if (index == 0) return true;
        // Running, the new Scenes are selected once applied (readEditorState);
        // not running, the document simply opens in the one asked for.
        auto change = [first = x.engine ? sceneId(0) : id](RigPreset &candidate) {
            candidate.controls.scenes.clear();
            for (std::size_t i = 0; i < editorSceneCount; ++i)
                candidate.controls.scenes.push_back({sceneId(i), {}, {}});
            candidate.controls.defaultScene = first;
        };
        auto start = x.historyPoint();
        auto probe = start;
        change(probe);
        if (!withinBindingBudget(probe.controls)) return false; // Too many MIDI maps for four Scenes.
        if (x.engine) x.wantedScene = id;
        x.nextHistory = Impl::History::none;
        return x.startGraphJob(buses, shown, std::move(start), shown.ampPath, shown.cabPath, false, std::move(change));
    }
    if (x.engine) {
        // The Scene in force: nothing to do, unless its Scene MIDI is to be sent again or Scene
        // Revert drops its edits.
        if (applied->applied.state.sceneId == id && !x.wantedScene && !controls.sceneMidiResend && !controls.sceneRevert)
            return true;
        x.wantedScene = id;
        std::erase_if(x.parameterBacklog, [](const ControlCommand &c) { return c.kind == ControlCommandKind::scene; });
        ControlCommand select;
        select.kind = ControlCommandKind::scene;
        select.id = id;
        x.parameterBacklog.push_back(std::move(select));
        x.flushParameters();
        return true;
    }
    if (const auto *daw = std::get_if<DawState>(&x.configured.core))
        x.configured.core = currentPreset(daw->committed, daw->applied);
    std::get<RigPreset>(x.configured.core).controls.defaultScene = id;
    x.custom = true;
    return true;
}
namespace {
// A module whose values Channels and Scene Ignore may hold: an effect on the grid (not the
// input / output levels, Gain "g" or the junctions).
bool performanceModule(const RigPreset &preset, const std::string &instanceId) {
    for (const auto &node : preset.graph.nodes)
        if (node.instanceId == instanceId)
            return !isLevelNode(node) && !isInfrastructureNode(node) && !isJunctionNode(node) &&
                   node.typeId.rfind("utility.", 0) != 0 && !effectParameters(node.typeId).empty();
    return false;
}
} // namespace
bool BesselProcessor::requestEditorChannels(const std::string &instanceId, bool on, NativeEditToken expected) {
    const auto shown = readEditorState();
    auto &x = *impl_;
    std::unique_lock lifecycle(x.assetLifecycle, std::try_to_lock);
    if (!lifecycle.owns_lock()) return false;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock() || x.editorBusy.load()) return false;
    const auto buses = layoutOf(getBusesLayout());
    auto candidate = x.historyPoint();
    if (x.graphPending() || !inspectRig(candidate, candidate.controls, buses).supported || expected != x.editToken() ||
        !performanceModule(candidate, instanceId))
        return false;
    auto &controls = candidate.controls;
    const auto existing = std::find_if(controls.channels.begin(), controls.channels.end(),
                                       [&](const ChannelSet &c) { return c.instanceId == instanceId; });
    if ((existing != controls.channels.end()) == on) return true;
    return x.startGraphJob(buses, shown, std::move(candidate), shown.ampPath, shown.cabPath, false,
        [instanceId, on](RigPreset &p) {
            auto &c = p.controls;
            if (!on) {
                // Each Scene keeps its sound: it takes the values of the Channel it selected (the
                // base value where that Channel has none), and the base takes the base Channel's.
                // (Running, the control program does the same on the way.)
                const auto set = std::find_if(c.channels.begin(), c.channels.end(),
                                              [&](const ChannelSet &s) { return s.instanceId == instanceId; });
                if (set == c.channels.end()) return;
                const auto oldBase = c.baseValues;
                const auto put = [](std::vector<ParameterValue> &values, const ParameterValue &v) {
                    const auto it = std::find_if(values.begin(), values.end(),
                                                 [&](const ParameterValue &x) { return x.address == v.address; });
                    if (it != values.end()) it->value = v.value;
                    else values.push_back(v);
                };
                const auto valueIn = [&](std::uint32_t channel, const ParameterAddress &a) -> std::optional<float> {
                    for (const auto &v : set->values[channel])
                        if (v.address == a) return v.value;
                    for (const auto &v : oldBase)
                        if (v.address == a) return v.value;
                    return std::nullopt;
                };
                for (const auto &node : p.graph.nodes)
                    if (node.instanceId == instanceId)
                        for (const auto &definition : editableParameters(node)) {
                            if (!channelParameter(definition.id, definition.unit)) continue;
                            const ParameterAddress address{instanceId, definition.id};
                            if (const auto v = valueIn(set->channel, address)) put(c.baseValues, {address, *v});
                            for (auto &scene : c.scenes) {
                                // The Scene's own choice even while the module is Scene Ignore (its
                                // value there is then unused, and heard once Ignore is off).
                                auto chosen = set->channel;
                                for (const auto &choice : scene.channels)
                                    if (choice.instanceId == instanceId && choice.channel < set->values.size())
                                        chosen = choice.channel;
                                if (const auto v = valueIn(chosen, address)) put(scene.values, {address, *v});
                                else std::erase_if(scene.values, [&](const ParameterValue &x) { return x.address == address; });
                            }
                        }
                std::erase_if(c.channels, [&](const ChannelSet &set) { return set.instanceId == instanceId; });
                for (auto &scene : c.scenes)
                    std::erase_if(scene.channels, [&](const ChannelChoice &choice) { return choice.instanceId == instanceId; });
                return;
            }
            // Channel k holds the values Scene k has now (k < the Scenes; with none, every
            // Channel the values as they are), and Scene k selects it.
            ChannelSet set{instanceId, 0, std::vector<std::vector<ParameterValue>>(maxModuleChannels)};
            for (const auto &node : p.graph.nodes) {
                if (node.instanceId != instanceId) continue;
                for (std::uint32_t k = 0; k < maxModuleChannels; ++k) {
                    const std::string scene = k < c.scenes.size() ? c.scenes[k].id : c.defaultScene;
                    for (const auto &definition : editableParameters(node)) {
                        if (!channelParameter(definition.id, definition.unit)) continue;
                        const ParameterAddress address{instanceId, definition.id};
                        set.values[k].push_back({address, storedValue(c, scene, address, definition.unit).value_or(definition.defaultValue)});
                    }
                }
            }
            for (std::size_t k = 0; k < c.scenes.size(); ++k) {
                const auto channel = static_cast<std::uint32_t>(std::min<std::size_t>(k, maxModuleChannels - 1));
                c.scenes[k].channels.push_back({instanceId, channel});
                if (c.scenes[k].id == c.defaultScene) set.channel = channel;
            }
            c.channels.push_back(std::move(set));
        });
}
bool BesselProcessor::requestEditorSceneIgnore(const std::string &instanceId, bool on, NativeEditToken expected) {
    const auto shown = readEditorState();
    auto &x = *impl_;
    std::unique_lock lifecycle(x.assetLifecycle, std::try_to_lock);
    if (!lifecycle.owns_lock()) return false;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock() || x.editorBusy.load()) return false;
    const auto buses = layoutOf(getBusesLayout());
    auto candidate = x.historyPoint();
    if (x.graphPending() || !inspectRig(candidate, candidate.controls, buses).supported || expected != x.editToken() ||
        !performanceModule(candidate, instanceId))
        return false;
    auto &ignore = candidate.controls.sceneIgnore;
    if ((std::find(ignore.begin(), ignore.end(), instanceId) != ignore.end()) == on) return true;
    return x.startGraphJob(buses, shown, std::move(candidate), shown.ampPath, shown.cabPath, false,
        [instanceId, on](RigPreset &p) {
            auto &ignore = p.controls.sceneIgnore;
            if (on) {
                auto without = p.controls;
                ignore.push_back(instanceId);
                // Unprepared, the document is the sound: the module keeps the values it has in the
                // shown Scene as its base values, and the Channel it plays there as its base Channel
                // (running, the control program does this).
                if (const auto chosen = selectedChannel(without, p.controls.defaultScene, instanceId))
                    for (auto &set : p.controls.channels)
                        if (set.instanceId == instanceId) set.channel = *chosen;
                const bool channels = selectedChannel(without, p.controls.defaultScene, instanceId).has_value();
                for (const auto &node : p.graph.nodes)
                    if (node.instanceId == instanceId)
                        for (const auto &definition : editableParameters(node)) {
                            const ParameterAddress address{instanceId, definition.id};
                            if (channels && channelParameter(definition.id, definition.unit)) continue; // Kept in its Channels.
                            if (const auto v = storedValue(without, p.controls.defaultScene, address, definition.unit)) {
                                auto &base = p.controls.baseValues;
                                const auto it = std::find_if(base.begin(), base.end(), [&](const ParameterValue &b) { return b.address == address; });
                                if (it != base.end()) it->value = *v;
                                else base.push_back({address, *v});
                            }
                        }
            } else
                std::erase(ignore, instanceId);
        });
}
bool BesselProcessor::requestEditorChannel(const std::string &instanceId, std::uint32_t channel, NativeEditToken expected) {
    auto &x = *impl_;
    std::unique_lock lifecycle(x.assetLifecycle, std::try_to_lock);
    if (!lifecycle.owns_lock()) return false;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock() || x.editorBusy.load() || x.graphPending() || expected != x.editToken()) return false;
    auto applied = x.engine ? x.engine->readDawState() : std::nullopt;
    const auto &controls = applied ? applied->applied.document : controlsOf(x.configured);
    const auto set = std::find_if(controls.channels.begin(), controls.channels.end(),
                                  [&](const ChannelSet &c) { return c.instanceId == instanceId; });
    if (set == controls.channels.end() || channel >= set->values.size()) return false;
    if (x.engine) {
        ControlCommand select;
        select.kind = ControlCommandKind::channel;
        select.id = instanceId;
        select.value = static_cast<float>(channel);
        x.parameterBacklog.push_back(std::move(select));
        x.flushParameters();
        return true;
    }
    if (const auto *daw = std::get_if<DawState>(&x.configured.core))
        x.configured.core = currentPreset(daw->committed, daw->applied);
    auto &c = std::get<RigPreset>(x.configured.core).controls;
    const bool ignored = std::find(c.sceneIgnore.begin(), c.sceneIgnore.end(), instanceId) != c.sceneIgnore.end();
    bool chosen = false;
    if (!ignored)
        for (auto &scene : c.scenes)
            if (scene.id == c.defaultScene) {
                for (auto &choice : scene.channels)
                    if (choice.instanceId == instanceId) { choice.channel = channel; chosen = true; }
                if (!chosen) { scene.channels.push_back({instanceId, channel}); chosen = true; }
            }
    if (!chosen)
        for (auto &own : c.channels)
            if (own.instanceId == instanceId) own.channel = channel;
    x.custom = true;
    return true;
}
bool BesselProcessor::requestEditorOutputLevel(NativeEditToken expected) {
    const auto shown = readEditorState();
    auto &x = *impl_;
    std::unique_lock lifecycle(x.assetLifecycle, std::try_to_lock);
    if (!lifecycle.owns_lock()) return false;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock() || x.editorBusy.load()) return false;
    const auto buses = layoutOf(getBusesLayout());
    auto applied = x.engine ? x.engine->readDawState() : std::nullopt;
    const auto &preset = applied ? applied->committed : presetOf(x.configured);
    const auto &controls = applied ? applied->applied.document : controlsOf(x.configured);
    if (x.graphPending() || !inspectRig(preset, controls, buses).supported ||
        expected != x.editToken()) return false;
    if (hasNode(preset.graph, outputLevelId)) return true;
    x.nextHistory = Impl::History::none; // Not a step: it changes nothing audible.
    return x.startGraphJob(buses, shown, x.historyPoint(), shown.ampPath, shown.cabPath, false,
        [channels = buses.mainInputs](RigPreset &candidate) { addOutputLevel(candidate, channels); });
}
// Message thread: readEditorState every 100 ms for a while (it notifies the
// host of latency and name changes outside the processor's locks).
void BesselProcessor::reportAfterRecall(BesselProcessor &self, std::shared_ptr<std::atomic<bool>> alive, int left) {
    if (!alive->load()) return;
    (void)self.readEditorState();
    if (left > 1)
        juce::Timer::callAfterDelay(100, [&self, alive, left] { reportAfterRecall(self, alive, left - 1); });
}
std::int32_t BesselProcessor::lastProgramChange() const noexcept {
    return impl_->actedProgram.load(std::memory_order_acquire);
}
void BesselProcessor::stopProgramChanges() noexcept {
    if (programChanges_.joinable()) {
        programChanges_.request_stop();
        programChanges_.join();
    }
}
void BesselProcessor::startProgramChanges() {
    if (!midiInput_ || programChanges_.joinable()) return;
    impl_->pendingProgram.store(-1);
    programChanges_ = std::jthread([this](std::stop_token stop) {
        auto &x = *impl_;
        int attempts = 0;
        // Footswitches: a press acts on release (or at once when the switch has no hold
        // action), a hold after holdMilliseconds. The action waiting to be taken: the latest.
        std::array<bool, switchesPerPage> held{}, fired{};
        std::array<std::chrono::steady_clock::time_point, switchesPerPage> downAt{};
        std::optional<SwitchBinding> action;
        int actionAttempts = 0;
        while (!stop.stop_requested()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            const auto now = std::chrono::steady_clock::now();
            const auto current = [&] { return readEditorState(); };
            const auto bindingOf = [&](const EditorState &s, std::size_t k, bool hold) -> std::optional<SwitchBinding> {
                if (!footPageOf(s)) return std::nullopt;
                return switchBinding(s.performance->layouts[s.footLayout], s.footPage, k, hold);
            };
            const auto take = [&](std::optional<SwitchBinding> b) {
                if (b && b->action != SwitchAction::none) { action = std::move(b); actionAttempts = 0; }
            };
            for (auto read = x.edgeRead.load(std::memory_order_relaxed);
                 read != x.edgeWrite.load(std::memory_order_acquire); ++read) {
                // The page and layout the press is judged on must be the ones shown now: a busy
                // processor answers with its last cached state, which may be a page behind, so
                // the press waits (queued) for the next tick instead.
                // One press at a time: while an action waits, later presses stay queued (in order,
                // each judged on the page the one before it left).
                if (action) break;
                const auto s = current();
                if (s.contended) break;
                const auto edge = x.switchEdges[read % Impl::edgeCapacity];
                x.edgeRead.store(read + 1, std::memory_order_release);
                const std::size_t k = edge & 0x7fu;
                if (k >= switchesPerPage) continue;
                if (s.performance && s.performance->switchLatching[k]) { // Each change is a press.
                    take(bindingOf(s, k, false));
                    held[k] = false;
                } else if (edge & 0x80u) {
                    held[k] = true; fired[k] = false; downAt[k] = now;
                    const auto hold = bindingOf(s, k, true);
                    if (!hold || hold->action == SwitchAction::none) { take(bindingOf(s, k, false)); fired[k] = true; }
                } else {
                    if (held[k] && !fired[k]) take(bindingOf(s, k, false));
                    held[k] = false;
                }
            }
            for (std::size_t k = 0; action ? false : k < switchesPerPage; ++k) // Not while a press waits: its release may be queued.
                if (held[k] && !fired[k] && now - downAt[k] >= std::chrono::milliseconds(holdMilliseconds)) {
                    const auto s = current();
                    if (s.contended) continue; // As for a press: judged on the page shown, next tick.
                    take(bindingOf(s, k, true));
                    fired[k] = true;
                }
            if (action) {
                // Busy (a preset still loading): tried again for a second, then given up.
                std::string why;
                if (requestEditorSwitchAction(*action, &why) || why.find("busy") == std::string::npos ||
                    ++actionAttempts > 100)
                    action.reset();
            }
            const auto program = x.pendingProgram.load(std::memory_order_acquire);
            if (program < 0) { attempts = 0; continue; }
            const auto slot = static_cast<std::uint32_t>(program);
            const auto drop = [&] {
                auto expected = program; // A newer PC that came meanwhile stays.
                x.pendingProgram.compare_exchange_strong(expected, -1);
                attempts = 0;
            };
            const auto shown = readEditorState();
            if (shown.contended) { if (++attempts > 100) drop(); continue; } // Cached state: next tick.
            if (slot >= presetBankSlotCount || !shown.bank || !shown.bank->slots[slot]) { drop(); continue; }
            std::string refusal;
            if (requestEditorLoadPreset(slot, shown.bank->slots[slot]->token, &refusal)) {
                x.actedProgram.store(program, std::memory_order_release);
                // Tell the host (latency, parameter names) once the recall
                // applies, as an open editor would: on the message thread.
                if (juce::MessageManager::getInstanceWithoutCreating())
                    juce::MessageManager::callAsync(
                        [self = this, alive = x.alive] { reportAfterRecall(*self, alive, 20); });
                drop();
            } else if (++attempts > 100) drop(); // Still busy after a second: give it up.
        }
    });
}
std::uint64_t BesselProcessor::lastMidiCc() const noexcept {
    return impl_->lastCc.load(std::memory_order_acquire);
}
bool BesselProcessor::requestEditorMidiMap(const std::string &instanceId, const std::string &parameterId,
                                           std::uint32_t channel, std::uint32_t controller,
                                           NativeEditToken expected, TakeoverPolicy takeover) {
    // Channel-mode messages and Bank Select are not controls.
    if (channel > 16 || (channel && (controller >= 120 || controller == 0 || controller == 32))) return false;
    const auto shown = readEditorState();
    auto &x = *impl_;
    if (channel && shown.performance && switchForController(*shown.performance, channel, controller)) {
        std::lock_guard lock(x.mutex);
        x.error = "That CC is a footswitch of this library";
        return false;
    }
    std::unique_lock lifecycle(x.assetLifecycle, std::try_to_lock);
    if (!lifecycle.owns_lock()) return false;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock() || x.editorBusy.load()) return false;
    const auto buses = layoutOf(getBusesLayout());
    auto applied = x.engine ? x.engine->readDawState() : std::nullopt;
    const auto &preset = applied ? applied->committed : presetOf(x.configured);
    const auto &controls = applied ? applied->applied.document : controlsOf(x.configured);
    if (x.graphPending() || !inspectRig(preset, controls, buses).supported || expected != x.editToken())
        return false;
    const auto node = std::find_if(preset.graph.nodes.begin(), preset.graph.nodes.end(),
                                   [&](const NodeSpec &n) { return n.instanceId == instanceId; });
    if (node == preset.graph.nodes.end()) return false;
    std::optional<ParameterDefinition> definition;
    for (auto &candidate : editableParameters(*node))
        if (candidate.id == parameterId) definition = candidate;
    // Host Slot 001's input level has no editable parameters, so it is never mapped.
    if (!definition) return false;
    const ParameterAddress address{instanceId, parameterId};
    // A Scene's own binding owns it (not an editor document): the map cannot; nor while a macro
    // moves it.
    for (const auto &scene : controls.scenes)
        for (const auto &binding : scene.bindings)
            if (binding.target.address == address) return false;
    if (channel) {
        for (const auto &macro : controls.macros)
            for (const auto &t : macro.targets)
                if (t.address == address) return false;
        if (modulated(controls, address)) return false;
    }
    const auto mapped = [&](const ControlBinding &b) { return b.macroId.empty() && b.target.address == address; };
    const bool had = std::any_of(controls.bindings.begin(), controls.bindings.end(), mapped);
    if (!channel && !had) return true;
    if (static_cast<unsigned>(takeover) > static_cast<unsigned>(TakeoverPolicy::hold)) return false;
    if (channel)
        for (const auto &b : controls.bindings)
            if (mapped(b) && midiCcKey(b.sourceId) == midiCcKey(channel, controller) && b.takeover == takeover)
                return true;
    auto change = [address, channel, controller, takeover, minimum = definition->minimum,
                   maximum = definition->maximum](RigPreset &candidate) {
        auto &map = candidate.controls.bindings;
        // A new map covers the whole range; a changed one keeps its range and curve.
        BindingTarget target{address, minimum, maximum, 1};
        for (const auto &b : map)
            if (b.target.address == address) target = b.target;
        std::erase_if(map, [&](const ControlBinding &b) { return b.target.address == address; });
        if (channel)
            map.push_back({"midi:" + address.instanceId + ":" + address.parameterId,
                           midiCcSourceId(channel, controller), target, "", takeover});
    };
    auto start = x.historyPoint();
    auto probe = start;
    change(probe);
    if (!withinBindingBudget(probe.controls)) return false;
    return x.startGraphJob(buses, shown, std::move(start), shown.ampPath, shown.cabPath, false, std::move(change));
}
bool BesselProcessor::requestEditorPerformanceControls(std::vector<PerformanceControl> controls,
                                                       NativeEditToken expected) {
    const auto shown = readEditorState();
    auto &x = *impl_;
    std::unique_lock lifecycle(x.assetLifecycle, std::try_to_lock);
    if (!lifecycle.owns_lock()) return false;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock() || x.editorBusy.load()) return false;
    const auto buses = layoutOf(getBusesLayout());
    auto candidate = x.historyPoint();
    if (x.graphPending() || !inspectRig(candidate, candidate.controls, buses).supported || expected != x.editToken())
        return false;
    if (controls.size() > maxPerformanceControls) return false;
    // A view of parameters (no owner): any editable number, switch or choice of the rig, with
    // limits inside its range; checked as the codec would, so the job never fails.
    for (std::size_t i = 0; i < controls.size(); ++i) {
        const auto &c = controls[i];
        const auto definition = rigParameter(candidate, c.address);
        if (!definition || definition->unit == "button" || definition->unit == "curve") return false;
        if (!std::isfinite(c.minimum) || !std::isfinite(c.maximum) || c.minimum > c.maximum ||
            c.minimum < definition->minimum || c.maximum > definition->maximum)
            return false;
        if (c.label.size() > maxPerformanceLabel ||
            std::any_of(c.label.begin(), c.label.end(), [](char ch) { return static_cast<unsigned char>(ch) < 0x20; }))
            return false;
        for (std::size_t j = 0; j < i; ++j)
            if (controls[j].address == c.address) return false;
    }
    if (candidate.controls.performance == controls) return true;
    auto change = [controls = std::move(controls)](RigPreset &p) { p.controls.performance = controls; };
    return x.startGraphJob(buses, shown, std::move(candidate), shown.ampPath, shown.cabPath, false, std::move(change));
}
bool BesselProcessor::requestEditorPerformanceValue(std::size_t index, float value) {
    const auto shown = readEditorState();
    if (index >= shown.performanceControls.size() || !std::isfinite(value)) return false;
    const auto &c = shown.performanceControls[index];
    return requestEditorParameter(c.address.instanceId, c.address.parameterId, std::clamp(value, c.minimum, c.maximum));
}
bool BesselProcessor::requestEditorMacro(const std::string &id, std::vector<BindingTarget> targets,
                                         NativeEditToken expected) {
    if (id.empty()) return false;
    const auto shown = readEditorState();
    auto &x = *impl_;
    std::unique_lock lifecycle(x.assetLifecycle, std::try_to_lock);
    if (!lifecycle.owns_lock()) return false;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock() || x.editorBusy.load()) return false;
    const auto buses = layoutOf(getBusesLayout());
    auto candidate = x.historyPoint();
    if (x.graphPending() || !inspectRig(candidate, candidate.controls, buses).supported || expected != x.editToken())
        return false;
    const auto &c = candidate.controls;
    // Checked here, as the control runtime would, so an accepted edit never fails in the job.
    for (std::size_t i = 0; i < targets.size(); ++i) {
        const auto &t = targets[i];
        const auto definition = rigParameter(candidate, t.address);
        if (!definition || definition->unit == "button" || definition->unit == "curve" ||
            !bindableRange(*definition, t.minimum, t.maximum, t.curveExponent))
            return false;
        for (std::size_t j = 0; j < i; ++j)
            if (targets[j].address == t.address) return false;
        for (const auto &b : c.bindings)
            if (b.macroId.empty() && b.target.address == t.address) return false; // Mapped on its own.
        for (const auto &m : c.macros)
            if (m.id != id)
                for (const auto &other : m.targets)
                    if (other.address == t.address) return false; // In another macro.
        for (const auto &scene : c.scenes)
            for (const auto &b : scene.bindings)
                if (b.target.address == t.address) return false;
        // A host slot owns it (slot 001 the Gain): the macro could never move it; nor while a
        // Modifier moves it.
        for (const auto &slot : c.hostSlots)
            if (slot.occupied && slot.address == t.address) return false;
        if (modulated(c, t.address)) return false;
        targets[i].linear = false;
    }
    // A Scene's own binding (not an editor document) names the macro: left alone.
    for (const auto &scene : c.scenes)
        for (const auto &b : scene.bindings)
            if (b.macroId == id) return false;
    const auto existing = std::find_if(c.macros.begin(), c.macros.end(), [&](const MacroDefinition &m) { return m.id == id; });
    if (existing == c.macros.end() ? targets.empty() : !targets.empty() && existing->targets == targets) return true;
    auto change = [id, targets = std::move(targets)](RigPreset &p) {
        auto &c = p.controls;
        const auto macro = std::find_if(c.macros.begin(), c.macros.end(), [&](const MacroDefinition &m) { return m.id == id; });
        if (targets.empty()) {
            if (macro != c.macros.end()) c.macros.erase(macro);
            std::erase_if(c.bindings, [&](const ControlBinding &b) { return b.macroId == id; });
        } else if (macro != c.macros.end()) macro->targets = targets;
        else c.macros.push_back({id, targets});
    };
    auto probe = candidate;
    change(probe);
    if (!withinBindingBudget(probe.controls)) return false;
    return x.startGraphJob(buses, shown, std::move(candidate), shown.ampPath, shown.cabPath, false, std::move(change));
}
bool BesselProcessor::requestEditorModifier(ModifierDefinition modifier, NativeEditToken expected) {
    const auto &m = modifier;
    if (m.id.empty() || m.id.find('\0') != std::string::npos) return false; // As a preset's IDs.
    // Settings as a preset holds them (the codec's checks).
    const bool timed = std::isfinite(m.rateHz) && m.rateHz > 0 && m.rateHz <= 100 && m.division <= delayDivisionBeats.size();
    const auto ms = [](float v) { return std::isfinite(v) && v >= 0 && v <= 5000; };
    if (static_cast<unsigned>(m.kind) > static_cast<unsigned>(ModifierKind::sequencer) || m.shape > 4 || !timed ||
        !std::isfinite(m.phaseDegrees) || m.phaseDegrees < 0 || m.phaseDegrees >= 360 || !ms(m.attackMs) ||
        !ms(m.releaseMs) || !ms(m.dampingMs) || !std::isfinite(m.sensitivityDb) || std::abs(m.sensitivityDb) > 48)
        return false;
    if (m.kind == ModifierKind::sequencer && (m.steps.empty() || m.steps.size() > 16)) return false;
    for (const float step : m.steps)
        if (!std::isfinite(step) || step < 0 || step > 1) return false;
    const auto shown = readEditorState();
    auto &x = *impl_;
    std::unique_lock lifecycle(x.assetLifecycle, std::try_to_lock);
    if (!lifecycle.owns_lock()) return false;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock() || x.editorBusy.load()) return false;
    const auto buses = layoutOf(getBusesLayout());
    auto candidate = x.historyPoint();
    if (x.graphPending() || !inspectRig(candidate, candidate.controls, buses).supported || expected != x.editToken())
        return false;
    const auto &c = candidate.controls;
    std::size_t others = 0;
    for (const auto &other : c.modifiers)
        if (other.id != m.id) others += other.targets.size();
    if (others + m.targets.size() > ControlLimits{}.maxModifierTargets) return false;
    for (std::size_t i = 0; i < modifier.targets.size(); ++i) {
        auto &t = modifier.targets[i];
        const auto d = rigParameter(candidate, t.address);
        if (!d || d->discrete || d->unit == "button" || d->unit == "curve" || d->smoothingFrames == 0 ||
            !bindableRange(*d, t.minimum, t.maximum, t.curveExponent))
            return false;
        for (std::size_t j = 0; j < i; ++j)
            if (modifier.targets[j].address == t.address) return false;
        for (const auto &other : c.modifiers)
            if (other.id != m.id)
                for (const auto &o : other.targets)
                    if (o.address == t.address) return false;
        for (const auto &b : c.bindings)
            if (b.macroId.empty() && b.target.address == t.address) return false;
        for (const auto &macro : c.macros)
            for (const auto &o : macro.targets)
                if (o.address == t.address) return false;
        for (const auto &scene : c.scenes)
            for (const auto &b : scene.bindings)
                if (b.target.address == t.address) return false;
        for (const auto &stomp : c.stomps)
            for (const auto &v : stomp.onValues)
                if (v.address == t.address) return false;
        for (const auto &slot : c.hostSlots)
            if (slot.occupied && slot.address == t.address) return false;
        // Nor while a host slot for it is still on its way to the audio thread.
        const auto binds = [&](const ControlCommand &cmd) {
            return cmd.kind == ControlCommandKind::bindHost && cmd.address == t.address;
        };
        if (std::any_of(x.parameterBacklog.begin(), x.parameterBacklog.end(), binds) ||
            std::any_of(x.inFlight.begin(), x.inFlight.end(), binds))
            return false;
        t.linear = false;
    }
    const auto existing = std::find_if(c.modifiers.begin(), c.modifiers.end(),
                                       [&](const ModifierDefinition &o) { return o.id == m.id; });
    if (existing == c.modifiers.end() ? modifier.targets.empty() : *existing == modifier) return true;
    return x.startGraphJob(buses, shown, std::move(candidate), shown.ampPath, shown.cabPath, false,
        [modifier = std::move(modifier)](RigPreset &p) {
            auto &list = p.controls.modifiers;
            const auto at = std::find_if(list.begin(), list.end(), [&](const ModifierDefinition &o) { return o.id == modifier.id; });
            if (modifier.targets.empty()) {
                if (at != list.end()) list.erase(at);
            } else if (at != list.end()) *at = modifier;
            else list.push_back(modifier);
        });
}
bool BesselProcessor::requestEditorSceneMidi(std::uint32_t scene, std::vector<SceneMidiMessage> messages,
                                             NativeEditToken expected) {
    if (messages.size() > maxSceneMidiMessages) return false;
    for (const auto &m : messages)
        if (static_cast<unsigned>(m.kind) > static_cast<unsigned>(SceneMidiKind::controlChange) || m.channel < 1 ||
            m.channel > 16 || m.number > 127 || m.value > 127)
            return false;
    const auto shown = readEditorState();
    auto &x = *impl_;
    std::unique_lock lifecycle(x.assetLifecycle, std::try_to_lock);
    if (!lifecycle.owns_lock()) return false;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock() || x.editorBusy.load()) return false;
    const auto buses = layoutOf(getBusesLayout());
    auto candidate = x.historyPoint();
    if (x.graphPending() || !inspectRig(candidate, candidate.controls, buses).supported || expected != x.editToken() ||
        scene >= candidate.controls.scenes.size())
        return false;
    if (candidate.controls.scenes[scene].midi == messages) return true;
    return x.startGraphJob(buses, shown, std::move(candidate), shown.ampPath, shown.cabPath, false,
        [scene, messages = std::move(messages)](RigPreset &p) {
            if (scene < p.controls.scenes.size()) p.controls.scenes[scene].midi = messages;
        });
}
bool BesselProcessor::requestEditorSceneRevert(bool revert, NativeEditToken expected) {
    const auto shown = readEditorState();
    auto &x = *impl_;
    std::unique_lock lifecycle(x.assetLifecycle, std::try_to_lock);
    if (!lifecycle.owns_lock()) return false;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock() || x.editorBusy.load()) return false;
    const auto buses = layoutOf(getBusesLayout());
    auto candidate = x.historyPoint();
    if (x.graphPending() || !inspectRig(candidate, candidate.controls, buses).supported || expected != x.editToken())
        return false;
    if (candidate.controls.sceneRevert == revert) return true;
    return x.startGraphJob(buses, shown, std::move(candidate), shown.ampPath, shown.cabPath, false,
                           [revert](RigPreset &p) { p.controls.sceneRevert = revert; });
}
bool BesselProcessor::requestEditorSceneMidiResend(bool resend, NativeEditToken expected) {
    const auto shown = readEditorState();
    auto &x = *impl_;
    std::unique_lock lifecycle(x.assetLifecycle, std::try_to_lock);
    if (!lifecycle.owns_lock()) return false;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock() || x.editorBusy.load()) return false;
    const auto buses = layoutOf(getBusesLayout());
    auto candidate = x.historyPoint();
    if (x.graphPending() || !inspectRig(candidate, candidate.controls, buses).supported || expected != x.editToken())
        return false;
    if (candidate.controls.sceneMidiResend == resend) return true;
    return x.startGraphJob(buses, shown, std::move(candidate), shown.ampPath, shown.cabPath, false,
                           [resend](RigPreset &p) { p.controls.sceneMidiResend = resend; });
}
bool BesselProcessor::requestEditorMacroMidi(const std::string &id, std::uint32_t channel, std::uint32_t controller,
                                             NativeEditToken expected, TakeoverPolicy takeover) {
    if (channel > 16 || (channel && (controller >= 120 || controller == 0 || controller == 32))) return false;
    if (static_cast<unsigned>(takeover) > static_cast<unsigned>(TakeoverPolicy::hold)) return false;
    const auto shown = readEditorState();
    auto &x = *impl_;
    if (channel && shown.performance && switchForController(*shown.performance, channel, controller)) {
        std::lock_guard lock(x.mutex);
        x.error = "That CC is a footswitch of this library";
        return false;
    }
    std::unique_lock lifecycle(x.assetLifecycle, std::try_to_lock);
    if (!lifecycle.owns_lock()) return false;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock() || x.editorBusy.load()) return false;
    const auto buses = layoutOf(getBusesLayout());
    auto candidate = x.historyPoint();
    if (x.graphPending() || !inspectRig(candidate, candidate.controls, buses).supported || expected != x.editToken())
        return false;
    const auto &c = candidate.controls;
    if (std::none_of(c.macros.begin(), c.macros.end(), [&](const MacroDefinition &m) { return m.id == id; })) return false;
    for (const auto &scene : c.scenes) // A Scene's own binding names the macro (not an editor document).
        for (const auto &b : scene.bindings)
            if (b.macroId == id) return false;
    const auto mapped = [&](const ControlBinding &b) { return b.macroId == id; };
    const auto map = std::find_if(c.bindings.begin(), c.bindings.end(), mapped);
    if (map == c.bindings.end() ? !channel
                                : channel && midiCcKey(map->sourceId) == midiCcKey(channel, controller) &&
                                      map->takeover == takeover)
        return true;
    auto change = [id, channel, controller, takeover](RigPreset &p) {
        auto &map = p.controls.bindings;
        std::erase_if(map, [&](const ControlBinding &b) { return b.macroId == id; });
        if (channel) map.push_back({"macro:" + id, midiCcSourceId(channel, controller), {}, id, takeover});
    };
    auto probe = candidate;
    change(probe);
    if (!withinBindingBudget(probe.controls)) return false;
    return x.startGraphJob(buses, shown, std::move(candidate), shown.ampPath, shown.cabPath, false, std::move(change));
}
bool BesselProcessor::requestEditorMacroPosition(const std::string &id, float position) {
    if (!std::isfinite(position) || position < 0 || position > 1) return false;
    auto &x = *impl_;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock()) return false;
    auto applied = x.engine ? x.engine->readDawState() : std::nullopt;
    const auto &preset = applied ? applied->committed : presetOf(x.configured);
    const auto &controls = applied ? applied->applied.document : controlsOf(x.configured);
    const auto macro = std::find_if(controls.macros.begin(), controls.macros.end(),
                                    [&](const MacroDefinition &m) { return m.id == id; });
    if (macro == controls.macros.end()) return false;
    // All or nothing: an automated target (its host parameter owns it) refuses the move.
    std::vector<std::pair<ParameterAddress, float>> values;
    for (const auto &t : macro->targets) {
        const auto target = ParameterLookup::find(*this, t.address.instanceId, t.address.parameterId);
        const auto definition = rigParameter(preset, t.address);
        if (!target || target->settling || target->hostSlot >= 0 || !definition) return false;
        values.emplace_back(t.address, bindingValue(t, position, *definition));
    }
    if (x.engine) {
        if (!x.parameterBacklog.empty() && x.parameterBacklog.back().kind == ControlCommandKind::macro &&
            x.parameterBacklog.back().id == id)
            x.parameterBacklog.back().value = position;
        else {
            ControlCommand command;
            command.kind = ControlCommandKind::macro;
            command.id = id;
            command.value = position;
            x.parameterBacklog.push_back(std::move(command));
        }
        x.flushParameters();
        return true;
    }
    // Unprepared: the configured document is the sound.
    if (const auto *daw = std::get_if<DawState>(&x.configured.core))
        x.configured.core = currentPreset(daw->committed, daw->applied);
    for (const auto &[address, value] : values) storeValue(std::get<RigPreset>(x.configured.core), address, value);
    x.custom = true;
    return true;
}
bool BesselProcessor::requestEditorMidiRange(const std::string &instanceId, const std::string &parameterId,
                                             float minimum, float maximum, float curve, NativeEditToken expected) {
    const auto shown = readEditorState();
    auto &x = *impl_;
    std::unique_lock lifecycle(x.assetLifecycle, std::try_to_lock);
    if (!lifecycle.owns_lock()) return false;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock() || x.editorBusy.load()) return false;
    const auto buses = layoutOf(getBusesLayout());
    auto candidate = x.historyPoint();
    if (x.graphPending() || !inspectRig(candidate, candidate.controls, buses).supported || expected != x.editToken())
        return false;
    const ParameterAddress address{instanceId, parameterId};
    const auto map = std::find_if(candidate.controls.bindings.begin(), candidate.controls.bindings.end(),
                                  [&](const ControlBinding &b) { return b.target.address == address; });
    if (map == candidate.controls.bindings.end()) return false;
    const auto definition = rigParameter(candidate, address);
    if (!definition || !bindableRange(*definition, minimum, maximum, curve)) return false;
    if (map->target.minimum == minimum && map->target.maximum == maximum && map->target.curveExponent == curve) return true;
    return x.startGraphJob(buses, shown, std::move(candidate), shown.ampPath, shown.cabPath, false,
        [address, minimum, maximum, curve](RigPreset &p) {
            for (auto &b : p.controls.bindings)
                if (b.target.address == address) {
                    b.target.minimum = minimum;
                    b.target.maximum = maximum;
                    b.target.curveExponent = curve;
                }
        });
}
bool BesselProcessor::requestEditorUndo(bool redo, NativeEditToken expected) {
    const auto shown = readEditorState();
    auto &x = *impl_;
    std::unique_lock lifecycle(x.assetLifecycle, std::try_to_lock);
    if (!lifecycle.owns_lock()) return false;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock() || x.editorBusy.load()) return false;
    const auto buses = layoutOf(getBusesLayout());
    auto applied = x.engine ? x.engine->readDawState() : std::nullopt;
    const auto &preset = applied ? applied->committed : presetOf(x.configured);
    const auto &controls = applied ? applied->applied.document : preset.controls;
    auto &stack = redo ? x.redoStack : x.undoStack;
    if (stack.empty() || x.graphPending() || !inspectRig(preset, controls, buses).supported ||
        expected != x.editToken()) return false;
    auto target = stack.back();
    // The rig is what steps back, not the settings: every module present on
    // both sides keeps its current values and automation.
    const auto current = x.historyPoint();
    const auto survives = [&](const ParameterAddress &address) {
        const auto same = [&](const RigPreset &rig) -> const NodeSpec * {
            for (const auto &node : rig.graph.nodes)
                if (node.instanceId == address.instanceId) return &node;
            return nullptr;
        };
        const auto *now = same(current), *then = same(target);
        return now && then && now->typeId == then->typeId;
    };
    for (const auto &value : current.controls.baseValues) {
        if (!survives(value.address)) continue;
        const auto existing = std::find_if(target.controls.baseValues.begin(), target.controls.baseValues.end(),
            [&](const ParameterValue &v) { return v.address == value.address; });
        if (existing != target.controls.baseValues.end()) existing->value = value.value;
        else target.controls.baseValues.push_back(value);
    }
    target.controls.hostSlots.clear();
    for (const auto &slot : current.controls.hostSlots)
        if (slot.occupied && slot.targetValid && survives(slot.address)) target.controls.hostSlots.push_back(slot);
    for (auto &node : target.graph.nodes) // The host-mapped Gain keeps its present value too.
        for (const auto &now : current.graph.nodes)
            if (now.instanceId == node.instanceId && now.typeId == node.typeId) node.gain = now.gain;
    x.nextHistory = redo ? Impl::History::redo : Impl::History::undo;
    return x.startGraphJob(buses, shown, std::move(target), shown.ampPath, shown.cabPath, true,
                           [](RigPreset &) {});
}
std::optional<LooperReading> BesselProcessor::readLooper(const std::string &instanceId) const {
    const auto status = impl_->taps->findLooper(instanceId);
    if (!status) return std::nullopt;
    return LooperReading{status->state.load(std::memory_order_relaxed), status->length.load(std::memory_order_relaxed),
                         status->position.load(std::memory_order_relaxed), status->undoable.load(std::memory_order_relaxed)};
}
std::uint64_t BesselProcessor::processedBlocks() const noexcept { return impl_->blocks.load(std::memory_order_relaxed); }
bool BesselProcessor::readAnalyser(const std::string &instanceId, std::vector<float> &left, std::vector<float> &right,
                                   std::size_t frames) const {
    const auto tap = impl_->taps->find(instanceId);
    return tap && tap->read(left, right, frames) != 0;
}
std::optional<TunerReading> BesselProcessor::readTuner() const {
    auto &x = *impl_;
    const double rate = x.tunerRate.load(std::memory_order_acquire);
    const auto window = pitchWindowFrames(rate);
    if (window == 0 || window > Impl::tunerFrames) return std::nullopt;
    std::vector<float> recent(window);
    const auto end = x.tunerCursor.load(std::memory_order_acquire);
    for (std::uint32_t n = 0; n < window; ++n)
        recent[n] = x.tunerRing[(end + Impl::tunerFrames - window + n) & (Impl::tunerFrames - 1)]
                        .load(std::memory_order_relaxed);
    const auto pitch = detectPitch(recent, rate);
    if (!pitch) return std::nullopt;
    const auto note = noteOf(pitch->hz, x.tunerReference.load(std::memory_order_relaxed));
    return TunerReading{pitch->hz, note.cents, std::string(note.name), note.octave};
}
void BesselProcessor::setTunerReference(double hz) {
    if (std::isfinite(hz))
        impl_->tunerReference.store(std::clamp(hz, tunerReferenceMin, tunerReferenceMax), std::memory_order_relaxed);
}
double BesselProcessor::tunerReference() const { return impl_->tunerReference.load(std::memory_order_relaxed); }
void BesselProcessor::setTunerMuted(bool muted) { impl_->tunerMuted.store(muted, std::memory_order_relaxed); }
bool BesselProcessor::requestEditorSwapAssets(NativeEditToken expected) {
    return requestEditorGraphEdit({EditorGraphEdit::Kind::swap, "amp", "cab", -1, {}, {}}, expected);
}
CodecResult<RigPreset> BesselProcessor::snapshotEditorPresetForSave() const {
    auto &x = *impl_;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock()) return {std::nullopt, {{"editor.busy", "", "", "Editor is busy; retry saving"}}};
    if (x.auditionHeld()) return {std::nullopt, {{"audition.candidate", "", "", "DI Audition: Adopt or Reset the A/B comparison before saving"}}};
    auto captured = x.captureSound(layoutOf(getBusesLayout()));
    if (!captured) return {std::nullopt, std::move(captured.diagnostics)};
    return {std::move(captured.value->preset), {}};
}
CodecResult<EditorPresetSaveSnapshotPtr> BesselProcessor::captureEditorPresetSaveSnapshot() const {
    auto &x = *impl_;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock())
        return {std::nullopt, {{"editor.busy", "", "", "Editor is busy; retry saving"}}};
    if (x.auditionHeld()) return {std::nullopt, {{"audition.candidate", "", "", "DI Audition: Adopt or Reset the A/B comparison before saving"}}};
    return x.captureSaveSnapshot(layoutOf(getBusesLayout()));
}
bool BesselProcessor::requestEditorSavePresetSnapshot(EditorPresetSaveSnapshotPtr snapshot,
                                                     std::uint32_t slot, std::string name,
                                                     PresetSlotToken expected, bool replaceOccupied,
                                                     std::optional<TagMask> tags) {
    readEditorState();
    auto &x = *impl_;
    std::unique_lock lifecycle(x.assetLifecycle, std::try_to_lock);
    if (!lifecycle.owns_lock()) return false;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock() || x.editorBusy.load()) return false;
    return x.queuePresetSave(std::move(snapshot), slot, std::move(name), std::move(expected),
                             replaceOccupied, layoutOf(getBusesLayout()), tags);
}
bool BesselProcessor::requestEditorStorePreset(std::uint32_t slot, std::string name, PresetSlotToken expected,
                                               std::optional<RigPreset> preset, std::optional<TagMask> tags,
                                               std::string *refusal, TagMask tagBits) {
    const auto refuse = [&](std::string why) { if (refusal) *refusal = std::move(why); return false; };
    readEditorState();
    auto &x = *impl_;
    std::unique_lock lifecycle(x.assetLifecycle, std::try_to_lock);
    if (!lifecycle.owns_lock()) return refuse("busy now. Try again.");
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock() || x.editorBusy.load()) return refuse("busy now. Try again.");
    if (!x.bank || x.bankRoot.empty() || slot >= presetBankSlotCount) return refuse("Choose a library and position 001..120");
    const bool rename = !preset;
    name = juce::String(name).trim().toStdString();
    if (name.empty()) return refuse("Give the preset a name");
    if (rename && !x.bank->slots[slot]) return refuse("That position is empty");
    if (!rename && (x.bank->slots[slot] || expected != PresetSlotToken{})) return refuse("Import only into an empty position");
    if (preset) {
        auto valid = validatePreset(*preset);
        if (!valid) return refuse(diagnostic(valid.diagnostics));
        if (!nativeLayout(*valid.value)) return refuse("Not a preset this editor can store");
        preset = std::move(*valid.value);
    }
    const auto root = x.bankRoot;
    x.presetStatus = (rename ? "Renaming preset " : "Importing preset ") + std::to_string(slot + 1);
    return x.startEditorJob(Impl::EditorJob::save,
        [&x, root, slot, name, expected, preset = std::move(preset), tags, rename, tagBits](std::uint64_t) mutable {
            PresetBank library(root);
            RigPreset payload;
            if (rename) {
                auto loaded = library.readSlot(slot, expected); // From the library, not the sound now.
                if (!loaded) throw std::runtime_error(diagnostic(loaded.diagnostics));
                payload = std::move(loaded.value->preset);
            } else payload = std::move(*preset);
            auto saved = library.saveSlot({slot, name, std::move(payload), expected, rename, {}});
            if (!saved) throw std::runtime_error(diagnostic(saved.diagnostics));
            auto snapshot = std::make_shared<const PresetBankSnapshot>(std::move(saved.value->snapshot));
            std::shared_ptr<const PresetTagSet> written;
            const auto tagProblem = x.writeTags(root, slot, tags, written, tagBits);
            std::lock_guard commit(x.mutex);
            if (x.bankRoot != root) return;
            x.bank = std::move(snapshot); x.error.clear();
            // A load of this preset still waiting for audio binds to the renamed version.
            if (rename && x.pendingBankBinding && x.pendingBankBinding->root == root &&
                x.pendingBankBinding->slot == slot && x.pendingBankBinding->token == expected) {
                x.pendingBankBinding->name = name;
                x.pendingBankBinding->token = saved.value->token;
            }
            if (written) { x.presetTags = std::move(written); x.presetTagsError.clear(); }
            // This window's preset renamed: still bound to it, at its new version.
            if (rename && x.activePresetSlot == slot && x.activePresetToken == expected)
                x.bindBank({root, name, slot, saved.value->token, {}});
            x.presetStatus = (rename ? "Renamed " : "Imported ") + std::to_string(slot + 1) + ": " + name +
                (tagProblem.empty() ? std::string{} : "; tags not saved: " + tagProblem);
        });
}
bool BesselProcessor::requestEditorPresetTags(std::uint32_t slot, TagMask tags, TagMask tagBits, std::string *refusal) {
    const auto refuse = [&](std::string why) { if (refusal) *refusal = std::move(why); return false; };
    readEditorState();
    auto &x = *impl_;
    std::unique_lock lifecycle(x.assetLifecycle, std::try_to_lock);
    if (!lifecycle.owns_lock()) return refuse("busy now. Try again.");
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock() || x.editorBusy.load()) return refuse("busy now. Try again.");
    if (!x.bank || x.bankRoot.empty() || slot >= presetBankSlotCount || !x.bank->slots[slot])
        return refuse("Choose a saved preset");
    const auto root = x.bankRoot;
    x.presetStatus = "Saving tags of " + std::to_string(slot + 1);
    return x.startEditorJob(Impl::EditorJob::save, [&x, root, slot, tags, tagBits](std::uint64_t) {
        std::shared_ptr<const PresetTagSet> written;
        const auto problem = x.writeTags(root, slot, tags, written, tagBits);
        if (!problem.empty()) throw std::runtime_error("Tags not saved: " + problem);
        std::lock_guard commit(x.mutex);
        if (x.bankRoot != root) return;
        x.presetTags = std::move(written); x.presetTagsError.clear();
        x.presetStatus = "Tags saved for " + std::to_string(slot + 1);
    });
}
bool BesselProcessor::requestEditorBank(std::string root) {
    readEditorState();
    auto &x = *impl_;
    std::unique_lock lifecycle(x.assetLifecycle, std::try_to_lock);
    if (!lifecycle.owns_lock()) return false;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock() || x.editorBusy.load() || x.graphPending()) return false;
    if (root.empty() || root.find('\0') != std::string::npos) {
        x.error = x.presetStatus = "Choose an explicit preset library folder"; return false;
    }
    x.presetStatus = "Opening preset library";
    return x.startEditorJob(Impl::EditorJob::bank, [&x, root = std::move(root)](std::uint64_t) {
        const auto path = std::filesystem::absolute(root).lexically_normal();
        auto refreshed = PresetBank(path).refresh();
        if (!refreshed) throw std::runtime_error(diagnostic(refreshed.diagnostics));
        auto snapshot = std::make_shared<const PresetBankSnapshot>(std::move(*refreshed.value));
        // The library's Songs and layouts; one that cannot be read leaves the library usable.
        std::string why, raw;
        std::optional<PerformanceSet> set;
        if (auto bytes = PresetBank(path).readExtra(performanceSetFile)) {
            raw = *bytes.value;
            set = decodePerformanceSet(raw, &why);
        } else why = diagnostic(bytes.diagnostics);
        std::string tagsWhy;
        auto tags = readPresetTags(path, &tagsWhy);
        std::lock_guard commit(x.mutex);
        if (x.bankRoot != path.string()) { x.clearBankBinding(); x.setlistPosition.reset(); }
        x.bankRoot = path.string(); x.bank = std::move(snapshot);
        x.presetTags = tags ? std::make_shared<const PresetTagSet>(std::move(*tags)) : nullptr;
        x.presetTagsError = tags ? std::string{} : "Preset tags: " + tagsWhy;
        x.performance = std::make_shared<const PerformanceSet>(set.value_or(PerformanceSet{}));
        x.performanceError = set ? std::string{} : "Songs and layouts: " + why;
        x.performanceBytes = raw;
        x.armFootswitches();
        x.showStartupLayout();
        x.error.clear(); x.presetStatus = "Preset library ready";
    });
}
bool BesselProcessor::requestEditorSavePreset(std::uint32_t slot, std::string name,
                                             PresetSlotToken expected, bool replaceOccupied) {
    readEditorState();
    auto &x = *impl_;
    std::unique_lock lifecycle(x.assetLifecycle, std::try_to_lock);
    if (!lifecycle.owns_lock()) return false;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock() || x.editorBusy.load()) return false;
    if (x.auditionHeld()) { x.error = x.presetStatus = "DI Audition: Adopt or Reset the A/B comparison before saving"; return false; }
    if (!x.bank || x.bankRoot.empty() || slot >= presetBankSlotCount) {
        x.error = x.presetStatus = "Choose a library and preset position 001..120"; return false;
    }
    const auto buses = layoutOf(getBusesLayout());
    auto snapshot = x.captureSaveSnapshot(buses);
    if (!snapshot) { x.error = x.presetStatus = diagnostic(snapshot.diagnostics); return false; }
    return x.queuePresetSave(std::move(*snapshot.value), slot, std::move(name), std::move(expected),
                             replaceOccupied, buses);
}

std::optional<bool> BesselProcessor::editorSoundEdited() {
    readEditorState();
    auto &x = *impl_;
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock()) return std::nullopt;
    const auto buses = layoutOf(getBusesLayout());
    x.adoptSound(buses);
    auto now = x.settledSound(buses);
    if (!now || !x.savedSound) return std::nullopt;
    // The Scene in force is not an edit.
    now->controls.defaultScene = x.savedSound->controls.defaultScene;
    const auto a = encodePreset(*now), b = encodePreset(*x.savedSound);
    return !a || !b || *a.value != *b.value;
}
bool BesselProcessor::requestEditorLoadPreset(std::uint32_t slot, PresetSlotToken expected, std::string *refusal,
                                             std::int32_t scene) {
    const auto refuse = [&](std::string why) { if (refusal) *refusal = std::move(why); return false; };
    constexpr auto busy = "the current sound is busy. Try again.";
    readEditorState();
    auto &x = *impl_;
    std::unique_lock lifecycle(x.assetLifecycle, std::try_to_lock);
    if (!lifecycle.owns_lock()) return refuse(busy);
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock() || x.editorBusy.load()) return refuse(busy);
    const auto buses = layoutOf(getBusesLayout());
    if (!x.bank || x.bankRoot.empty() || slot >= presetBankSlotCount) {
        x.error = x.presetStatus = "Choose a library and preset position 001..120";
        return refuse(x.error);
    }
    if (x.graphPending()) return refuse(busy);
    x.clearHistory();
    if (!x.nativeCurrent(buses)) {
        x.error = x.presetStatus =
            "This rig was not made in this editor (Stomps or other host maps); presets cannot replace it";
        return refuse(x.error);
    }
    const auto baseline = x.parameterWords();
    const auto root = x.bankRoot;
    x.presetStatus = "Loading preset " + std::to_string(slot + 1);

    return x.startEditorJob(Impl::EditorJob::load,
        [&x, root, slot, scene, expected = std::move(expected), buses, baseline](std::uint64_t epoch) {
            PresetBank library(root);
            auto loaded = library.readSlot(slot, expected);
            if (!loaded) throw std::runtime_error(diagnostic(loaded.diagnostics));
            // A Song section's Scene: the preset opens in it (a preset without Scenes as it is).
            if (scene >= 0 && scene < static_cast<std::int32_t>(editorSceneCount) &&
                !loaded.value->preset.controls.scenes.empty())
                loaded.value->preset.controls.defaultScene = sceneId(static_cast<std::size_t>(scene));
            if (!nativeLayout(loaded.value->preset))
                throw std::runtime_error("Native presets require a main input/output Gain rig without Scenes or Stomps");
            auto refreshed = library.refresh();
            if (!refreshed) throw std::runtime_error(diagnostic(refreshed.diagnostics));
            auto snapshot = std::make_shared<const PresetBankSnapshot>(std::move(*refreshed.value));
            auto tagsNow = readPresetTags(root); // Another window may have changed them.
            auto preset = std::move(loaded.value->preset);
            const auto sourceLayout = *nativeLayout(preset);
            const auto assets = inspectRig(preset, preset.controls, sourceLayout);
            // Recall onto the current buses keeping the saved order and wiring.
            auto adapted = adaptMainBus(preset, buses.mainInputs, buses.mainOutputs);
            if (!adapted) throw std::runtime_error(diagnostic(adapted.diagnostics));
            preset.graph = std::move(adapted.value->graph); preset.modules.clear();
            std::lock_guard commit(x.mutex);
            if (x.assetEpoch.load() != epoch || x.bankRoot != root) return;
            x.bank = std::move(snapshot);
            if (tagsNow) { x.presetTags = std::make_shared<const PresetTagSet>(std::move(*tagsNow)); x.presetTagsError.clear(); }
            if (!x.nativeCurrent(buses)) throw std::runtime_error("Current sound changed before native preset preparation");
            if (!x.engine) { x.layout = buses; x.spec = {48000, 128, 2 * interfacePairs}; }
            auto values = x.values();
            for (const auto &slotValue : preset.controls.hostSlots)
                if (slotValue.occupied && slotValue.slot < hostSlotCount)
                    values[slotValue.slot] = slotValue.normalizedValue;
            HostState state{std::move(preset), values};
            x.preflight(state, RigLoadMode::replaceRig, true);
            if (x.assetEpoch.load() != epoch) return;
            Impl::BankBinding binding{root, loaded.value->name, slot, loaded.value->token, {}};
            const auto forgotten = x.taps->forgetToneMatches(); // Another preset: the captures end.
            if (x.engine) {
                auto result = keepOnThrow(*x.taps, forgotten, [&] { return x.publish(state, RigLoadMode::replaceRig, true, true, true, &baseline); });
                if (result.outcome != RequestOutcome::accepted) {
                    x.taps->keepToneMatches(forgotten);
                    x.presetStatus = x.error; return;
                }
                binding.ticket = result.ticket;
                binding.previousHostWord = baseline[0];
                binding.restoredHostWord = x.parameters[0]->snapshot();
                binding.restoredHostCache =
                    (binding.restoredHostWord >> 32) == (baseline[0] >> 32) &&
                    HostParameter::valueOf(binding.restoredHostWord) == values[0];
                x.pendingBankBinding = std::move(binding);
                x.explicitRestore = {};
                x.presetStatus = "Preset ready; waiting for audio to apply";
            } else {
                for (const auto &slotValue : presetOf(state).controls.hostSlots)
                    if (slotValue.occupied && slotValue.slot < hostSlotCount)
                        x.parameters[slotValue.slot]->restore(values[slotValue.slot], baseline[slotValue.slot]);
                state.hostValues = x.values();
                x.configured = std::move(state);
                x.bindBank(binding);
                x.presetStatus = "Loaded " + std::to_string(slot + 1) + ": " + binding.name +
                    " (configured; waiting for audio)";
            }
            x.custom = true; x.pickerLayout = buses; x.error.clear(); ++x.editEpoch;
            x.savedSound.reset();
            x.requestedAmpPath = assets.ampPath; x.requestedCabPath = assets.cabPath;
            x.showPresetLayout(slot);
        });
}
namespace {
// The state as it is now, not a busy moment's cached copy: waits briefly (at most ~0.1 s) for
// the processor to answer. Still contended after that: the caller refuses as busy.
EditorState freshState(const BesselProcessor &p) {
    auto state = p.readEditorState();
    for (int i = 0; state.contended && i < 100; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        state = p.readEditorState();
    }
    return state;
}
} // namespace
bool BesselProcessor::requestEditorRecall(std::uint32_t slot, std::int32_t scene, std::string *refusal) {
    const auto refuse = [&](std::string why) { if (refusal) *refusal = std::move(why); return false; };
    const auto shown = freshState(*this);
    // A busy processor answers with its cached state, which may be out of date: refused as
    // busy (a footswitch tries again), never judged on it.
    if (shown.contended) return refuse("the current sound is busy. Try again.");
    if (slot >= presetBankSlotCount || scene < -1 || scene >= static_cast<std::int32_t>(editorSceneCount))
        return refuse("no such preset position or Scene");
    if (!shown.bank) return refuse("Choose a library first");
    const auto &entry = shown.bank->slots[slot];
    if (shown.activePresetSlot == slot && (!entry || entry->token == shown.activePresetToken)) {
        // The preset playing: only its Scene changes (one without Scenes stays as it is, as a
        // load would leave it).
        if (scene < 0 || !shown.scenesEnabled) return true;
        if (shown.editToken && requestEditorScene(static_cast<std::uint32_t>(scene), *shown.editToken)) return true;
        return refuse("the current sound is busy. Try again.");
    }
    if (!entry) return refuse("Preset position " + std::to_string(slot + 1) + " is empty");
    return requestEditorLoadPreset(slot, entry->token, refusal, scene);
}
bool BesselProcessor::requestEditorPerformanceSet(PerformanceSet next) {
    auto &x = *impl_;
    std::string root, expected;
    bool unreadable{};
    {
        std::unique_lock lock(x.mutex, std::try_to_lock);
        // A library job (it re-reads the set) or a rig edit still to apply (its Control Map is
        // not known yet): later.
        if (!lock.owns_lock() || x.editorBusy.load() || x.graphPending()) { if (lock.owns_lock()) x.error = "Busy: try again"; return false; }
        root = x.bankRoot;
        if (root.empty()) { x.error = "Choose a library first"; return false; }
        if (auto why = validate(next); !why.empty()) { x.error = why; return false; }
        unreadable = !x.performanceError.empty();
        expected = x.performanceBytes;
        // A CC the sound's Control Map uses cannot also be a switch (one owner each).
        const auto applied = x.engine ? x.engine->readDawState() : std::nullopt;
        const auto &controls = applied ? applied->applied.document : controlsOf(x.configured);
        const auto clash = [&](const ControlBinding &binding) {
            for (std::size_t k = 0; k < switchesPerPage; ++k)
                if (next.switchControllers[k] >= 0 &&
                    binding.sourceId == midiCcSourceId(next.switchChannel,
                                                       static_cast<std::uint32_t>(next.switchControllers[k]))) {
                    x.error = "CC " + std::to_string(next.switchControllers[k]) +
                              " is in this sound's Control Map; remove it there first";
                    return true;
                }
            return false;
        };
        for (const auto &binding : controls.bindings)
            if (clash(binding)) return false;
        for (const auto &scene : controls.scenes)
            for (const auto &binding : scene.bindings)
                if (clash(binding)) return false;
    }
    PresetBank library(root);
    if (unreadable) {
        // The file that could not be read (damaged, or from a newer BESSEL) is kept beside it,
        // never written over.
        auto old = library.readExtra(performanceSetFile);
        const auto kept = std::string(performanceSetFile) + ".unreadable-" +
                          std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
        if (!old || !library.writeExtra(kept, *old.value).empty()) {
            std::lock_guard lock(x.mutex);
            x.error = "The library's Songs and layouts file cannot be read or kept aside; nothing was changed";
            return false;
        }
    }
    // The file is written without the lock the audio thread may want.
    const auto bytes = encodePerformanceSet(next);
    const auto diagnostics = library.replaceExtra(performanceSetFile, expected, bytes);
    const bool conflict = !diagnostics.empty() && diagnostics.front().code == "bank.conflict";
    // Changed by another window (or an import): the file as it is now, the edit not made.
    std::optional<PerformanceSet> reread;
    std::string rereadBytes, why;
    if (conflict)
        if (auto now = library.readExtra(performanceSetFile)) { rereadBytes = *now.value; reread = decodePerformanceSet(rereadBytes, &why); }
    std::lock_guard lock(x.mutex);
    if (conflict) {
        if (x.bankRoot == root) {
            // What is there now; one this window cannot read is kept aside by the next edit.
            x.performance = std::make_shared<const PerformanceSet>(reread ? std::move(*reread) : PerformanceSet{});
            x.performanceBytes = rereadBytes;
            x.performanceError = reread ? std::string{} : "Songs and layouts: " + why;
            x.armFootswitches();
            if (x.footLayout >= x.performance->layouts.size() ||
                x.footPage >= x.performance->layouts[x.footLayout].pages.size())
                x.showStartupLayout();
        }
        x.error = "Another window changed the library's Songs and layouts; they are shown again. Make the change again.";
        return false;
    }
    if (!diagnostics.empty()) { x.error = "Songs and layouts not saved: " + diagnostic(diagnostics); return false; }
    if (x.bankRoot != root) return false; // Another library meanwhile: it was saved to the one asked for.
    x.performanceBytes = bytes;
    // The place in the Setlist stays where it still exists.
    if (x.setlistPosition && !sectionAt(next, *x.setlistPosition)) x.setlistPosition.reset();
    const auto layout = x.footLayout, page = x.footPage;
    x.performance = std::make_shared<const PerformanceSet>(std::move(next));
    x.performanceError.clear();
    x.error.clear();
    x.armFootswitches();
    // The page shown stays while it is still there.
    if (layout < x.performance->layouts.size() && page < x.performance->layouts[layout].pages.size()) {
        x.footLayout = layout; x.footPage = page;
    } else x.showStartupLayout();
    return true;
}
bool BesselProcessor::requestEditorSetlistPosition(SetlistPosition position, std::string *refusal) {
    const auto refuse = [&](std::string why) { if (refusal) *refusal = std::move(why); return false; };
    const auto shown = readEditorState();
    const auto *section = shown.performance ? sectionAt(*shown.performance, position) : nullptr;
    if (!section) return refuse("That Setlist place is not there");
    if (!requestEditorRecall(section->slot, section->scene, refusal)) return false;
    std::lock_guard lock(impl_->mutex);
    impl_->setlistPosition = position;
    return true;
}
bool BesselProcessor::requestEditorNavigate(SwitchAction action, std::string *refusal) {
    const auto refuse = [&](std::string why) { if (refusal) *refusal = std::move(why); return false; };
    const auto shown = freshState(*this);
    // A busy processor answers with its cached state, which may be out of date: refused as
    // busy (a footswitch tries again), never judged on it.
    if (shown.contended) return refuse("the current sound is busy. Try again.");
    if (!shown.performance || shown.performance->setlists.empty()) return refuse("No Setlist");
    // Before any section is played: the first Setlist's first Song.
    const auto from = shown.setlistPosition.value_or(SetlistPosition{});
    std::optional<SetlistPosition> to;
    if (!shown.setlistPosition && action != SwitchAction::previousSection && action != SwitchAction::previousSong)
        to = sectionAt(*shown.performance, from) ? std::optional{from} : navigate(*shown.performance, from, SwitchAction::nextSong);
    else
        to = navigate(*shown.performance, from, action);
    if (!to) return refuse("Nothing there");
    return requestEditorSetlistPosition(*to, refusal);
}
const FootswitchPage *footPageOf(const EditorState &shown) {
    if (!shown.performance || shown.footLayout >= shown.performance->layouts.size()) return nullptr;
    const auto &layout = shown.performance->layouts[shown.footLayout];
    return shown.footPage < layout.pages.size() ? &layout.pages[shown.footPage] : nullptr;
}
bool BesselProcessor::requestEditorSwitchAction(const SwitchBinding &b, std::string *refusal) {
    const auto refuse = [&](std::string why) { if (refusal) *refusal = std::move(why); return false; };
    constexpr auto busy = "the current sound is busy. Try again.";
    switch (b.action) {
    case SwitchAction::none: return true;
    case SwitchAction::preset: return requestEditorRecall(b.number, -1, refusal);
    case SwitchAction::scene: {
        const auto shown = readEditorState();
        if (b.number >= editorSceneCount || !shown.editToken) return refuse(busy);
        return requestEditorScene(b.number, *shown.editToken) || refuse(busy);
    }
    case SwitchAction::bypass:
    case SwitchAction::channel: {
        const auto shown = freshState(*this);
        if (shown.contended) return refuse(busy); // Cached state: never judged on it.
        const auto node = std::find_if(shown.nodes.begin(), shown.nodes.end(),
                                       [&](const EditorNode &n) { return n.instanceId == b.instanceId; });
        if (node == shown.nodes.end()) return refuse("This sound has no module " + b.instanceId);
        if (b.action == SwitchAction::channel) {
            if (b.number >= node->channels || !shown.editToken) return refuse("The module has no such Channel");
            return requestEditorChannel(b.instanceId, b.number, *shown.editToken) || refuse(busy);
        }
        const auto bypass = std::find_if(node->parameters.begin(), node->parameters.end(),
                                         [](const EditorParameter &p) { return p.id == "bypass"; });
        if (bypass == node->parameters.end()) return refuse("The module cannot be bypassed");
        // Automated by the host: toggled on the message thread from the host parameter, as a knob
        // would be (the rig's readback lags the host's value).
        if (bypass->hostSlot >= 0) {
            if (!juce::MessageManager::getInstanceWithoutCreating()) return refuse(busy);
            std::uint64_t epoch{};
            {
                std::lock_guard lock(impl_->mutex);
                epoch = impl_->editEpoch;
            }
            juce::MessageManager::callAsync([self = this, alive = impl_->alive, id = b.instanceId,
                                             slot = static_cast<std::size_t>(bypass->hostSlot), epoch] {
                if (alive->load()) self->toggleHostBypass(id, slot, epoch, 0);
            });
            return true;
        }
        return requestEditorParameter(b.instanceId, "bypass", bypass->value >= .5f ? 0.f : 1.f) || refuse(busy);
    }
    case SwitchAction::nextSection:
    case SwitchAction::previousSection:
    case SwitchAction::songStart:
    case SwitchAction::nextSong:
    case SwitchAction::previousSong: return requestEditorNavigate(b.action, refusal);
    case SwitchAction::nextPage:
    case SwitchAction::previousPage: {
        auto &x = *impl_;
        std::lock_guard lock(x.mutex);
        if (x.footLayout >= x.performance->layouts.size()) return refuse("No layout");
        const auto pages = static_cast<std::uint32_t>(x.performance->layouts[x.footLayout].pages.size());
        x.footPage = (x.footPage + (b.action == SwitchAction::nextPage ? 1 : pages - 1)) % pages;
        return true;
    }
    case SwitchAction::tuner: impl_->tunerToggles.fetch_add(1); return true;
    case SwitchAction::alias: return refuse("An alias acts through its switch");
    }
    return refuse("Unknown action");
}
void BesselProcessor::toggleHostBypass(std::string instanceId, std::size_t slot, std::uint64_t epoch, int attempts) {
    auto &x = *impl_;
    {
        std::lock_guard lock(x.mutex);
        if (x.editEpoch != epoch) return; // Another rig: the press was for the old one.
    }
    if (slot < hostSlotCount && x.parameters[slot]) {
        const float value = x.parameters[slot]->getValue() >= .5f ? 0.f : 1.f;
        if (requestEditorParameter(instanceId, "bypass", value)) return;
    }
    if (attempts >= 50) return; // Still busy after a second: given up, as other switch actions.
    juce::Timer::callAfterDelay(20, [self = this, alive = x.alive, id = std::move(instanceId), slot, epoch, attempts] {
        if (alive->load()) self->toggleHostBypass(id, slot, epoch, attempts + 1);
    });
}
bool BesselProcessor::requestEditorSwitch(std::size_t index, bool hold, std::string *refusal) {
    const auto shown = freshState(*this); // The binding of the page shown now.
    if (shown.contended) { if (refusal) *refusal = "the current sound is busy. Try again."; return false; }
    if (!footPageOf(shown) || index >= switchesPerPage) { if (refusal) *refusal = "No such switch"; return false; }
    return requestEditorSwitchAction(
        switchBinding(shown.performance->layouts[shown.footLayout], shown.footPage, index, hold), refusal);
}
bool BesselProcessor::requestEditorFootLayout(std::uint32_t layout, std::uint32_t page) {
    auto &x = *impl_;
    std::lock_guard lock(x.mutex);
    if (layout >= x.performance->layouts.size() || page >= x.performance->layouts[layout].pages.size()) return false;
    if (layout != x.footLayout) x.footFromPreset = false; // Chosen by hand: the next load leaves it.
    x.footLayout = layout; x.footPage = page;
    return true;
}
bool BesselProcessor::requestEditorBlankRig(std::string *refusal) {
    const auto refuse = [&](std::string why) { if (refusal) *refusal = std::move(why); return false; };
    constexpr auto busy = "the current sound is busy. Try again.";
    readEditorState();
    auto &x = *impl_;
    std::unique_lock lifecycle(x.assetLifecycle, std::try_to_lock);
    if (!lifecycle.owns_lock()) return refuse(busy);
    std::unique_lock lock(x.mutex, std::try_to_lock);
    if (!lock.owns_lock() || x.editorBusy.load() || x.graphPending()) return refuse(busy);
    const auto buses = layoutOf(getBusesLayout());
    x.clearHistory();
    x.presetStatus = "Opening a blank preset";
    // Like recalling a preset: the whole rig is replaced by the empty one (no
    // modules, no Scenes) and no library position is bound until it is
    // saved. The input level (the host's parameter 001) stays where it is.
    return x.startEditorJob(Impl::EditorJob::load, [&x, buses](std::uint64_t epoch) {
        auto preset = blankRig(buses);
        std::lock_guard commit(x.mutex);
        if (x.assetEpoch.load() != epoch) return;
        if (!x.engine) { x.layout = buses; x.spec = {48000, 128, 2 * interfacePairs}; }
        const auto values = x.values();
        for (auto &slotValue : preset.controls.hostSlots)
            if (slotValue.occupied && slotValue.slot < hostSlotCount) slotValue.normalizedValue = values[slotValue.slot];
        HostState state{std::move(preset), values};
        x.preflight(state, RigLoadMode::replaceRig, true);
        if (x.assetEpoch.load() != epoch) return;
        const auto forgotten = x.taps->forgetToneMatches(); // Another preset: the captures end.
        if (x.engine) {
            auto result = keepOnThrow(*x.taps, forgotten, [&] { return x.publish(state, RigLoadMode::replaceRig, true, true, true, nullptr); });
            if (result.outcome != RequestOutcome::accepted) { x.taps->keepToneMatches(forgotten); x.presetStatus = x.error; return; }
            x.explicitRestore = {};
            x.presetStatus = "Blank preset ready; waiting for audio to apply";
        } else {
            state.hostValues = x.values();
            x.configured = std::move(state);
            x.presetStatus = "Blank preset (configured; waiting for audio)";
        }
        x.clearBankBinding(); // Only once the blank rig was taken.
        x.custom = true; x.pickerLayout = buses; x.error.clear(); ++x.editEpoch;
        x.savedSound.reset();
        x.requestedAmpPath.clear(); x.requestedCabPath.clear();
    });
}
BeginResult BesselProcessor::loadPreset(RigPreset preset, RigLoadMode mode, bool adopt) {
    auto &x = *impl_;
    std::lock_guard lifecycle(x.assetLifecycle);
    x.cancelAndJoinAssetWork();
    std::lock_guard lock(x.mutex);
    try {
        if (!x.engine)
            throw std::runtime_error("Preset loading requires a prepared processor");
        HostState state{std::move(preset), x.values()};
        x.preflight(state, mode, adopt);
        const auto forgotten = x.taps->forgetToneMatches(); // Another preset: the captures end.
        auto result = keepOnThrow(*x.taps, forgotten, [&] { return x.publish(state, mode, adopt, false); });
        if (result.outcome != RequestOutcome::accepted) x.taps->keepToneMatches(forgotten);
        if (result.outcome == RequestOutcome::accepted) {
            ++x.editEpoch;
            x.custom = true;
            x.explicitRestore = {};
            x.pickerLayout.reset();
            x.clearBankBinding();
            x.presetStatus = "Imported sound is not linked to a bank preset";
            const auto requested = inspectRig(presetOf(state), controlsOf(state), x.layout);
            x.requestedAmpPath = requested.ampPath;
            x.requestedCabPath = requested.cabPath;
        }
        return result;
    } catch (const std::exception &e) {
        x.error = e.what();
        return {};
    }
}
namespace {
// Non-RT: a WAV / AIFF file as a DI clip at its own rate (checked: mono or stereo, length, finite).
AuditionClip decodeAuditionFile(const std::string &path) {
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const juce::File file(juce::String::fromUTF8(path.c_str()));
    if (!file.existsAsFile()) throw std::invalid_argument("The DI file cannot be found");
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (!reader) throw std::invalid_argument("Not an audio file BESSEL can read (WAV or AIFF)");
    if (reader->numChannels < 1 || reader->numChannels > 2) throw std::invalid_argument("The DI must be mono or stereo");
    const double rate = reader->sampleRate;
    if (!std::isfinite(rate) || rate < 8000 || rate > 384000)
        throw std::invalid_argument("The DI's sample rate is not supported (8-384 kHz)");
    if (reader->lengthInSamples > static_cast<juce::int64>(auditionMaximumClipSeconds * rate) + 1)
        throw std::invalid_argument("The DI is too long (at most 5 minutes)");
    const int frames = static_cast<int>(reader->lengthInSamples);
    juce::AudioBuffer<float> buffer(static_cast<int>(reader->numChannels), std::max(frames, 1));
    buffer.clear();
    if (frames > 0 && !reader->read(&buffer, 0, frames, 0, true, true))
        throw std::invalid_argument("The DI file could not be read");
    AuditionClip clip;
    clip.sampleRate = rate;
    for (int c = 0; c < buffer.getNumChannels(); ++c)
        clip.channels.emplace_back(buffer.getReadPointer(c), buffer.getReadPointer(c) + frames);
    checkAuditionClip(clip);
    return clip;
}
} // namespace
void BesselProcessor::Impl::startAuditionLoader(double rate) {
    std::optional<std::string> path;
    std::shared_ptr<const AuditionClip> source;
    {
        std::lock_guard session(auditionMutex);
        path = auditionSession.loading;
        source = auditionSession.source;
        if (!path && !source) return;
        auditionSession.clip = AuditionReading::Clip::loading;
        auditionSession.error.clear();
    }
    auditionLoader = std::jthread([this, path = std::move(path), rate, source = std::move(source)](std::stop_token stop) {
        try {
            auto decoded = source;
            if (path) decoded = std::make_shared<const AuditionClip>(decodeAuditionFile(*path));
            if (stop.stop_requested()) return; // Still loading: whoever stopped it starts it again.
            auto converted = std::make_shared<const AuditionClip>(resampleAudition(*decoded, rate, stop));
            if (stop.stop_requested()) return;
            std::shared_ptr<const AuditionClip> handed = converted;
            const bool taken = audition.setClip(handed); // handed: the clip it replaced, freed here.
            std::lock_guard session(auditionMutex);
            auditionSession.loading.reset();
            if (!taken) {
                auditionSession.clip = AuditionReading::Clip::failed;
                auditionSession.error = "The sample rate changed while loading: load the DI again";
                return;
            }
            auditionSession.source = decoded;
            auditionSession.hash = auditionHash(*decoded);
            auditionSession.clip = AuditionReading::Clip::ready;
        } catch (const std::exception &e) {
            // The DI before it is gone as well: what the bar names is what would play.
            std::shared_ptr<const AuditionClip> none;
            (void)audition.setClip(none);
            std::lock_guard session(auditionMutex);
            auditionSession.loading.reset();
            auditionSession.source.reset();
            auditionSession.hash = 0;
            auditionSession.clip = AuditionReading::Clip::failed;
            auditionSession.error = e.what();
        }
    });
}
bool BesselProcessor::auditionRefuse(std::string *refusal, std::string why) {
    if (refusal) *refusal = why;
    impl_->auditionSession.note = std::move(why);
    return false;
}
bool BesselProcessor::auditionLoad(std::string path, std::string *refusal) {
    auto &x = *impl_;
    if (path.empty()) {
        std::lock_guard session(x.auditionMutex);
        return auditionRefuse(refusal, "Choose a DI file");
    }
    std::lock_guard loader(x.auditionLoaderMutex);
    x.stopAuditionLoader(); // Before the session lock: the loader takes it when it finishes.
    {
        std::lock_guard session(x.auditionMutex);
        x.audition.setPlaying(false);
        auto &a = x.auditionSession;
        a.name = std::filesystem::path(path).filename().string();
        a.note.clear();
        a.loading = std::move(path);
        a.slotLevel = {}; // Levels of another DI are not compared with this one's.
        x.audition.restartLevel();
        a.slotGeneration = x.audition.levelGeneration();
    }
    x.startAuditionLoader(x.audition.sampleRate());
    return true;
}
bool BesselProcessor::auditionPlay(bool play, std::string *refusal) {
    auto &x = *impl_;
    std::lock_guard session(x.auditionMutex);
    if (play && x.auditionSession.clip != AuditionReading::Clip::ready)
        return auditionRefuse(refusal, "Load a DI first");
    if (!x.audition.setPlaying(play)) return auditionRefuse(refusal, "Load a DI first");
    x.auditionSession.note.clear();
    return true;
}
void BesselProcessor::auditionLoop(double startSeconds, double endSeconds) {
    auto &x = *impl_;
    std::lock_guard session(x.auditionMutex);
    const auto before = x.audition.loop();
    x.audition.setLoop(startSeconds, endSeconds);
    if (x.audition.loop() != before) { // Other material: measured again (no older reading counts).
        x.auditionSession.slotLevel = {};
        x.audition.restartLevel();
        x.auditionSession.slotGeneration = x.audition.levelGeneration();
    }
}
bool BesselProcessor::auditionCapture(std::int32_t slot, std::string *refusal) {
    auto &x = *impl_;
    // Before the session lock: reading may notify the host, which may call straight back in.
    const auto state = readEditorState();
    std::lock_guard session(x.auditionMutex);
    if (slot < 0 || slot > 1) return auditionRefuse(refusal, "No such slot");
    if (!state.prepared || state.pending || state.contended)
        return auditionRefuse(refusal, "Busy: capture again when the rig is ready");
    std::string bytes, key;
    std::uint64_t applied{};
    Impl::AuditionBinding binding;
    {
        std::lock_guard lock(x.mutex);
        if (!x.engine) return auditionRefuse(refusal, "Not running");
        const auto current = x.saved();
        auto encoded = encodeHostState(current);
        if (!encoded) return auditionRefuse(refusal, diagnostic(encoded.diagnostics));
        bytes = std::move(*encoded.value);
        key = auditionKey(current);
        applied = x.engine->readApplied().ticket.requestId;
        binding = x.binding();
    }
    auto &a = x.auditionSession;
    const auto index = static_cast<std::size_t>(slot);
    a.slots[index] = std::move(bytes);
    a.slotKeys[index] = std::move(key);
    a.slotBinding[index] = std::move(binding);
    a.slotApplied[index] = applied;
    a.slotLevel[index].reset();
    a.slot = slot;
    x.audition.restartLevel(); // This slot's level: measured from now on.
    a.slotGeneration = x.audition.levelGeneration();
    a.note.clear();
    return true;
}
bool BesselProcessor::auditionSwitch(std::int32_t slot, std::string *refusal) {
    auto &x = *impl_;
    const auto state = readEditorState(); // Before the session lock (see auditionCapture).
    std::lock_guard session(x.auditionMutex);
    auto &a = x.auditionSession;
    if (slot < 0 || slot > 1 || a.slots[static_cast<std::size_t>(slot)].empty())
        return auditionRefuse(refusal, slot == 1 ? "Capture B first" : "Capture A first");
    if (!state.prepared || state.pending || state.contended)
        return auditionRefuse(refusal, "Busy: switch again when the rig is ready");
    const auto index = static_cast<std::size_t>(slot);
    std::string original;
    Impl::AuditionBinding originalBinding;
    {
        std::lock_guard lock(x.mutex);
        if (!x.auditionHeld()) { // The first switch (or the rig was changed since): keep this rig.
            auto encoded = encodeHostState(x.saved());
            if (!encoded) return auditionRefuse(refusal, diagnostic(encoded.diagnostics));
            original = std::move(*encoded.value);
            originalBinding = x.binding();
        } else {
            original = x.auditionOriginal;
            originalBinding = x.auditionOriginalBinding;
        }
    }
    const auto &bytes = a.slots[index];
    const auto ticket = restoreState(bytes.data(), static_cast<int>(bytes.size()), true);
    if (!ticket) return auditionRefuse(refusal, "Could not switch: " + lastError());
    {
        std::lock_guard lock(x.mutex);
        x.auditionOriginal = std::move(original);
        x.auditionOriginalBinding = std::move(originalBinding);
        x.auditionHeard = a.slotKeys[index];
        x.auditionTicket = *ticket;
        // Linked to the original's bank preset only if captured on it: never to another.
        if (a.slotBinding[index] == x.auditionOriginalBinding) x.bindAudition(x.auditionOriginalBinding);
        else {
            x.clearBankBinding();
            x.presetStatus = "DI Audition: this sound is not linked to a bank preset";
        }
    }
    a.slotApplied[index] = ticket->requestId;
    a.slot = slot;
    if (a.matching) x.audition.setTrimDb(a.matchTrim()); // At once, not at the next reading.
    x.audition.restart(); // From the loop start, measured anew.
    a.slotGeneration = x.audition.levelGeneration();
    a.note.clear();
    return true;
}
bool BesselProcessor::auditionMatch(bool on, std::string *refusal) {
    auto &x = *impl_;
    std::lock_guard session(x.auditionMutex);
    auto &a = x.auditionSession;
    if (!on) {
        a.matching = false;
        x.audition.setTrimDb(0);
        a.note.clear();
        return true;
    }
    if (!a.slotLevel[0] || !a.slotLevel[1])
        return auditionRefuse(refusal, "Play the DI loop on A and on B first (whole passes, at least 2 s each)");
    if (a.slotLevel[0]->averageDb < auditionSilentDb || a.slotLevel[1]->averageDb < auditionSilentDb)
        return auditionRefuse(refusal, "Too quiet to match: is the DI silent?");
    a.matching = true;
    a.note.clear();
    return true;
}
void BesselProcessor::auditionReset() {
    auto &x = *impl_;
    std::lock_guard session(x.auditionMutex);
    auto &a = x.auditionSession;
    x.audition.setPlaying(false);
    x.audition.setTrimDb(0);
    a.slots = {};
    a.slotKeys = {};
    a.slotLevel = {};
    a.slot = -1;
    a.matching = false;
    a.note.clear();
    std::string original;
    Impl::AuditionBinding binding;
    {
        std::lock_guard lock(x.mutex);
        if (x.auditionHeld()) {
            original = x.auditionOriginal;
            binding = x.auditionOriginalBinding;
        } else x.auditionOriginal.clear();
    }
    if (original.empty()) {
        a.candidate = false;
        return;
    }
    if (!restoreState(original.data(), static_cast<int>(original.size()), true)) {
        a.note = "Could not put the earlier rig back: " + lastError();
        return; // Still held: saves keep writing it.
    }
    std::lock_guard lock(x.mutex);
    x.auditionOriginal.clear();
    x.bindAudition(binding); // Its bank preset again (unless the library changed since).
    x.presetStatus = x.activePresetSlot ? "DI Audition: back to " + std::to_string(*x.activePresetSlot + 1) + ": " + x.activePresetName
                                        : "Current host sound is not linked to a bank preset";
    a.candidate = false;
}
bool BesselProcessor::auditionAdopt(std::string *refusal) {
    auto &x = *impl_;
    const auto state = readEditorState(); // Before the session lock (see auditionCapture).
    std::lock_guard session(x.auditionMutex);
    auto &a = x.auditionSession;
    bool held{};
    {
        std::lock_guard lock(x.mutex);
        held = x.auditionHeld();
    }
    const float trim = x.audition.trimDb();
    if (!held && trim == 0) return auditionRefuse(refusal, "Nothing to adopt: no level change and no A/B switch");
    if (trim != 0) {
        const EditorParameter *gain = nullptr;
        for (const auto &node : state.nodes)
            if (node.instanceId == outputLevelId)
                for (const auto &parameter : node.parameters)
                    if (parameter.id == "gain") gain = &parameter;
        if (!gain) return auditionRefuse(refusal, "This rig has no OUT 1 level yet: select OUT 1 once, then Adopt");
        if (gain->hostSlot >= 0) return auditionRefuse(refusal, "OUT 1 level is automated by the host: change it there");
        const float value = gain->value * std::pow(10.f, trim / 20.f);
        if (!std::isfinite(value) || value < gain->minimum || value > gain->maximum)
            return auditionRefuse(refusal, "Adopting this trim would take OUT 1 level out of its range");
        if (!requestEditorParameter(outputLevelId, "gain", value))
            return auditionRefuse(refusal, "Busy: adopt again when the rig is ready");
    }
    {
        std::lock_guard lock(x.mutex);
        x.auditionOriginal.clear(); // The sounding rig is the rig now.
    }
    a.candidate = false;
    x.audition.setTrimDb(0);
    a.slots = {};
    a.slotKeys = {};
    a.slotLevel = {};
    a.slot = -1;
    a.matching = false;
    char text[96];
    if (trim != 0) std::snprintf(text, sizeof text, "Adopted: OUT 1 level %+.1f dB; this sound is the rig now", trim);
    else std::snprintf(text, sizeof text, "Adopted: this sound is the rig now");
    a.note = text;
    return true;
}
AuditionReading BesselProcessor::readAudition() {
    auto &x = *impl_;
    std::lock_guard session(x.auditionMutex);
    auto &a = x.auditionSession;
    AuditionReading r;
    r.clip = a.clip;
    r.name = a.name;
    r.error = a.error;
    r.note = a.note;
    if (a.source) {
        r.seconds = static_cast<double>(a.source->frames()) / a.source->sampleRate;
        r.sourceRate = a.source->sampleRate;
        r.channels = static_cast<std::uint32_t>(a.source->channels.size());
        r.hash = a.hash;
    }
    r.playing = x.audition.playing();
    r.sounding = x.audition.sounding();
    r.position = x.audition.positionSeconds();
    r.loop = x.audition.loop();
    r.level = x.audition.level();
    // A reading belongs to the slot that sounds when it was measured after that slot's capture or
    // switch, under the request that slot's rig runs as, while the rig still sounds as captured.
    // Any other change since (a knob, an edit, a preset): no slot sounds. Never waits for the
    // processor (the bar polls this).
    if (std::unique_lock lock(x.mutex, std::try_to_lock); lock.owns_lock()) {
        a.candidate = x.auditionHeld();
        if (a.slot >= 0) {
            const auto index = static_cast<std::size_t>(a.slot);
            if (x.latest.requestId != a.slotApplied[index] ||
                (!x.graphPending() && auditionKey(x.saved()) != a.slotKeys[index]))
                a.slot = -1;
        }
    }
    r.candidate = a.candidate;
    if (a.slot >= 0) {
        const auto index = static_cast<std::size_t>(a.slot);
        r.levelCurrent = r.level.generation == a.slotGeneration && r.level.applied == a.slotApplied[index];
        if (r.levelCurrent && r.level.valid()) a.slotLevel[index] = r.level;
    }
    if (a.matching) {
        const bool quiet = (a.slotLevel[0] && a.slotLevel[0]->averageDb < auditionSilentDb) ||
                           (a.slotLevel[1] && a.slotLevel[1]->averageDb < auditionSilentDb);
        if (quiet) a.note = "Too quiet to match: is the DI silent?"; // Measured again since Match was turned on.
        const float trim = a.matchTrim();
        x.audition.setTrimDb(trim);
        if (quiet) {
        } else if (a.slot == 1 && a.slotLevel[1] && a.slotLevel[1]->peakDb + trim > -0.5f) {
            char text[96];
            std::snprintf(text, sizeof text, "B may clip after matching (peak %+.1f dBFS)", a.slotLevel[1]->peakDb + trim);
            a.note = text;
        } else if (a.slotLevel[0] && a.slotLevel[1] &&
                   std::abs(a.slotLevel[0]->averageDb - a.slotLevel[1]->averageDb) > auditionTrimLimitDb)
            a.note = "Match limited to 18 dB";
        r.note = a.note;
    }
    r.trimDb = x.audition.trimDb();
    r.captured = {!a.slots[0].empty(), !a.slots[1].empty()};
    r.slotLevel = a.slotLevel;
    r.slot = a.slot;
    r.matching = a.matching;
    return r;
}
} // namespace bessel::desktop
juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter() {
    // Each plug-in target compiles this with its own MIDI setting.
    return new bessel::desktop::BesselProcessor(bessel::desktop::BesselProcessor::Interfaces::plugin,
                                               JucePlugin_WantsMidiInput != 0);
}

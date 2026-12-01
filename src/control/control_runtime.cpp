#include "bessel/control/control_runtime.hpp"
#include "bessel/modules/effects.hpp"
#include "bessel/engine/realtime_guard.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace bessel {
namespace {
constexpr std::size_t none = std::numeric_limits<std::size_t>::max();
bool idValid(std::string_view s) noexcept {
    return !s.empty() && s.size() <= 255 && s.find('\0') == s.npos;
}
bool definitionValid(const ParameterDefinition &d) noexcept {
    return idValid(d.id) && idValid(d.unit) && d.schemaVersion == 1 && std::isfinite(d.minimum) &&
           std::isfinite(d.maximum) && d.minimum < d.maximum && std::isfinite(d.defaultValue) &&
           d.defaultValue >= d.minimum && d.defaultValue <= d.maximum &&
           (!d.logarithmic || (d.minimum > 0 && !d.discrete)) &&
           (!d.discrete ||
            (std::trunc(d.minimum) == d.minimum && std::trunc(d.maximum) == d.maximum &&
             std::trunc(d.defaultValue) == d.defaultValue));
}
bool inRange(const ParameterDefinition &d, float value) noexcept {
    return std::isfinite(value) && value >= d.minimum && value <= d.maximum &&
           (!d.discrete || std::trunc(value) == value);
}
struct FixedAddress {
    std::array<char, 256> node{}, parameter{};
    void set(const ParameterAddress &a) noexcept {
        node.fill(0);
        parameter.fill(0);
        std::copy(a.instanceId.begin(), a.instanceId.end(), node.begin());
        std::copy(a.parameterId.begin(), a.parameterId.end(), parameter.begin());
    }
    bool matches(const ParameterAddress &a) const noexcept {
        return std::string_view(node.data()) == a.instanceId &&
               std::string_view(parameter.data()) == a.parameterId;
    }
    bool matches(const FixedAddress &a) const noexcept {
        return node == a.node && parameter == a.parameter;
    }
    ParameterAddress address() const { return {node.data(), parameter.data()}; }
};
struct ParameterPod {
    float base{}, target{}, effective{};
    ControlSource source{ControlSource::base};
};
struct SceneValuePod {
    float value{};
    bool present{};
};
struct BindingPod {
    TakeoverState state{TakeoverState::inactive};
    float anchor{}, lastPosition{};
    bool released{}, owns{};
};
struct SourcePod {
    float position{};
    bool connected{};
};
struct MacroPod {
    float position{};
    bool hasValue{};
};
// A Modifier's clock and output: cycles (LFO) or steps (sequencer) since it started, and its
// output (0-1, after damping); hasOutput once it has ticked.
struct ModifierPod {
    double phase{};
    float output{};
    bool hasOutput{};
};
struct HostPod {
    FixedAddress address;
    float normalized{};
    std::size_t parameter{none};
    bool occupied{}, targetValid{};
};
struct State {
    std::uint64_t generation{}, revision{}, sequence{};
    std::size_t scene{none};
    std::vector<ParameterPod> parameters;
    std::vector<SceneValuePod> sceneValues;
    std::vector<BindingPod> bindings;
    std::vector<SourcePod> sources;
    std::vector<MacroPod> macros;
    std::vector<HostPod> hosts;
    std::vector<unsigned char> stomps;
    // Channels (schema 7): each parameter's value in each Channel ([channel * parameters + p]),
    // the Channel each module with Channels has now and with no Scene choice, and each Scene's
    // choice ([scene * groups + group]; value: the Channel).
    std::vector<SceneValuePod> channelValues, sceneChannels;
    std::vector<unsigned char> channel, baseChannel;
    std::uint64_t frame{}; // Frames since the stream started (the Modifier grid).
    std::vector<ModifierPod> modifiers;
    void copyFrom(const State &x) noexcept {
        frame = x.frame;
        std::copy(x.modifiers.begin(), x.modifiers.end(), modifiers.begin());
        generation = x.generation;
        revision = x.revision;
        sequence = x.sequence;
        scene = x.scene;
        std::copy(x.parameters.begin(), x.parameters.end(), parameters.begin());
        std::copy(x.sceneValues.begin(), x.sceneValues.end(), sceneValues.begin());
        std::copy(x.bindings.begin(), x.bindings.end(), bindings.begin());
        std::copy(x.sources.begin(), x.sources.end(), sources.begin());
        std::copy(x.macros.begin(), x.macros.end(), macros.begin());
        std::copy(x.hosts.begin(), x.hosts.end(), hosts.begin());
        std::copy(x.stomps.begin(), x.stomps.end(), stomps.begin());
        std::copy(x.channelValues.begin(), x.channelValues.end(), channelValues.begin());
        std::copy(x.sceneChannels.begin(), x.sceneChannels.end(), sceneChannels.begin());
        std::copy(x.channel.begin(), x.channel.end(), channel.begin());
        std::copy(x.baseChannel.begin(), x.baseChannel.end(), baseChannel.begin());
    }
};
// A module with Channels.
struct ChannelGroup {
    std::string instance;
    std::size_t count{};
    bool ignored{}; // Scene Ignore: Scenes do not change its Channel.
};
struct Leaf {
    std::size_t parameter{};
    float minimum{}, maximum{}, exponent{1};
    bool linear{}; // BindingTarget::linear.
};
struct Binding {
    std::string id;
    std::size_t scene{}, source{};
    Leaf leaf;
    TakeoverPolicy policy{};
    bool map{}; // From the Control Map (copied into every Scene).
};
struct Scene {
    std::string id;
    std::vector<std::size_t> bindings;
    std::vector<std::pair<std::size_t, std::size_t>> macroSources{};
    std::vector<SceneMidiMessage> midi{}; // Sent when it is entered.
};
struct Macro {
    std::string id;
    std::vector<Leaf> leaves;
};
struct Stomp {
    std::string id;
    bool momentary{};
    std::vector<std::pair<std::size_t, float>> values;
};
float mapped(const Leaf &l, float position, const ParameterDefinition &d) noexcept {
    const auto shaped = std::pow(position, l.exponent);
    // A log parameter moves on its log scale between the binding's two ends.
    // A "segment" choice moves in equal segments of the travel: the multiplexer's four inputs
    // at 0-31, 32-63, 64-95 and 96-127 of a CC (spec 21). Every other choice rounds, as saved
    // projects expect (a source position is mapped again when a project is restored).
    if (d.unit == "segment" && l.minimum != l.maximum) {
        const float low = std::min(l.minimum, l.maximum), high = std::max(l.minimum, l.maximum);
        const float along = l.maximum > l.minimum ? shaped : 1 - shaped;
        return std::min(high, low + std::floor(along * (high - low + 1)));
    }
    auto v = d.logarithmic && !l.linear && l.minimum > 0 && l.maximum > 0
        ? static_cast<float>(l.minimum * std::pow(static_cast<double>(l.maximum) / l.minimum, shaped))
        : l.minimum + (l.maximum - l.minimum) * shaped;
    return d.discrete ? std::round(v) : v;
}
bool reachable(const Leaf &l, float v) noexcept {
    return v >= std::min(l.minimum, l.maximum) && v <= std::max(l.minimum, l.maximum);
}
bool semantic(const ParameterSpec &a, const ParameterSpec &b) noexcept {
    const auto &x = a.definition;
    const auto &y = b.definition;
    return a.address == b.address && a.typeId == b.typeId &&
           a.algorithmVersion == b.algorithmVersion && x.schemaVersion == y.schemaVersion &&
           x.unit == y.unit && x.minimum == y.minimum && x.maximum == y.maximum &&
           x.discrete == y.discrete;
}
} // namespace

std::optional<float> normalizeParameter(const ParameterDefinition &d, float v) noexcept {
    if (!definitionValid(d) || !inRange(d, v))
        return {};
    if (d.logarithmic)
        return static_cast<float>(std::log(v / d.minimum) / std::log(d.maximum / d.minimum));
    return (v - d.minimum) / (d.maximum - d.minimum);
}
std::optional<float> denormalizeParameter(const ParameterDefinition &d, float v) noexcept {
    if (!definitionValid(d) || !std::isfinite(v) || v < 0 || v > 1)
        return {};
    auto result = d.logarithmic
        ? static_cast<float>(d.minimum * std::pow(static_cast<double>(d.maximum) / d.minimum, v))
        : d.minimum + v * (d.maximum - d.minimum);
    result = std::clamp(result, d.minimum, d.maximum); // Against rounding at the ends.
    return d.discrete ? std::round(result) : result;
}
std::vector<ParameterSpec> makeBuiltinCatalog(const RigPreset &p) {
    std::vector<ParameterSpec> result;
    for (const auto &n : p.graph.nodes)
        if (n.typeId == "utility.gain") {
            result.push_back({{n.instanceId, "gain"},
                              n.typeId,
                              1,
                              {"gain", "linear", -16, 16, 1, 1, 64, false},
                              n.gain});
            result.push_back({{n.instanceId, "bypass"},
                              n.typeId,
                              1,
                              {"bypass", "boolean", 0, 1, 0, 1, 0, true},
                              0});
        } else if (n.typeId == "utility.merge") {
            // The two levels start from the node's stored mix; the rest from their defaults.
            for (auto &definition : mergeParameters()) {
                const bool level = definition.id == "level_a" || definition.id == "level_b";
                const auto initial = level ? std::clamp(n.mixGains[definition.id == "level_a" ? 0 : 1],
                                                        -mergeLevelMaximum, mergeLevelMaximum)
                                           : definition.defaultValue;
                result.push_back({{n.instanceId, definition.id}, n.typeId, 1, std::move(definition), initial});
            }
        } else
            for (auto &definition : effectParameters(n.typeId)) {
                const auto initial = definition.defaultValue;
                result.push_back({{n.instanceId, definition.id}, n.typeId, 1, std::move(definition),
                                  initial});
            }
    return result;
}

struct PreparedControl::Impl {
    RigPreset preset;
    std::vector<ParameterSpec> catalog;
    ControlLimits limits;
    RigLoadMode mode{};
    bool adopt{};
    std::vector<Scene> scenes;
    std::vector<Binding> bindings;
    std::vector<std::string> sourceIds;
    std::vector<std::uint32_t> sourceKeys; // midiCcKey of each source; 0 = not MIDI CC.
    // With a Control Map and no Scenes: the one internal Scene (ID "", no
    // values) that carries it, always selected. none otherwise.
    std::size_t hidden{none};
    std::vector<Macro> macros;
    std::vector<Stomp> stomps;
    struct Modifier {
        ModifierDefinition definition;
        std::vector<Leaf> leaves;
    };
    std::vector<Modifier> modifiers;
    // Per parameter: the Modifier moving it and which of its targets, or none.
    std::vector<std::pair<std::size_t, std::size_t>> modulated;
    std::vector<ChannelGroup> groups;
    // Audio owner: the Scene whose MIDI messages wait for the audio callback (none: no wait).
    std::size_t pendingMidi{none};
    // Scene Revert: the Scene in force as it was entered (its values and Channel choices), put
    // back when it is left. Audio owner; sized at compile.
    bool revert{};
    std::vector<SceneValuePod> entryValues, entryChannels;
    bool revertable(std::size_t scene) const noexcept { return revert && scene != none && scene != hidden; }
    void snapshotEntry() noexcept {
        if (!revertable(state.scene)) return;
        std::copy_n(state.sceneValues.begin() + static_cast<std::ptrdiff_t>(state.scene * catalog.size()), catalog.size(),
                    entryValues.begin());
        std::copy_n(state.sceneChannels.begin() + static_cast<std::ptrdiff_t>(state.scene * groups.size()), groups.size(),
                    entryChannels.begin());
    }
    void revertScene() noexcept {
        if (!revertable(state.scene)) return;
        std::copy(entryValues.begin(), entryValues.end(),
                  state.sceneValues.begin() + static_cast<std::ptrdiff_t>(state.scene * catalog.size()));
        std::copy(entryChannels.begin(), entryChannels.end(),
                  state.sceneChannels.begin() + static_cast<std::ptrdiff_t>(state.scene * groups.size()));
    }
    // Per parameter: its module's Channel group (none: no Channels, and a bypass, which Scenes
    // keep); whether its module is Scene Ignore (its values are its base values in every Scene).
    std::vector<std::size_t> group;
    std::vector<unsigned char> ignored;
    State state;
    std::vector<unsigned char> dirty;
    std::vector<ParameterEvent> events;
    struct Buffer {
        mutable std::atomic<int> ownership{0};
        State state;
    };
    std::array<Buffer, 3> buffers;
    std::atomic<unsigned> published{3};
    const Impl *transitionFrom{};
    std::uint64_t previousGeneration{};
    bool redirectReady{};
    std::vector<unsigned char> macroCompatible, sourceCompatible;
    std::vector<std::size_t> parameterMigration, sceneMigration, bindingMigration, sourceMigration,
        stompMigration, macroMigration, groupMigration, modifierMigration;
    std::size_t parameter(std::string_view node, std::string_view id) const noexcept {
        for (std::size_t i = 0; i < catalog.size(); ++i)
            if (catalog[i].address.instanceId == node && catalog[i].address.parameterId == id)
                return i;
        return none;
    }
    std::size_t parameter(const ParameterAddress &a) const noexcept {
        return parameter(a.instanceId, a.parameterId);
    }
    template <class T>
    static std::size_t named(const std::vector<T> &v, std::string_view id) noexcept {
        for (std::size_t i = 0; i < v.size(); ++i)
            if (v[i].id == id)
                return i;
        return none;
    }
    std::size_t source(std::string_view id) const noexcept {
        for (std::size_t i = 0; i < sourceIds.size(); ++i)
            if (sourceIds[i] == id)
                return i;
        return none;
    }
    std::size_t host(std::size_t p) const noexcept {
        for (std::size_t i = 0; i < state.hosts.size(); ++i)
            if (state.hosts[i].occupied && state.hosts[i].parameter == p)
                return i;
        return none;
    }
    std::size_t activeBinding(std::size_t p) const noexcept {
        if (state.scene != none)
            for (auto i : scenes[state.scene].bindings)
                if (bindings[i].leaf.parameter == p)
                    return i;
        return none;
    }
    SceneValuePod *sceneValue(std::size_t p) noexcept {
        return state.scene == none ? nullptr : &state.sceneValues[state.scene * catalog.size() + p];
    }
    // The Scene's own value of p is used unless p's module is Scene Ignore or takes p from its
    // Channel (a Scene then keeps its stored value, unused).
    bool usesScene(std::size_t p) const noexcept { return usesSceneIn(state.scene, p); }
    bool usesSceneIn(std::size_t scene, std::size_t p) const noexcept {
        return scene != none && !ignored[p] && group[p] == none && state.sceneValues[scene * catalog.size() + p].present;
    }
    SceneValuePod *channelValue(std::size_t p) noexcept {
        if (group[p] == none) return nullptr;
        auto &v = state.channelValues[state.channel[group[p]] * catalog.size() + p];
        return v.present ? &v : nullptr;
    }
    // The stored value p takes now: the Scene's, else its Channel's, else its base value.
    float configured(std::size_t p) const noexcept {
        if (usesScene(p)) return state.sceneValues[state.scene * catalog.size() + p].value;
        if (group[p] != none) {
            const auto &c = state.channelValues[state.channel[group[p]] * catalog.size() + p];
            if (c.present) return c.value;
        }
        return state.parameters[p].base;
    }
    ControlSource configuredSource(std::size_t p) noexcept {
        return usesScene(p) ? ControlSource::scene : ControlSource::base;
    }
    std::size_t groupOf(std::string_view instance) const noexcept {
        for (std::size_t g = 0; g < groups.size(); ++g)
            if (groups[g].instance == instance) return g;
        return none;
    }
    // The Channel a Scene (none: Scenes off) gives module group g.
    unsigned char channelIn(std::size_t scene, std::size_t g) const noexcept {
        if (scene != none && !groups[g].ignored) {
            const auto &choice = state.sceneChannels[scene * groups.size() + g];
            if (choice.present) return static_cast<unsigned char>(choice.value);
        }
        return state.baseChannel[g];
    }
    void selectChannel(std::size_t g, unsigned char c) noexcept {
        if (state.scene != none && state.scene != hidden && !groups[g].ignored)
            state.sceneChannels[state.scene * groups.size() + g] = {static_cast<float>(c), true};
        else
            state.baseChannel[g] = c;
        state.channel[g] = c;
        for (std::size_t p = 0; p < catalog.size(); ++p) {
            if (group[p] != g || host(p) != none) continue;
            const auto b = activeBinding(p);
            if (b != none && state.bindings[b].owns) continue; // A control holding it keeps it.
            target(p, configured(p), configuredSource(p));
            // A waiting pickup picks up at the Channel's value, as after a Scene change.
            if (b != none && state.bindings[b].state == TakeoverState::waiting &&
                bindings[b].policy == TakeoverPolicy::pickup)
                state.bindings[b].anchor = state.parameters[p].target;
        }
    }
    void refresh(std::size_t p) noexcept {
        auto &v = state.parameters[p];
        float effective = v.target;
        if (host(p) == none) {
            for (std::size_t i = 0; i < stomps.size(); ++i)
                if (state.stomps[i])
                    for (const auto &action : stomps[i].values)
                        if (action.first == p)
                            effective = action.second;
            // A Modifier moves it over whatever is stored (never written there); a host slot
            // owns it over the Modifier.
            if (const auto [m, l] = modulated[p]; m != none && state.modifiers[m].hasOutput)
                effective = mapped(modifiers[m].leaves[l], state.modifiers[m].output, catalog[p].definition);
        }
        if (v.effective != effective)
            dirty[p] = 1;
        v.effective = effective;
    }
    void target(std::size_t p, float value, ControlSource source) noexcept {
        state.parameters[p].target = value;
        state.parameters[p].source = source;
        refresh(p);
    }
    void engage(std::size_t b, bool retain) noexcept {
        auto &v = state.bindings[b];
        const auto &def = bindings[b];
        auto &s = state.sources[def.source];
        const auto p = def.leaf.parameter;
        v.released = false;
        v.owns = false;
        v.anchor = state.parameters[p].target;
        v.lastPosition = s.position;
        if (host(p) != none) {
            v.state = TakeoverState::hostSuspended;
            return;
        }
        if (!s.connected) {
            v.state = TakeoverState::offline;
            return;
        }
        if (def.policy == TakeoverPolicy::immediate) {
            v.state = TakeoverState::acquired;
            v.owns = true;
            target(p, mapped(def.leaf, s.position, catalog[p].definition), ControlSource::physical);
        } else {
            v.state = TakeoverState::waiting;
            if (def.policy == TakeoverPolicy::pickup && !retain)
                v.anchor = state.parameters[p].target;
        }
    }
    void selectScene(std::size_t next) noexcept {
        revertScene(); // Leaving (or selecting again) a Scene with Revert drops its edits.
        std::fill(state.stomps.begin(), state.stomps.end(), 0);
        for (auto &b : state.bindings)
            b = {};
        state.scene = next;
        for (std::size_t g = 0; g < groups.size(); ++g)
            state.channel[g] = channelIn(next, g);
        for (std::size_t p = 0; p < catalog.size(); ++p) {
            auto h = host(p);
            auto b = activeBinding(p);
            if (h != none)
                target(p, *denormalizeParameter(catalog[p].definition, state.hosts[h].normalized),
                       ControlSource::host);
            else if (b == none || bindings[b].policy != TakeoverPolicy::hold)
                target(p, configured(p), configuredSource(p));
            else
                refresh(p);
        }
        snapshotEntry();
        if (next != none) {
            for (auto b : scenes[next].bindings)
                engage(b, false);
            for (const auto &route : scenes[next].macroSources)
                if (state.sources[route.first].connected)
                    state.macros[route.second] = {state.sources[route.first].position, true};
        }
    }
    bool canManual(std::size_t p, float value, bool release) const noexcept {
        if (p == none || !inRange(catalog[p].definition, value) || host(p) != none)
            return false;
        // A Scene's own pickup binding must stay reachable from every value its Scene can
        // store (it could not engage again); a Control Map binding simply waits.
        const bool editsScene = usesScene(p);
        for (const auto &candidate : bindings)
            if (candidate.leaf.parameter == p && candidate.policy == TakeoverPolicy::pickup && !candidate.map) {
                const bool affected = editsScene ? candidate.scene == state.scene : !usesSceneIn(candidate.scene, p);
                if (affected && !reachable(candidate.leaf, value))
                    return false;
            }
        auto b = activeBinding(p);
        if (b == none)
            return true;
        const auto &v = state.bindings[b];
        // A pickup or hold Control Map binding gives way (manual, below): it
        // can take over again on crossing / movement. Immediate cannot.
        if (v.owns && !release &&
            (!bindings[b].map || bindings[b].policy == TakeoverPolicy::immediate))
            return false;
        if (v.state == TakeoverState::waiting && bindings[b].policy == TakeoverPolicy::pickup && !bindings[b].map &&
            !reachable(bindings[b].leaf, value))
            return false;
        return true;
    }
    void manual(std::size_t p, float value, bool release) noexcept {
        if (usesScene(p))
            sceneValue(p)->value = value;
        else if (group[p] != none)
            state.channelValues[state.channel[group[p]] * catalog.size() + p] = {value, true};
        else
            state.parameters[p].base = value;
        target(p, value, configuredSource(p));
        auto b = activeBinding(p);
        if (b != none) {
            auto &v = state.bindings[b];
            v.anchor = value;
            if (release) {
                v.released = true;
                v.owns = false;
                v.state = TakeoverState::inactive;
            } else if (bindings[b].map && bindings[b].policy != TakeoverPolicy::immediate &&
                       v.state != TakeoverState::offline && v.state != TakeoverState::hostSuspended) {
                // A knob edit takes the value back from its MIDI control,
                // which picks it up again once it reaches the new value.
                v.owns = false;
                v.state = TakeoverState::waiting;
            }
        }
    }
    void physical(std::size_t sourceIndex, float position) noexcept {
        auto &s = state.sources[sourceIndex];
        const bool wasConnected = s.connected;
        const float previous = s.position;
        s.connected = true;
        s.position = position;
        if (state.scene == none)
            return;
        for (const auto &route : scenes[state.scene].macroSources)
            if (route.first == sourceIndex)
                state.macros[route.second] = {position, true};
        for (auto b : scenes[state.scene].bindings) {
            const auto &def = bindings[b];
            if (def.source != sourceIndex)
                continue;
            auto &v = state.bindings[b];
            const auto p = def.leaf.parameter;
            if (host(p) != none) {
                v.state = TakeoverState::hostSuspended;
                v.lastPosition = position;
                continue;
            }
            if (v.released) {
                v.lastPosition = position;
                continue;
            }
            if (!wasConnected) {
                engage(b, true);
                if (def.policy == TakeoverPolicy::hold)
                    continue;
                if (def.policy == TakeoverPolicy::pickup &&
                    mapped(def.leaf, position, catalog[p].definition) != v.anchor)
                    continue;
            }
            const float newValue = mapped(def.leaf, position, catalog[p].definition);
            const float oldValue = mapped(def.leaf, previous, catalog[p].definition);
            if (v.state == TakeoverState::acquired ||
                (def.policy == TakeoverPolicy::hold && position != previous) ||
                (def.policy == TakeoverPolicy::pickup &&
                 ((oldValue <= v.anchor && newValue >= v.anchor) ||
                  (oldValue >= v.anchor && newValue <= v.anchor)))) {
                v.state = TakeoverState::acquired;
                v.owns = true;
                target(p, newValue, ControlSource::physical);
            }
            v.lastPosition = position;
        }
    }
    // A Modifier's output (before damping) at `phase`: cycles of an LFO, steps of a sequencer.
    static float modifierValue(const ModifierDefinition &d, double phase) noexcept {
        if (d.kind == ModifierKind::sequencer) {
            const auto step = static_cast<std::uint64_t>(std::floor(phase)) % d.steps.size();
            return d.steps[static_cast<std::size_t>(step)];
        }
        if (d.kind != ModifierKind::lfo) return static_cast<float>(phase); // The envelope: its level.
        const double x = phase + d.phaseDegrees / 360.0, cycle = std::floor(x), frac = x - cycle;
        switch (d.shape) {
        case 0: return static_cast<float>(.5 + .5 * std::sin(2 * std::numbers::pi * frac)); // Sine.
        case 1: return static_cast<float>(frac < .5 ? 2 * frac : 2 - 2 * frac);              // Triangle.
        case 2: return frac < .5 ? 1.f : 0.f;                                                // Square.
        case 3: return static_cast<float>(frac);                                             // Saw up.
        default: {                                                     // Sample and hold: per cycle.
            auto z = static_cast<std::uint64_t>(static_cast<std::int64_t>(cycle)) + 0x9e3779b97f4a7c15ull;
            z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
            z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
            z ^= z >> 31;
            return static_cast<float>(z >> 40) / static_cast<float>(1u << 24);
        }
        }
    }
    // A one-pole step toward a target over `ms` (0: at once), one interval long.
    static double follow(double from, double to, double ms, double sampleRate) noexcept {
        if (ms <= 0) return to;
        const double a = std::exp(-static_cast<double>(modifierInterval) / (ms / 1000.0 * sampleRate));
        return a * from + (1 - a) * to;
    }
    void tickModifiers(double sampleRate, double tempo, float inputPeak) noexcept {
        if (!(tempo > 0) || !std::isfinite(tempo)) tempo = 120;
        for (std::size_t m = 0; m < modifiers.size(); ++m) {
            const auto &d = modifiers[m].definition;
            auto &pod = state.modifiers[m];
            if (d.kind == ModifierKind::envelope) {
                // The input's level, raised by the sensitivity, from -60 dB (0) to 0 dB (1); it
                // rises over the attack and falls over the release. Kept in phase.
                const double db = inputPeak > 0 ? 20 * std::log10(inputPeak) + d.sensitivityDb : -120;
                const double level = std::clamp((db + 60) / 60, 0.0, 1.0);
                pod.phase = follow(pod.phase, level, level > pod.phase ? d.attackMs : d.releaseMs, sampleRate);
            }
            const float raw = modifierValue(d, pod.phase);
            pod.output = pod.hasOutput ? static_cast<float>(follow(pod.output, raw, d.dampingMs, sampleRate)) : raw;
            pod.hasOutput = true;
            if (d.kind == ModifierKind::envelope) {
                for (const auto &leaf : modifiers[m].leaves)
                    if (leaf.parameter != none) refresh(leaf.parameter);
                continue;
            }
            // Cycles (steps) per second; with a division one lasts that many beats.
            const double rate = d.division ? tempo / 60.0 / delayDivisionBeats[d.division - 1] : d.rateHz;
            pod.phase += rate * modifierInterval / sampleRate;
            for (const auto &leaf : modifiers[m].leaves)
                if (leaf.parameter != none) refresh(leaf.parameter);
        }
    }
    void initializeBuffers() {
        dirty.resize(catalog.size(), 1);
        events.resize(catalog.size());
        for (auto &b : buffers)
            b.state = state;
    }
};

PreparedControl::PreparedControl(std::unique_ptr<Impl> p) : impl_(std::move(p)) {
    if (!impl_)
        throw std::invalid_argument("null prepared control payload");
}
PreparedControl::~PreparedControl() {
    realtime::noteForbidden(realtime::Operation::planDestruction);
}
std::span<const ParameterSpec> PreparedControl::catalog() const noexcept { return impl_->catalog; }
RigLoadMode PreparedControl::loadMode() const noexcept { return impl_->mode; }
const RigPreset &PreparedControl::preset() const noexcept { return impl_->preset; }
std::size_t PreparedControl::parameterCount() const noexcept { return impl_->catalog.size(); }
std::uint64_t PreparedControl::generation() const noexcept { return impl_->state.generation; }
std::uint64_t PreparedControl::revision() const noexcept { return impl_->state.revision; }
std::uint64_t PreparedControl::lastSequence() const noexcept { return impl_->state.sequence; }
void PreparedControl::beginBlock() noexcept {}
HostValueOutcome PreparedControl::applyHostValue(HostValueEvent event) noexcept {
    auto &x = *impl_;
    if (x.state.revision == std::numeric_limits<std::uint64_t>::max() ||
        event.slot >= x.limits.maxHostSlots || !std::isfinite(event.normalizedValue) ||
        event.normalizedValue < 0 || event.normalizedValue > 1)
        return HostValueOutcome::rejected;
    auto &host = x.state.hosts[event.slot];
    if (!host.occupied)
        return HostValueOutcome::unbound;
    host.normalized = event.normalizedValue;
    if (host.parameter != none)
        x.target(host.parameter,
                 *denormalizeParameter(x.catalog[host.parameter].definition, event.normalizedValue),
                 ControlSource::host);
    ++x.state.revision;
    return HostValueOutcome::applied;
}
bool PreparedControl::applyPhysical(PhysicalEvent event) noexcept {
    auto &x = *impl_;
    if (x.state.revision == std::numeric_limits<std::uint64_t>::max() || event.key == 0 ||
        !std::isfinite(event.position) || event.position < 0 || event.position > 1)
        return false;
    bool used = false;
    for (std::size_t i = 0; i < x.sourceKeys.size(); ++i)
        if (x.sourceKeys[i] == event.key) {
            x.physical(i, event.position);
            used = true;
        }
    if (used)
        ++x.state.revision;
    return used;
}
bool channelParameter(std::string_view parameterId, std::string_view unit) noexcept {
    return parameterId != "bypass" && unit != "button" && unit != "curve";
}
std::optional<std::uint32_t> selectedChannel(const ControlDocument &c, std::string_view sceneId,
                                             std::string_view instanceId) {
    const auto set = std::find_if(c.channels.begin(), c.channels.end(),
                                  [&](const ChannelSet &s) { return s.instanceId == instanceId; });
    if (set == c.channels.end()) return std::nullopt;
    const bool ignored = std::find(c.sceneIgnore.begin(), c.sceneIgnore.end(), instanceId) != c.sceneIgnore.end();
    if (!ignored)
        for (const auto &scene : c.scenes)
            if (scene.id == sceneId)
                for (const auto &choice : scene.channels)
                    if (choice.instanceId == instanceId && choice.channel < set->values.size()) return choice.channel;
    return set->channel;
}
namespace {
// The stored value's place (null: none stored), as storedValue / storeValue describe.
template <class Document, class Value = std::conditional_t<std::is_const_v<Document>, const ParameterValue, ParameterValue>>
Value *storedSlot(Document &c, std::string_view sceneId, const ParameterAddress &a, std::string_view unit,
                  std::vector<ParameterValue> **list = nullptr) {
    const auto find = [&](auto &values) -> Value * {
        for (auto &v : values)
            if (v.address == a) return &v;
        return nullptr;
    };
    const bool ignored = std::find(c.sceneIgnore.begin(), c.sceneIgnore.end(), a.instanceId) != c.sceneIgnore.end();
    if (channelParameter(a.parameterId, unit))
        if (const auto chosen = selectedChannel(c, sceneId, a.instanceId))
            for (auto &set : c.channels)
                if (set.instanceId == a.instanceId) {
                    auto &values = set.values[*chosen];
                    if constexpr (!std::is_const_v<Document>) if (list) *list = &values;
                    if (auto *v = find(values)) return v;
                    goto base; // No value in that Channel: the base value.
                }
    if (!ignored)
        for (auto &scene : c.scenes)
            if (scene.id == sceneId)
                if (auto *v = find(scene.values)) return v;
base:
    if constexpr (!std::is_const_v<Document>) if (list && !*list) *list = &c.baseValues;
    return find(c.baseValues);
}
} // namespace
float bindingValue(const BindingTarget &t, float position, const ParameterDefinition &d) noexcept {
    return mapped({0, t.minimum, t.maximum, t.curveExponent, t.linear}, position, d);
}
std::optional<float> storedValue(const ControlDocument &c, std::string_view sceneId, const ParameterAddress &a,
                                 std::string_view unit) {
    if (const auto *v = storedSlot(c, sceneId, a, unit)) return v->value;
    return std::nullopt;
}
void storeValue(ControlDocument &c, std::string_view sceneId, const ParameterAddress &a, std::string_view unit,
                float value) {
    std::vector<ParameterValue> *list = nullptr;
    if (auto *v = storedSlot(c, sceneId, a, unit, &list)) v->value = value;
    else list->push_back({a, value});
}
std::string midiCcSourceId(std::uint32_t channel, std::uint32_t controller) {
    return "midi:*:" + std::to_string(channel) + ":cc:" + std::to_string(controller);
}
std::uint32_t midiCcKey(std::string_view id) noexcept {
    constexpr std::string_view prefix = "midi:*:";
    if (!id.starts_with(prefix)) return 0;
    id.remove_prefix(prefix.size());
    const auto number = [&](std::uint32_t limit) -> std::optional<std::uint32_t> {
        std::uint32_t value = 0;
        std::size_t digits = 0;
        while (digits < id.size() && digits < 3 && id[digits] >= '0' && id[digits] <= '9')
            value = value * 10 + static_cast<std::uint32_t>(id[digits++] - '0');
        if (digits == 0 || (digits > 1 && id[0] == '0') || value > limit) return std::nullopt;
        id.remove_prefix(digits);
        return value;
    };
    const auto channel = number(16);
    if (!channel || !id.starts_with(":cc:")) return 0;
    id.remove_prefix(4);
    const auto controller = number(127);
    if (!controller || !id.empty()) return 0;
    return midiCcKey(*channel, *controller);
}
std::optional<float> PreparedControl::audioHostValue(std::uint32_t slot) const noexcept {
    const auto &hosts = impl_->state.hosts;
    if (slot >= hosts.size() || !hosts[slot].occupied)
        return {};
    return hosts[slot].normalized;
}

bool PreparedControl::validateCommand(const ControlCommand &c) const noexcept {
    const auto &x = *impl_;
    if (c.id.size() > 255 || c.address.instanceId.size() > 255 ||
        c.address.parameterId.size() > 255 || !std::isfinite(c.value))
        return false;
    switch (c.kind) {
    case ControlCommandKind::manual: {
        auto p = x.parameter(c.address);
        return p != none && inRange(x.catalog[p].definition, c.value);
    }
    case ControlCommandKind::scene:
        return Impl::named(x.scenes, c.id) != none;
    case ControlCommandKind::physical:
        return x.source(c.id) != none && c.value >= 0 && c.value <= 1;
    case ControlCommandKind::disconnect:
        return x.source(c.id) != none;
    case ControlCommandKind::hostValue:
        return c.hostSlot < x.limits.maxHostSlots && c.value >= 0 && c.value <= 1;
    case ControlCommandKind::bindHost:
        return c.hostSlot < x.limits.maxHostSlots && x.parameter(c.address) != none &&
               c.value >= 0 && c.value <= 1;
    case ControlCommandKind::releaseHost:
        return c.hostSlot < x.limits.maxHostSlots;
    case ControlCommandKind::macro:
        return Impl::named(x.macros, c.id) != none && c.value >= 0 && c.value <= 1;
    case ControlCommandKind::stomp:
        return Impl::named(x.stomps, c.id) != none && (c.value == 0 || c.value == 1);
    case ControlCommandKind::channel: {
        const auto g = x.groupOf(c.id);
        return g != none && c.value >= 0 && c.value < static_cast<float>(x.groups[g].count) && std::trunc(c.value) == c.value;
    }
    }
    return false;
}
ControlOutcome PreparedControl::apply(const ControlCommand &c) noexcept {
    if (impl_->state.revision == std::numeric_limits<std::uint64_t>::max() || !validateCommand(c))
        return ControlOutcome::rejected;
    auto &x = *impl_;
    switch (c.kind) {
    case ControlCommandKind::manual: {
        auto p = x.parameter(c.address);
        if (!x.canManual(p, c.value, c.explicitRelease))
            return ControlOutcome::rejected;
        x.manual(p, c.value, c.explicitRelease);
        break;
    }
    case ControlCommandKind::scene: {
        // Entering a Scene sends its MIDI messages; selecting the one in force only with resend.
        const auto next = Impl::named(x.scenes, c.id);
        if ((next != x.state.scene || x.preset.controls.sceneMidiResend) && !x.scenes[next].midi.empty())
            x.pendingMidi = next;
        x.selectScene(next);
        break;
    }
    case ControlCommandKind::physical:
        x.physical(x.source(c.id), c.value);
        break;
    case ControlCommandKind::disconnect: {
        auto source = x.source(c.id);
        x.state.sources[source].connected = false;
        if (x.state.scene != none)
            for (auto b : x.scenes[x.state.scene].bindings)
                if (x.bindings[b].source == source && !x.state.bindings[b].released &&
                    x.host(x.bindings[b].leaf.parameter) == none)
                    x.state.bindings[b].state = TakeoverState::offline;
        break;
    }
    case ControlCommandKind::bindHost: {
        auto &h = x.state.hosts[c.hostSlot];
        auto p = x.parameter(c.address);
        if (h.occupied || x.host(p) != none)
            return ControlOutcome::rejected;
        h.address.set(c.address);
        h.parameter = p;
        h.normalized = c.value;
        h.occupied = true;
        h.targetValid = true;
        x.target(p, *denormalizeParameter(x.catalog[p].definition, c.value), ControlSource::host);
        auto b = x.activeBinding(p);
        if (b != none)
            x.state.bindings[b].state = TakeoverState::hostSuspended;
        break;
    }
    case ControlCommandKind::hostValue: {
        auto &h = x.state.hosts[c.hostSlot];
        if (!h.occupied)
            return ControlOutcome::rejected;
        h.normalized = c.value;
        if (h.parameter != none)
            x.target(h.parameter, *denormalizeParameter(x.catalog[h.parameter].definition, c.value),
                     ControlSource::host);
        break;
    }
    case ControlCommandKind::releaseHost: {
        auto &h = x.state.hosts[c.hostSlot];
        if (!h.occupied)
            return ControlOutcome::rejected;
        auto p = h.parameter;
        h.occupied = false;
        if (p != none) {
            x.target(p, x.configured(p), x.configuredSource(p));
            auto b = x.activeBinding(p);
            if (b != none)
                x.engage(b, false);
        }
        break;
    }
    case ControlCommandKind::macro: {
        const auto index = Impl::named(x.macros, c.id);
        const auto &macro = x.macros[index];
        for (const auto &leaf : macro.leaves)
            if (!x.canManual(leaf.parameter,
                             mapped(leaf, c.value, x.catalog[leaf.parameter].definition),
                             c.explicitRelease))
                return ControlOutcome::rejected;
        for (const auto &leaf : macro.leaves)
            x.manual(leaf.parameter, mapped(leaf, c.value, x.catalog[leaf.parameter].definition),
                     c.explicitRelease);
        x.state.macros[index] = {c.value, true};
        break;
    }
    case ControlCommandKind::stomp: {
        const auto i = Impl::named(x.stomps, c.id);
        const auto &s = x.stomps[i];
        for (const auto &a : s.values)
            if (x.host(a.first) != none)
                return ControlOutcome::rejected;
        if (s.momentary)
            x.state.stomps[i] = c.value == 1;
        else if (c.value == 1)
            x.state.stomps[i] = !x.state.stomps[i];
        for (const auto &a : s.values)
            x.refresh(a.first);
        break;
    }
    case ControlCommandKind::channel:
        x.selectChannel(x.groupOf(c.id), static_cast<unsigned char>(c.value));
        break;
    }
    ++x.state.revision;
    x.state.sequence = std::max(x.state.sequence, c.sequence);
    return ControlOutcome::applied;
}
bool PreparedControl::applyParameter(const ParameterEvent &e, ParameterEvent &out) noexcept {
    auto &x = *impl_;
    if (x.state.revision == std::numeric_limits<std::uint64_t>::max())
        return false;
    auto p = x.parameter(e.instanceId, e.parameterId);
    if (!x.canManual(p, e.value, false))
        return false;
    x.manual(p, e.value, false);
    ++x.state.revision;
    x.dirty[p] = 0;
    out = {x.catalog[p].address.instanceId, x.catalog[p].address.parameterId,
           x.state.parameters[p].effective, e.sampleOffset,
           x.catalog[p].definition.smoothingFrames};
    return true;
}
std::span<const ParameterEvent> PreparedControl::takeEvents(std::uint32_t offset) noexcept {
    auto &x = *impl_;
    std::size_t count = 0;
    for (std::size_t p = 0; p < x.catalog.size(); ++p)
        if (x.dirty[p]) {
            const auto &spec = x.catalog[p];
            x.events[count++] = {spec.address.instanceId, spec.address.parameterId,
                                 x.state.parameters[p].effective, offset,
                                 spec.definition.smoothingFrames};
            x.dirty[p] = 0;
        }
    return {x.events.data(), count};
}
std::span<const SceneMidiMessage> PreparedControl::takeSceneMidi() noexcept {
    auto &x = *impl_;
    const auto scene = std::exchange(x.pendingMidi, none);
    if (scene == none) return {};
    return x.scenes[scene].midi;
}
bool PreparedControl::hasModifiers() const noexcept { return !impl_->modifiers.empty(); }
std::uint32_t PreparedControl::framesToModifierTick() const noexcept {
    return static_cast<std::uint32_t>((modifierInterval - impl_->state.frame % modifierInterval) % modifierInterval);
}
void PreparedControl::tickModifiers(double sampleRate, double tempo, float inputPeak) noexcept {
    if (sampleRate > 0 && std::isfinite(sampleRate))
        impl_->tickModifiers(sampleRate, tempo, std::isfinite(inputPeak) ? std::max(inputPeak, 0.f) : 0.f);
}
void PreparedControl::advanceFrames(std::uint32_t frames) noexcept { impl_->state.frame += frames; }
void PreparedControl::publish() noexcept {
    auto &x = *impl_;
    const auto current = x.published.load(std::memory_order_acquire);
    for (unsigned i = 0; i < 3; ++i)
        if (i != current) {
            int free = 0;
            if (!x.buffers[i].ownership.compare_exchange_strong(free, -1,
                                                                std::memory_order_acquire))
                continue;
            x.buffers[i].state.copyFrom(x.state);
            x.buffers[i].ownership.store(0, std::memory_order_release);
            x.published.store(i, std::memory_order_release);
            return;
        }
}
std::optional<ControlFrame> PreparedControl::snapshot() const {
    const auto &x = *impl_;
    for (unsigned attempt = 0; attempt < 8; ++attempt) {
        auto index = x.published.load(std::memory_order_acquire);
        if (index >= 3)
            return {};
        auto &buffer = x.buffers[index];
        int readers = buffer.ownership.load(std::memory_order_relaxed);
        if (readers < 0 || readers == std::numeric_limits<int>::max() ||
            !buffer.ownership.compare_exchange_strong(readers, readers + 1,
                                                      std::memory_order_acquire))
            continue;
        struct Pin {
            const Impl::Buffer &buffer;
            ~Pin() { buffer.ownership.fetch_sub(1, std::memory_order_release); }
        } pin{buffer};
        if (index != x.published.load(std::memory_order_acquire))
            continue;
        const auto &s = buffer.state;
        ControlFrame result;
        result.generation = s.generation;
        result.controlRevision = s.revision;
        result.lastSequence = s.sequence;
        result.document = x.preset.controls;
        result.document.baseValues.clear();
        for (std::size_t p = 0; p < x.catalog.size(); ++p)
            result.document.baseValues.push_back({x.catalog[p].address, s.parameters[p].base});
        for (std::size_t scene = 0; scene < x.scenes.size(); ++scene) {
            if (scene == x.hidden) continue; // Not a Scene of the document.
            auto &values = result.document.scenes[scene].values;
            values.clear();
            for (std::size_t p = 0; p < x.catalog.size(); ++p) {
                const auto &v = s.sceneValues[scene * x.catalog.size() + p];
                if (v.present)
                    values.push_back({x.catalog[p].address, v.value});
            }
        }
        // Channels: the live values and selections of the modules that have them.
        result.document.channels.clear();
        for (std::size_t g = 0; g < x.groups.size(); ++g) {
            ChannelSet set{x.groups[g].instance, s.baseChannel[g], std::vector<std::vector<ParameterValue>>(x.groups[g].count)};
            for (std::size_t c = 0; c < x.groups[g].count; ++c)
                for (std::size_t p = 0; p < x.catalog.size(); ++p)
                    if (x.group[p] == g && s.channelValues[c * x.catalog.size() + p].present)
                        set.values[c].push_back({x.catalog[p].address, s.channelValues[c * x.catalog.size() + p].value});
            result.document.channels.push_back(std::move(set));
        }
        for (std::size_t scene = 0; scene < x.scenes.size(); ++scene) {
            if (scene == x.hidden) continue;
            auto &choices = result.document.scenes[scene].channels;
            choices.clear();
            for (std::size_t g = 0; g < x.groups.size(); ++g)
                if (const auto &choice = s.sceneChannels[scene * x.groups.size() + g]; choice.present)
                    choices.push_back({x.groups[g].instance, static_cast<std::uint32_t>(choice.value)});
        }
        std::erase_if(result.document.sceneIgnore, [&](const std::string &instance) {
            for (const auto &spec : x.catalog) if (spec.address.instanceId == instance) return false;
            return true;
        });
        result.document.hostSlots.clear();
        for (std::size_t h = 0; h < s.hosts.size(); ++h)
            if (s.hosts[h].occupied)
                result.document.hostSlots.push_back(
                    {static_cast<std::uint32_t>(h), s.hosts[h].address.address(),
                     s.hosts[h].normalized, true, s.hosts[h].targetValid});
        if (s.scene != none)
            result.state.sceneId = x.scenes[s.scene].id;
        for (std::size_t p = 0; p < x.catalog.size(); ++p) {
            const auto &v = s.parameters[p];
            ParameterReadback r{x.catalog[p].address, v.base, v.effective, {}, v.source};
            if (s.scene != none) {
                const auto &sv = s.sceneValues[s.scene * x.catalog.size() + p];
                if (sv.present)
                    r.sceneValue = sv.value;
            }
            if (v.source != ControlSource::host)
                for (std::size_t t = 0; t < x.stomps.size(); ++t)
                    if (s.stomps[t])
                        for (const auto &a : x.stomps[t].values)
                            if (a.first == p)
                                r.source = ControlSource::stomp;
            result.state.parameters.push_back(std::move(r));
        }
        if (s.scene != none)
            for (auto b : x.scenes[s.scene].bindings) {
                const auto &d = x.bindings[b];
                const auto &v = s.bindings[b];
                result.state.bindings.push_back(
                    {d.id, x.catalog[d.leaf.parameter].address, v.state, v.anchor, v.lastPosition});
            }
        for (std::size_t i = 0; i < x.sourceIds.size(); ++i)
            result.state.sources.push_back(
                {x.sourceIds[i], s.sources[i].position, s.sources[i].connected});
        for (std::size_t i = 0; i < x.stomps.size(); ++i)
            result.state.stomps.push_back({x.stomps[i].id, s.stomps[i] != 0});
        for (std::size_t i = 0; i < x.macros.size(); ++i)
            result.state.macros.push_back(
                {x.macros[i].id, s.macros[i].position, s.macros[i].hasValue});
        return result;
    }
    return {};
}

std::vector<Diagnostic> PreparedControl::prepareTransition(const PreparedControl &previous) {
    auto &x = *impl_;
    const auto &old = *previous.impl_;
    std::vector<Diagnostic> errors;
    auto fail = [&](std::string message) {
        errors.push_back({"control.transition", {}, {}, std::move(message)});
    };
    if (x.mode == RigLoadMode::sameRigEdit && x.preset.graph.rigId != old.preset.graph.rigId)
        fail("sameRigEdit requires the same rig identity");
    // Host slots are identities, so reducing capacity while preserving slots is
    // incompatible even when a particular slot is currently unoccupied.
    if (!x.adopt && x.mode != RigLoadMode::restoreDaw &&
        x.state.hosts.size() < old.state.hosts.size())
        fail("preserved host slot capacity cannot shrink");
    x.parameterMigration.assign(x.catalog.size(), none);
    for (std::size_t p = 0; p < x.catalog.size(); ++p) {
        auto o = old.parameter(x.catalog[p].address);
        if (o != none && semantic(x.catalog[p], old.catalog[o]))
            x.parameterMigration[p] = o;
    }
    x.sceneMigration.assign(x.scenes.size(), none);
    for (std::size_t s = 0; s < x.scenes.size(); ++s)
        x.sceneMigration[s] = Impl::named(old.scenes, x.scenes[s].id);
    x.groupMigration.assign(x.groups.size(), none);
    for (std::size_t g = 0; g < x.groups.size(); ++g)
        x.groupMigration[g] = old.groupOf(x.groups[g].instance);
    x.sourceMigration.assign(x.sourceIds.size(), none);
    for (std::size_t s = 0; s < x.sourceIds.size(); ++s)
        x.sourceMigration[s] = old.source(x.sourceIds[s]);
    x.bindingMigration.assign(x.bindings.size(), none);
    for (std::size_t b = 0; b < x.bindings.size(); ++b) {
        const auto &n = x.bindings[b];
        for (std::size_t o = 0; o < old.bindings.size(); ++o) {
            const auto &ob = old.bindings[o];
            if (n.id != ob.id || x.scenes[n.scene].id != old.scenes[ob.scene].id ||
                x.catalog[n.leaf.parameter].address != old.catalog[ob.leaf.parameter].address)
                continue;
            if (x.parameterMigration[n.leaf.parameter] != ob.leaf.parameter)
                continue;
            if (x.sourceIds[n.source] != old.sourceIds[ob.source] || n.policy != ob.policy ||
                n.leaf.minimum != ob.leaf.minimum || n.leaf.maximum != ob.leaf.maximum ||
                n.leaf.exponent != ob.leaf.exponent || n.leaf.linear != ob.leaf.linear || n.map != ob.map) {
                // A Control Map edit may change its bindings (they start afresh).
                if (x.mode == RigLoadMode::sameRigEdit && !n.map && !ob.map)
                    fail("same-Rig binding semantics changed: " + n.id);
            } else
                x.bindingMigration[b] = o;
        }
    }
    if (x.mode == RigLoadMode::sameRigEdit)
        for (std::size_t b = 0; b < x.bindings.size(); ++b)
            if (x.bindingMigration[b] == none && !x.bindings[b].map &&
                x.parameterMigration[x.bindings[b].leaf.parameter] != none)
                fail("same-Rig edit adds or changes a compatible target's owner: " +
                     x.bindings[b].id);
    x.stompMigration.assign(x.stomps.size(), none);
    for (std::size_t i = 0; i < x.stomps.size(); ++i) {
        auto o = Impl::named(old.stomps, x.stomps[i].id);
        if (o == none)
            continue;
        const auto &a = x.stomps[i];
        const auto &b = old.stomps[o];
        bool compatible = a.momentary == b.momentary && a.values.size() == b.values.size();
        for (std::size_t j = 0; compatible && j < a.values.size(); ++j)
            compatible = x.parameterMigration[a.values[j].first] == b.values[j].first &&
                         a.values[j].second == b.values[j].second;
        if (compatible)
            x.stompMigration[i] = o;
        else if (x.mode == RigLoadMode::sameRigEdit)
            fail("same-Rig Stomp semantics changed: " + a.id);
    }
    if (x.mode == RigLoadMode::sameRigEdit) {
        for (const auto &scene : old.scenes)
            if (!scene.id.empty() && Impl::named(x.scenes, scene.id) == none) // "": the hidden one.
                fail("same-Rig edit removes a potentially active Scene: " + scene.id);
        for (std::size_t o = 0; o < old.bindings.size(); ++o) {
            const auto &b = old.bindings[o];
            auto p = x.parameter(old.catalog[b.leaf.parameter].address);
            if (!b.map && p != none && x.parameterMigration[p] != none &&
                std::find(x.bindingMigration.begin(), x.bindingMigration.end(), o) ==
                    x.bindingMigration.end())
                fail("same-Rig edit changes a compatible target's binding: " + b.id);
        }
    }
    x.sourceCompatible.assign(x.sourceIds.size(), 0);
    for (std::size_t source = 0; source < x.sourceIds.size(); ++source) {
        bool compatible = x.sourceMigration[source] != none;
        for (std::size_t b = 0; compatible && b < x.bindings.size(); ++b)
            if (x.bindings[b].source == source && x.bindingMigration[b] == none)
                compatible = false;
        for (std::size_t b = 0; compatible && b < old.bindings.size(); ++b)
            if (old.bindings[b].source == x.sourceMigration[source] &&
                std::find(x.bindingMigration.begin(), x.bindingMigration.end(), b) ==
                    x.bindingMigration.end())
                compatible = false;
        x.sourceCompatible[source] = compatible;
    }
    x.macroCompatible.assign(x.macros.size(), 0);
    x.macroMigration.assign(x.macros.size(), none);
    for (std::size_t m = 0; m < x.macros.size(); ++m) {
        const auto &macro = x.macros[m];
        const auto i = Impl::named(old.macros, macro.id);
        if (i == none)
            continue;
        const auto &prior = old.macros[i];
        bool compatible = macro.leaves.size() == prior.leaves.size();
        for (std::size_t l = 0; compatible && l < macro.leaves.size(); ++l) {
            const auto &a = macro.leaves[l];
            const auto &b = prior.leaves[l];
            compatible = x.parameterMigration[a.parameter] == b.parameter &&
                         a.minimum == b.minimum && a.maximum == b.maximum &&
                         a.exponent == b.exponent;
        }
        x.macroCompatible[m] = compatible;
        if (compatible)
            x.macroMigration[m] = i;
    }
    // A Modifier that keeps its timing keeps its clock (an edit does not restart its LFO).
    x.modifierMigration.assign(x.modifiers.size(), none);
    for (std::size_t m = 0; m < x.modifiers.size(); ++m)
        for (std::size_t o = 0; o < old.modifiers.size(); ++o) {
            const auto &a = x.modifiers[m].definition, &b = old.modifiers[o].definition;
            if (a.id == b.id && a.kind == b.kind && a.shape == b.shape && a.rateHz == b.rateHz &&
                a.division == b.division && a.phaseDegrees == b.phaseDegrees && a.steps == b.steps)
                x.modifierMigration[m] = o;
        }
    x.transitionFrom = errors.empty() ? &old : nullptr;
    return errors;
}
void PreparedControl::activate(std::uint64_t generation, const PreparedControl *previous) noexcept {
    auto &x = *impl_;
    const auto *old = previous ? previous->impl_.get() : nullptr;
    // The Modifier grid is the stream's, whatever rig is loaded (a load lands on a block
    // boundary, which depends on the host's blocks).
    if (old) x.state.frame = old->state.frame;
    const bool transition = old && x.transitionFrom == old;
    if (transition) {
        x.previousGeneration = old->state.generation;
        x.redirectReady = true;
        if (x.mode == RigLoadMode::sameRigEdit) {
            const auto &s = old->state;
            for (std::size_t p = 0; p < x.catalog.size(); ++p)
                if (x.parameterMigration[p] != none)
                    x.state.parameters[p] = s.parameters[x.parameterMigration[p]];
            for (std::size_t scene = 0; scene < x.scenes.size(); ++scene)
                if (x.sceneMigration[scene] != none)
                    for (std::size_t p = 0; p < x.catalog.size(); ++p)
                        if (x.parameterMigration[p] != none)
                            x.state.sceneValues[scene * x.catalog.size() + p] =
                                s.sceneValues[x.sceneMigration[scene] * old->catalog.size() +
                                              x.parameterMigration[p]];
            // Channels: a module that had them keeps its live values and selections (each
            // Channel both have); one given Channels by this edit takes the document's.
            for (std::size_t g = 0; g < x.groups.size(); ++g) {
                const auto og = x.groupMigration[g];
                if (og == none) continue;
                const auto count = std::min(x.groups[g].count, old->groups[og].count);
                for (std::size_t p = 0; p < x.catalog.size(); ++p) {
                    const auto o = x.parameterMigration[p];
                    if (x.group[p] != g || o == none || old->group[o] != og) continue;
                    for (std::size_t c = 0; c < count; ++c)
                        x.state.channelValues[c * x.catalog.size() + p] = s.channelValues[c * old->catalog.size() + o];
                }
                if (s.baseChannel[og] < x.groups[g].count) x.state.baseChannel[g] = s.baseChannel[og];
                for (std::size_t scene = 0; scene < x.scenes.size(); ++scene) {
                    const auto os = x.sceneMigration[scene];
                    if (os == none) continue;
                    const auto &choice = s.sceneChannels[os * old->groups.size() + og];
                    if (choice.present && choice.value < static_cast<float>(x.groups[g].count))
                        x.state.sceneChannels[scene * x.groups.size() + g] = choice;
                }
            }
            // A module whose Channels this edit removes keeps its sound: each Scene takes the
            // values of the Channel it selected, and with no Scene the base takes the base Channel's.
            for (std::size_t p = 0; p < x.catalog.size(); ++p) {
                const auto o = x.parameterMigration[p];
                if (o == none || x.group[p] != none || old->group[o] == none) continue;
                const auto og = old->group[o];
                const auto channelValue = [&](std::size_t c) { return s.channelValues[c * old->catalog.size() + o]; };
                if (const auto v = channelValue(s.baseChannel[og]); v.present) x.state.parameters[p].base = v.value;
                for (std::size_t scene = 0; scene < x.scenes.size(); ++scene) {
                    const auto os = x.sceneMigration[scene];
                    if (os == none || os == old->hidden) continue;
                    const auto &choice = s.sceneChannels[os * old->groups.size() + og];
                    const auto v = channelValue(choice.present ? static_cast<std::size_t>(choice.value) : s.baseChannel[og]);
                    // A Channel without a value played the base value.
                    x.state.sceneValues[scene * x.catalog.size() + p] = {v.present ? v.value : s.parameters[o].base, true};
                }
            }
            // A module made Scene Ignore by this edit keeps the value it has now as its base, and
            // with Channels the Channel it plays now as its base Channel.
            for (std::size_t p = 0; p < x.catalog.size(); ++p) {
                const auto o = x.parameterMigration[p];
                // (A parameter taken from a Channel keeps its Channels; its base value is what a
                // Channel without a value plays, so it stays.)
                if (o != none && x.ignored[p] && !old->ignored[o] && x.group[p] == none)
                    x.state.parameters[p].base = old->configured(o);
            }
            for (std::size_t g = 0; g < x.groups.size(); ++g) {
                const auto og = x.groupMigration[g];
                if (og != none && x.groups[g].ignored && !old->groups[og].ignored &&
                    s.channel[og] < x.groups[g].count)
                    x.state.baseChannel[g] = s.channel[og];
            }
            x.state.scene = s.scene == none ? none : Impl::named(x.scenes, old->scenes[s.scene].id);
            if (x.state.scene == none) x.state.scene = x.hidden;
            for (std::size_t g = 0; g < x.groups.size(); ++g) x.state.channel[g] = x.channelIn(x.state.scene, g);
            for (std::size_t b = 0; b < x.bindings.size(); ++b)
                if (x.bindingMigration[b] != none)
                    x.state.bindings[b] = s.bindings[x.bindingMigration[b]];
            for (std::size_t i = 0; i < x.sourceIds.size(); ++i)
                if (x.sourceMigration[i] != none)
                    x.state.sources[i] = s.sources[x.sourceMigration[i]];
            for (std::size_t i = 0; i < x.stomps.size(); ++i)
                if (x.stompMigration[i] != none)
                    x.state.stomps[i] = s.stomps[x.stompMigration[i]];
            for (std::size_t i = 0; i < x.macros.size(); ++i)
                if (x.macroMigration[i] != none)
                    x.state.macros[i] = s.macros[x.macroMigration[i]];
            // New targets take the draft value for the now-current Scene, and so does a parameter
            // whose module gained or lost Channels or Scene Ignore in this edit, unless a host slot
            // or a control holding it keeps it.
            for (std::size_t p = 0; p < x.catalog.size(); ++p) {
                const auto o = x.parameterMigration[p];
                if (o == none) {
                    x.target(p, x.configured(p), x.configuredSource(p));
                    continue;
                }
                if ((x.group[p] == none) == (old->group[o] == none) && x.ignored[p] == old->ignored[o]) continue;
                if (old->host(o) != none) continue;
                const auto b = x.activeBinding(p);
                if (b != none && x.state.bindings[b].owns) continue;
                x.target(p, x.configured(p), x.configuredSource(p));
            }
            // A parameter a removed Control Map binding owned goes back to its
            // stored value; a new Control Map binding of the Scene engages.
            for (std::size_t o = 0; o < old->bindings.size(); ++o) {
                if (!old->bindings[o].map || !s.bindings[o].owns) continue;
                const auto p = x.parameter(old->catalog[old->bindings[o].leaf.parameter].address);
                if (p == none || x.parameterMigration[p] == none) continue;
                bool kept = false;
                for (std::size_t b = 0; b < x.bindings.size(); ++b)
                    kept |= x.bindingMigration[b] == o;
                if (!kept && x.host(p) == none) x.target(p, x.configured(p), x.configuredSource(p));
            }
            if (x.state.scene != none)
                for (auto b : x.scenes[x.state.scene].bindings)
                    if (x.bindingMigration[b] == none && x.bindings[b].map)
                        x.engage(b, false);
            for (std::size_t m = 0; m < x.modifiers.size(); ++m)
                if (x.modifierMigration[m] != none) x.state.modifiers[m] = s.modifiers[x.modifierMigration[m]];
            // A Scene entered in this block before the edit landed still sends its MIDI.
            if (old->pendingMidi != none)
                for (std::size_t scene = 0; scene < x.scenes.size(); ++scene)
                    if (x.sceneMigration[scene] == old->pendingMidi && !x.scenes[scene].midi.empty())
                        x.pendingMidi = scene;
            for (std::size_t p = 0; p < x.catalog.size(); ++p)
                if (x.modulated[p].first != none) x.refresh(p);
            x.state.revision = s.revision == std::numeric_limits<std::uint64_t>::max()
                                   ? s.revision
                                   : s.revision + 1;
            x.state.sequence = s.sequence;
        }
        if (x.mode != RigLoadMode::restoreDaw && !x.adopt) {
            std::fill(x.state.hosts.begin(), x.state.hosts.end(), HostPod{});
            for (std::size_t h = 0; h < old->state.hosts.size(); ++h)
                if (old->state.hosts[h].occupied) {
                    x.state.hosts[h] = old->state.hosts[h];
                    auto &slot = x.state.hosts[h];
                    slot.parameter = none;
                    // Invalid mappings remain occupied identities. Resolving an
                    // address again must not revive automation after semantic loss.
                    if (slot.targetValid)
                        for (std::size_t p = 0; p < x.catalog.size(); ++p)
                            if (slot.address.matches(x.catalog[p].address)) {
                                auto oldIndex = old->parameter(x.catalog[p].address);
                                if (oldIndex != none &&
                                    semantic(x.catalog[p], old->catalog[oldIndex]))
                                    slot.parameter = p;
                                break;
                            }
                    slot.targetValid = slot.parameter != none;
                }
        }
    }
    if (old && x.transitionFrom == old && x.mode == RigLoadMode::replaceRig) {
        for (std::size_t p = 0; p < x.catalog.size(); ++p)
            x.target(p, x.configured(p), x.configuredSource(p));
        x.selectScene(x.state.scene);
    }
    x.transitionFrom = nullptr;
    x.state.generation = generation;
    if (x.state.revision == 0)
        x.state.revision = 1;
    for (std::size_t p = 0; p < x.catalog.size(); ++p) {
        const auto h = x.host(p);
        if (h != none) {
            x.target(p, *denormalizeParameter(x.catalog[p].definition, x.state.hosts[h].normalized),
                     ControlSource::host);
            auto b = x.activeBinding(p);
            if (b != none)
                x.state.bindings[b].state = TakeoverState::hostSuspended;
        } else {
            const auto b = x.activeBinding(p);
            const bool wasHostOwned =
                x.state.parameters[p].source == ControlSource::host ||
                (b != none && x.state.bindings[b].state == TakeoverState::hostSuspended);
            if (x.mode == RigLoadMode::sameRigEdit && x.adopt && wasHostOwned) {
                // A copied audio target cannot outlive the host ownership that
                // produced it. Re-enter the adopted map's lower-priority owner.
                x.target(p, x.configured(p), x.configuredSource(p));
                if (b != none)
                    x.engage(b, false);
            } else
                x.refresh(p);
        }
    }
    if (x.redirectReady && x.mode == RigLoadMode::sameRigEdit && x.state.scene != none)
        for (auto b : x.scenes[x.state.scene].bindings)
            if (x.bindingMigration[b] == none)
                x.engage(b, false);
    // Scene Revert: an edit of the rig keeps the Scene in force as it was entered; otherwise
    // the Scene is entered now.
    if (x.revertable(x.state.scene)) {
        const bool carried = transition && x.mode == RigLoadMode::sameRigEdit &&
                             old->revertable(old->state.scene) && x.sceneMigration[x.state.scene] == old->state.scene;
        if (carried) {
            const auto scene = x.state.scene;
            // A parameter whose module lost its Channels in this edit was given its Channel's value
            // as its Scene value (the one it played): that is how the Scene was entered.
            for (std::size_t p = 0; p < x.catalog.size(); ++p) {
                const auto o = x.parameterMigration[p];
                x.entryValues[p] = o != none && !(x.group[p] == none && old->group[o] != none)
                                       ? old->entryValues[o]
                                       : x.state.sceneValues[scene * x.catalog.size() + p];
            }
            for (std::size_t g = 0; g < x.groups.size(); ++g)
                x.entryChannels[g] = x.groupMigration[g] != none ? old->entryChannels[x.groupMigration[g]]
                                                                 : x.state.sceneChannels[scene * x.groups.size() + g];
        } else
            x.snapshotEntry();
    }
    std::fill(x.dirty.begin(), x.dirty.end(), 1);
}
bool PreparedControl::acceptsPreviousGeneration(const ControlCommand &c,
                                                std::uint64_t oldGeneration) const noexcept {
    const auto &x = *impl_;
    if (x.mode != RigLoadMode::sameRigEdit || !x.redirectReady ||
        oldGeneration != x.previousGeneration || !validateCommand(c))
        return false;
    switch (c.kind) {
    case ControlCommandKind::manual:
    case ControlCommandKind::bindHost: {
        const auto p = x.parameter(c.address);
        return p != none && x.parameterMigration[p] != none;
    }
    case ControlCommandKind::scene:
        return x.sceneMigration[Impl::named(x.scenes, c.id)] != none;
    case ControlCommandKind::physical:
    case ControlCommandKind::disconnect:
        return x.sourceCompatible[x.source(c.id)] != 0;
    case ControlCommandKind::stomp:
        return x.stompMigration[Impl::named(x.stomps, c.id)] != none;
    case ControlCommandKind::macro: {
        return x.macroCompatible[Impl::named(x.macros, c.id)] != 0;
    }
    case ControlCommandKind::hostValue:
    case ControlCommandKind::releaseHost:
        return !x.adopt;
    case ControlCommandKind::channel:
        return x.groupMigration[x.groupOf(c.id)] != none;
    }
    return false;
}

ControlCompileResult compileControl(const RigPreset &input,
                                    const std::vector<ParameterSpec> &catalog, ControlLimits limits,
                                    RigLoadMode mode, std::optional<ControlFrame> restore,
                                    bool adopt) {
    ControlCompileResult result;
    auto fail = [&](std::string message) {
        result.diagnostics.push_back({"control.invalid", {}, {}, std::move(message)});
    };
    if (limits.maxParameters > 512 || limits.maxScenes > 32 || limits.maxHostSlots > 256 ||
        limits.maxBindings > 512 || limits.maxSources > 512 || limits.maxMacros > 512 ||
        limits.maxStomps > 512) {
        fail("control limits exceed engineering bounds");
        return result;
    }
    if (static_cast<unsigned>(mode) > static_cast<unsigned>(RigLoadMode::restoreDaw) ||
        (mode == RigLoadMode::restoreDaw) != restore.has_value()) {
        fail("restoration frame is required only for restoreDaw");
        return result;
    }
    const auto &doc = restore ? restore->document : input.controls;
    if (input.schemaVersion != currentPresetSchema || !idValid(input.graph.rigId) ||
        catalog.size() > limits.maxParameters || doc.scenes.size() > limits.maxScenes ||
        doc.macros.size() > limits.maxMacros || doc.stomps.size() > limits.maxStomps ||
        doc.hostSlots.size() > limits.maxHostSlots || doc.baseValues.size() > catalog.size() ||
        input.graph.nodes.size() > 512 || input.graph.connections.size() > 4096 ||
        input.modules.size() > 512 || input.assets.size() > 512) {
        fail("invalid document identity, version, or capacity");
        return result;
    }
    // Account for all fixed POD copies, expanded metadata and immutable input.
    // Per-element allowance includes vector/string bookkeeping and migration.
    std::size_t metadata = 4096 + catalog.size() * 1024 +
                           doc.scenes.size() * catalog.size() * sizeof(SceneValuePod) * 4 +
                           limits.maxHostSlots * sizeof(HostPod) * 4 +
                           doc.macros.size() * (sizeof(MacroPod) * 4 + sizeof(std::size_t));
    auto string = [&](std::string_view s, bool required = true) {
        metadata += s.size() + 32;
        if ((required && !idValid(s)) || (!required && (s.size() > 255 || s.find('\0') != s.npos)))
            fail("invalid or oversized string");
    };
    string(input.graph.rigId);
    for (const auto &n : input.graph.nodes) {
        string(n.instanceId);
        string(n.typeId);
        metadata += sizeof(n);
    }
    for (const auto &c : input.graph.connections) {
        string(c.sourceId);
        string(c.sourcePort);
        string(c.destinationId);
        string(c.destinationPort);
        metadata += sizeof(c);
    }
    for (const auto &m : input.modules) {
        string(m.instanceId);
        string(m.typeId);
        string(m.qualityProfile);
        if (m.algorithmVersion != 1 || m.parameterSchemaVersion != 1 ||
            m.qualityProfile != "standard")
            fail("unsupported module semantic version or quality");
    }
    for (const auto &a : input.assets) {
        string(a.nodeId);
        metadata += a.path.size() + a.sha256.size() + 128;
        if (a.path.size() > 4096 || a.sha256.size() > 64 || a.role.size() > 8)
            fail("asset metadata exceeds bound");
    }
    auto x = std::make_unique<PreparedControl::Impl>();
    x->limits = limits;
    x->mode = mode;
    x->adopt = adopt;
    x->catalog = catalog;
    for (std::size_t p = 0; p < catalog.size(); ++p) {
        const auto &s = catalog[p];
        string(s.address.instanceId);
        string(s.address.parameterId);
        string(s.typeId);
        string(s.definition.id);
        string(s.definition.unit);
        if (s.algorithmVersion != 1 || s.definition.id != s.address.parameterId ||
            !definitionValid(s.definition) || !inRange(s.definition, s.initialValue))
            fail("invalid parameter descriptor or value");
        bool nodeFound = false;
        for (const auto &n : input.graph.nodes)
            if (n.instanceId == s.address.instanceId && n.typeId == s.typeId)
                nodeFound = true;
        if (!nodeFound)
            fail("parameter has no matching graph module");
        for (std::size_t q = 0; q < p; ++q)
            if (catalog[q].address == s.address)
                fail("duplicate parameter address");
    }
    auto address = [&](const ParameterAddress &a) {
        string(a.instanceId);
        string(a.parameterId);
    };
    auto values = [&](const std::vector<ParameterValue> &values, bool discrete) {
        if (values.size() > catalog.size()) {
            fail("too many parameter values");
            return;
        }
        for (std::size_t i = 0; i < values.size(); ++i) {
            const auto &v = values[i];
            address(v.address);
            auto p = x->parameter(v.address);
            if (p == none || !inRange(catalog[p].definition, v.value) ||
                (discrete &&
                 (!catalog[p].definition.discrete || v.address.parameterId != "bypass")))
                fail("unknown parameter, invalid value or non-bypass Stomp");
            for (std::size_t j = 0; j < i; ++j)
                if (values[j].address == v.address)
                    fail("duplicate parameter value");
        }
    };
    values(doc.baseValues, false);
    auto leaf = [&](const BindingTarget &target) -> Leaf {
        address(target.address);
        auto p = x->parameter(target.address);
        if (p == none || !std::isfinite(target.minimum) || !std::isfinite(target.maximum) ||
            !std::isfinite(target.curveExponent) || target.curveExponent <= 0 ||
            target.curveExponent > 64 ||
            (p != none && (!inRange(catalog[p].definition, target.minimum) ||
                           !inRange(catalog[p].definition, target.maximum))))
            fail("invalid binding range, curve or address");
        return {p, target.minimum, target.maximum, target.curveExponent, target.linear};
    };
    std::size_t macroLeaves = 0, expanded = 0, stompLeaves = 0, macroRoutes = 0;
    for (const auto &macro : doc.macros) {
        string(macro.id);
        if (PreparedControl::Impl::named(x->macros, macro.id) != none)
            fail("duplicate macro ID");
        macroLeaves += macro.targets.size();
        if (macroLeaves > limits.maxBindings) {
            fail("macro expansion exceeds bound");
            return result;
        }
        Macro m{macro.id, {}};
        for (const auto &t : macro.targets) {
            auto l = leaf(t);
            for (const auto &previous : m.leaves)
                if (previous.parameter == l.parameter)
                    fail("duplicate final macro target");
            m.leaves.push_back(l);
        }
        x->macros.push_back(std::move(m));
    }
    for (std::size_t i = 0; i < doc.scenes.size(); ++i) {
        const auto &scene = doc.scenes[i];
        string(scene.id);
        values(scene.values, false);
        if (PreparedControl::Impl::named(x->scenes, scene.id) != none)
            fail("duplicate Scene ID");
        if (scene.bindings.size() > limits.maxBindings) {
            fail("too many bindings");
            return result;
        }
        Scene compiled{scene.id, {}, {}, scene.midi};
        for (std::size_t bi = 0; bi < scene.bindings.size(); ++bi) {
            const auto &b = scene.bindings[bi];
            string(b.id);
            string(b.sourceId);
            string(b.macroId, false);
            for (std::size_t j = 0; j < bi; ++j)
                if (scene.bindings[j].id == b.id)
                    fail("duplicate binding ID in Scene");
            if (static_cast<unsigned>(b.takeover) > static_cast<unsigned>(TakeoverPolicy::hold))
                fail("invalid takeover policy");
            auto s = x->source(b.sourceId);
            if (s == none) {
                s = x->sourceIds.size();
                x->sourceIds.push_back(b.sourceId);
            }
            auto append = [&](const Leaf &l) {
                if (++expanded > limits.maxBindings)
                    return;
                for (auto existing : compiled.bindings)
                    if (x->bindings[existing].leaf.parameter == l.parameter)
                        fail("conflicting expanded continuous owners");
                compiled.bindings.push_back(x->bindings.size());
                x->bindings.push_back({b.id, i, s, l, b.takeover});
            };
            if (b.macroId.empty())
                append(leaf(b.target));
            else {
                // The unused direct target is still retained in preset/snapshot
                // metadata, so its optional strings must satisfy the same bound.
                string(b.target.address.instanceId, false);
                string(b.target.address.parameterId, false);
                auto m = PreparedControl::Impl::named(x->macros, b.macroId);
                if (m == none)
                    fail("unknown macro ID");
                else {
                    compiled.macroSources.emplace_back(s, m);
                    ++macroRoutes;
                    for (const auto &l : x->macros[m].leaves)
                        append(l);
                }
            }
        }
        x->scenes.push_back(std::move(compiled));
    }
    // The Control Map: each binding goes into every Scene, or into the hidden
    // one when there are none, so it is in force whatever the Scene.
    if (!doc.bindings.empty() && x->scenes.empty()) {
        x->hidden = 0;
        x->scenes.push_back({std::string{}, {}});
    }
    for (std::size_t bi = 0; bi < doc.bindings.size(); ++bi) {
        const auto &b = doc.bindings[bi];
        string(b.id);
        string(b.sourceId);
        for (std::size_t j = 0; j < bi; ++j)
            if (doc.bindings[j].id == b.id)
                fail("duplicate Control Map binding ID");
        if (static_cast<unsigned>(b.takeover) > static_cast<unsigned>(TakeoverPolicy::hold))
            fail("invalid takeover policy");
        auto s = x->source(b.sourceId);
        if (s == none) {
            s = x->sourceIds.size();
            x->sourceIds.push_back(b.sourceId);
        }
        // Its parameter, or with a macro (schema 7) each of the macro's (as a Scene's macro
        // binding: the control moves the macro).
        std::vector<Leaf> leaves;
        auto m = none;
        if (b.macroId.empty()) {
            const auto l = leaf(b.target);
            if (l.parameter != none) leaves.push_back(l);
        } else {
            string(b.target.address.instanceId, false);
            string(b.target.address.parameterId, false);
            m = PreparedControl::Impl::named(x->macros, b.macroId);
            if (m == none) fail("unknown macro ID");
            else
                for (const auto &l : x->macros[m].leaves)
                    if (l.parameter != none) leaves.push_back(l);
        }
        for (std::size_t i = 0; i < x->scenes.size(); ++i) {
            auto &scene = x->scenes[i];
            for (auto existing : scene.bindings)
                if (x->bindings[existing].id == b.id)
                    fail("duplicate binding ID in Scene");
            if (m != none) {
                scene.macroSources.emplace_back(s, m);
                ++macroRoutes;
            }
            const auto first = scene.bindings.size();
            for (const auto &l : leaves) {
                if (++expanded > limits.maxBindings)
                    break;
                for (std::size_t k = 0; k < scene.bindings.size(); ++k)
                    if (x->bindings[scene.bindings[k]].leaf.parameter == l.parameter)
                        fail(k < first ? "conflicting expanded continuous owners" : "duplicate final macro target");
                scene.bindings.push_back(x->bindings.size());
                x->bindings.push_back({b.id, i, s, l, b.takeover, true});
            }
        }
    }
    for (const auto &id : x->sourceIds)
        x->sourceKeys.push_back(midiCcKey(id));
    if (expanded > limits.maxBindings || x->sourceIds.size() > limits.maxSources)
        fail("expanded bindings or source capacity exceeded");
    if (!doc.defaultScene.empty() &&
        PreparedControl::Impl::named(x->scenes, doc.defaultScene) == none)
        fail("unknown default Scene");
    if (doc.scenes.empty() && !doc.defaultScene.empty())
        fail("default Scene without Scenes");
    for (const auto &stomp : doc.stomps) {
        string(stomp.id);
        values(stomp.onValues, true);
        if (PreparedControl::Impl::named(x->stomps, stomp.id) != none)
            fail("duplicate Stomp ID");
        stompLeaves += stomp.onValues.size();
        if (stompLeaves > limits.maxBindings) {
            fail("Stomp targets exceed bound");
            return result;
        }
        Stomp compiled{stomp.id, stomp.momentary, {}};
        for (const auto &action : stomp.onValues) {
            auto p = x->parameter(action.address);
            for (const auto &old : x->stomps)
                for (const auto &a : old.values)
                    if (a.first == p)
                        fail("conflicting temporary Stomp targets");
            for (const auto &binding : x->bindings)
                if (binding.leaf.parameter == p)
                    fail("Stomp and physical binding overlap cannot be restored exactly with "
                         "control state schema 1");
            compiled.values.emplace_back(p, action.value);
        }
        x->stomps.push_back(std::move(compiled));
    }
    // Modifiers (schema 7): each target a smoothed number (no choice, switch, button or curve,
    // and one its module ramps, so moving it every interval is click-free), moved by nothing
    // else: no other Modifier, binding, macro or Stomp.
    x->modulated.assign(catalog.size(), {none, none});
    std::size_t modifierLeaves = 0;
    for (const auto &m : doc.modifiers) {
        string(m.id);
        for (const auto &other : x->modifiers)
            if (other.definition.id == m.id) fail("duplicate Modifier ID");
        if (m.division > delayDivisionBeats.size()) fail("unknown Modifier tempo division");
        if (m.kind == ModifierKind::sequencer && m.steps.empty()) fail("a sequencer needs steps");
        PreparedControl::Impl::Modifier compiled{m, {}};
        compiled.definition.targets.clear();
        for (const auto &t : m.targets) {
            const auto l = leaf(t);
            if (l.parameter == none) continue;
            const auto &d = catalog[l.parameter].definition;
            if (d.discrete || d.unit == "button" || d.unit == "curve" || d.smoothingFrames == 0)
                fail("a Modifier target must be a number its module moves smoothly");
            if (x->modulated[l.parameter].first != none) fail("a parameter moved by two Modifiers");
            for (const auto &b : x->bindings)
                if (b.leaf.parameter == l.parameter) fail("a Modifier target is also bound to a control");
            for (const auto &macro : x->macros)
                for (const auto &other : macro.leaves)
                    if (other.parameter == l.parameter) fail("a Modifier target is also a macro target");
            for (const auto &stomp : x->stomps)
                for (const auto &a : stomp.values)
                    if (a.first == l.parameter) fail("a Modifier target is also a Stomp target");
            if (++modifierLeaves > limits.maxModifierTargets) {
                fail("too many Modifier targets");
                return result;
            }
            x->modulated[l.parameter] = {x->modifiers.size(), compiled.leaves.size()};
            compiled.leaves.push_back(l);
        }
        x->modifiers.push_back(std::move(compiled));
    }
    for (std::size_t i = 0; i < doc.hostSlots.size(); ++i) {
        const auto &h = doc.hostSlots[i];
        address(h.address);
        if (h.slot >= limits.maxHostSlots || !std::isfinite(h.normalizedValue) ||
            h.normalizedValue < 0 || h.normalizedValue > 1)
            fail("invalid Host Slot");
        // Invalid historical mappings retain slot identity but own no target.
        // A saved valid flag also needs a currently resolvable address, matching
        // the normalization used when initializing HostPod below.
        const bool ownsTarget = h.occupied && h.targetValid && x->parameter(h.address) != none;
        for (std::size_t j = 0; j < i; ++j)
            if (doc.hostSlots[j].slot == h.slot ||
                (ownsTarget && doc.hostSlots[j].occupied && doc.hostSlots[j].targetValid &&
                 h.address == doc.hostSlots[j].address))
                fail("duplicate Host Slot or occupied target");
    }
    metadata += (expanded + macroLeaves + stompLeaves) * 1024 + x->sourceIds.size() * 512 +
                macroRoutes * 64;
    if (metadata > limits.maxMetadataBytes)
        fail("aggregate control metadata budget exceeded");
    if (!result.diagnostics.empty())
        return result;
    x->preset = input;
    x->preset.controls = doc;
    auto &state = x->state;
    state.parameters.resize(catalog.size());
    state.sceneValues.resize(x->scenes.size() * catalog.size());
    state.bindings.resize(x->bindings.size());
    state.sources.resize(x->sourceIds.size());
    state.macros.resize(x->macros.size());
    state.hosts.resize(limits.maxHostSlots);
    state.stomps.resize(x->stomps.size());
    state.modifiers.resize(x->modifiers.size());
    // Channels and Scene Ignore. A set for a module the rig no longer has, and values of
    // parameters it no longer has, are left out (and so dropped from the next snapshot).
    x->group.assign(catalog.size(), none);
    x->ignored.assign(catalog.size(), 0);
    for (const auto &set : doc.channels) {
        bool has = false;
        for (std::size_t p = 0; p < catalog.size(); ++p) has |= catalog[p].address.instanceId == set.instanceId;
        if (!has) continue;
        const auto g = x->groups.size();
        x->groups.push_back({set.instanceId, set.values.size(), false});
        for (std::size_t p = 0; p < catalog.size(); ++p) {
            const auto &spec = catalog[p];
            const auto &unit = spec.definition.unit;
            if (spec.address.instanceId == set.instanceId && spec.address.parameterId != "bypass" && unit != "button" &&
                unit != "curve")
                x->group[p] = g;
        }
    }
    for (const auto &instance : doc.sceneIgnore) {
        for (std::size_t p = 0; p < catalog.size(); ++p)
            if (catalog[p].address.instanceId == instance) x->ignored[p] = 1;
        if (const auto g = x->groupOf(instance); g != none) x->groups[g].ignored = true;
    }
    state.channelValues.resize(maxModuleChannels * catalog.size());
    state.sceneChannels.resize(x->scenes.size() * x->groups.size());
    state.channel.assign(x->groups.size(), 0);
    state.baseChannel.assign(x->groups.size(), 0);
    x->revert = doc.sceneRevert;
    x->entryValues.resize(catalog.size());
    x->entryChannels.resize(x->groups.size());
    for (const auto &set : doc.channels) {
        const auto g = x->groupOf(set.instanceId);
        if (g == none) continue;
        state.baseChannel[g] = static_cast<unsigned char>(set.channel);
        for (std::size_t c = 0; c < set.values.size(); ++c)
            for (const auto &v : set.values[c]) {
                const auto p = x->parameter(v.address);
                if (p == none || x->group[p] != g) continue;
                if (!inRange(catalog[p].definition, v.value)) {
                    fail("Channel value out of range");
                    continue;
                }
                state.channelValues[c * catalog.size() + p] = {v.value, true};
            }
    }
    for (std::size_t sc = 0; sc < doc.scenes.size(); ++sc)
        for (const auto &choice : doc.scenes[sc].channels) {
            const auto g = x->groupOf(choice.instanceId);
            if (g == none) continue;
            if (choice.channel >= x->groups[g].count) fail("Scene Channel choice past the module's Channels");
            else state.sceneChannels[sc * x->groups.size() + g] = {static_cast<float>(choice.channel), true};
        }
    x->dirty.resize(catalog.size());
    for (std::size_t p = 0; p < catalog.size(); ++p)
        state.parameters[p] = {catalog[p].initialValue, catalog[p].initialValue,
                               catalog[p].initialValue, ControlSource::base};
    for (const auto &v : doc.baseValues)
        state.parameters[x->parameter(v.address)].base = v.value;
    for (auto &p : state.parameters)
        p.target = p.effective = p.base;
    for (std::size_t s = 0; s < doc.scenes.size(); ++s)
        for (const auto &v : doc.scenes[s].values)
            state.sceneValues[s * catalog.size() + x->parameter(v.address)] = {v.value, true};
    for (const auto &h : doc.hostSlots)
        if (h.occupied) {
            auto &v = state.hosts[h.slot];
            v.address.set(h.address);
            v.normalized = h.normalizedValue;
            v.parameter = h.targetValid ? x->parameter(h.address) : none;
            v.occupied = true;
            v.targetValid = v.parameter != none;
        }
    // A Scene's pickup binding must be reachable from the value its parameter has there: the
    // Scene's own, or with Channels every Channel's (a Channel can be selected at any time;
    // one without a value plays the base value), else the base value.
    for (const auto &b : x->bindings)
        if (b.policy == TakeoverPolicy::pickup && !b.map) {
            const auto p = b.leaf.parameter;
            const auto base = state.parameters[p].base;
            bool ok = true;
            if (const auto g = x->group[p]; g != none) {
                for (std::size_t c = 0; c < x->groups[g].count; ++c) {
                    const auto &v = state.channelValues[c * catalog.size() + p];
                    ok = ok && reachable(b.leaf, v.present ? v.value : base);
                }
            } else {
                const auto &sv = state.sceneValues[b.scene * catalog.size() + p];
                ok = reachable(b.leaf, sv.present && !x->ignored[p] ? sv.value : base);
            }
            if (!ok)
                fail("pickup target is unreachable in Scene " + x->scenes[b.scene].id);
        }
    if (!result.diagnostics.empty())
        return result;
    x->selectScene(doc.defaultScene.empty()
                       ? x->hidden
                       : PreparedControl::Impl::named(x->scenes, doc.defaultScene));
    if (restore) {
        const auto &f = *restore;
        const auto &saved = f.state;
        auto selected =
            saved.sceneId.empty() ? x->hidden : PreparedControl::Impl::named(x->scenes, saved.sceneId);
        if ((!saved.sceneId.empty() && selected == none) ||
            // A state saved before a module gained a parameter has fewer
            // entries; those parameters keep the document's value. Unknown
            // or repeated entries are still rejected below.
            saved.parameters.size() > catalog.size() ||
            saved.sources.size() > x->sourceIds.size() || saved.stomps.size() > x->stomps.size() ||
            saved.bindings.size() > x->bindings.size() || saved.macros.size() > x->macros.size()) {
            fail("restoration state identities/counts do not match control document");
            return result;
        }
        x->selectScene(selected);
        state.revision = f.controlRevision;
        state.sequence = f.lastSequence;
        std::vector<bool> seen(catalog.size());
        for (const auto &p : saved.parameters) {
            auto index = x->parameter(p.address);
            if (index == none || seen[index] || !inRange(catalog[index].definition, p.baseValue) ||
                !inRange(catalog[index].definition, p.effectiveValue) ||
                (p.sceneValue && !inRange(catalog[index].definition, *p.sceneValue)) ||
                static_cast<unsigned>(p.source) > static_cast<unsigned>(ControlSource::stomp)) {
                fail("invalid restored parameter target");
                continue;
            }
            seen[index] = true;
            auto &v = state.parameters[index];
            v.base = p.baseValue;
            auto *sv = x->sceneValue(index);
            if (sv) {
                *sv = {p.sceneValue.value_or(0), p.sceneValue.has_value()};
            } else if (p.sceneValue)
                fail("restored Scene value without selected Scene");
            v.target = p.source == ControlSource::stomp ? x->configured(index) : p.effectiveValue;
            v.effective = p.effectiveValue;
            v.source = p.source == ControlSource::stomp ? x->configuredSource(index) : p.source;
        }
        std::vector<bool> sourceSeen(x->sourceIds.size()), stompSeen(x->stomps.size()),
            bindingSeen(x->bindings.size()), macroSeen(x->macros.size());
        for (const auto &s : saved.sources) {
            auto i = x->source(s.id);
            if (i == none || sourceSeen[i] || !std::isfinite(s.position) || s.position < 0 ||
                s.position > 1) {
                fail("invalid restored source");
                continue;
            }
            sourceSeen[i] = true;
            state.sources[i] = {s.position, false};
        }
        for (const auto &m : saved.macros) {
            auto i = PreparedControl::Impl::named(x->macros, m.id);
            if (i == none || macroSeen[i] || !std::isfinite(m.position) || m.position < 0 ||
                m.position > 1) {
                fail("invalid restored macro position");
                continue;
            }
            macroSeen[i] = true;
            state.macros[i] = {m.position, m.hasValue};
        }
        for (const auto &s : saved.stomps) {
            auto i = PreparedControl::Impl::named(x->stomps, s.id);
            if (i == none || stompSeen[i]) {
                fail("invalid restored Stomp");
                continue;
            }
            stompSeen[i] = true;
            state.stomps[i] = s.active;
        }
        for (const auto &b : saved.bindings) {
            std::size_t index = none;
            if (selected != none)
                for (auto i : x->scenes[selected].bindings)
                    if (x->bindings[i].id == b.bindingId &&
                        catalog[x->bindings[i].leaf.parameter].address == b.address)
                        index = i;
            if (index == none || bindingSeen[index] || !std::isfinite(b.anchor) ||
                !std::isfinite(b.lastPosition) || b.lastPosition < 0 || b.lastPosition > 1 ||
                static_cast<unsigned>(b.state) >
                    static_cast<unsigned>(TakeoverState::hostSuspended)) {
                fail("invalid restored binding");
                continue;
            }
            bindingSeen[index] = true;
            auto &v = state.bindings[index];
            const auto p = x->bindings[index].leaf.parameter;
            v.anchor = state.parameters[p].target;
            v.lastPosition = b.lastPosition;
            v.released = b.state == TakeoverState::inactive;
            v.owns = b.state == TakeoverState::acquired ||
                     (b.state == TakeoverState::offline &&
                      state.parameters[p].source == ControlSource::physical);
            v.state = x->host(p) != none
                          ? TakeoverState::hostSuspended
                          : (v.released ? TakeoverState::inactive : TakeoverState::offline);
        }
        if (!result.diagnostics.empty())
            return result;
        for (std::size_t p = 0; p < catalog.size(); ++p)
            x->refresh(p);
    }
    x->initializeBuffers();
    result.control = std::make_unique<PreparedControl>(std::move(x));
    return result;
}
} // namespace bessel

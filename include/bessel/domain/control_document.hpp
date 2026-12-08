#pragma once

#include "bessel/domain/rig_document.hpp"
#include "bessel/domain/parameter.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace bessel {
struct ParameterValue {
    ParameterAddress address;
    float value{};
    friend bool operator==(const ParameterValue &, const ParameterValue &) = default;
};
enum class TakeoverPolicy { immediate, pickup, hold };
enum class ControlSource { base, scene, physical, host, stomp };
enum class TakeoverState { inactive, waiting, acquired, offline, hostSuspended };
struct BindingTarget {
    ParameterAddress address;
    float minimum{}, maximum{1}, curveExponent{1};
    // Drive a logarithmic parameter linearly between the ends (schema 5): a
    // binding made while its parameter was linear keeps its sweep.
    bool linear{};
    friend bool operator==(const BindingTarget &, const BindingTarget &) = default;
};
struct MacroDefinition {
    std::string id;
    std::vector<BindingTarget> targets;
    friend bool operator==(const MacroDefinition &, const MacroDefinition &) = default;
};
struct ControlBinding {
    std::string id, sourceId;
    BindingTarget target;
    std::string macroId; // Nonempty expands the macro instead of target.
    TakeoverPolicy takeover{TakeoverPolicy::pickup};
    friend bool operator==(const ControlBinding &, const ControlBinding &) = default;
};
// The Channel a Scene selects for a module that has Channels (schema 7; 0 = A).
struct ChannelChoice {
    std::string instanceId;
    std::uint32_t channel{};
    friend bool operator==(const ChannelChoice &, const ChannelChoice &) = default;
};
// A MIDI message a Scene sends when it is entered (Scene MIDI, 33; schema 7): a Program Change
// (number 0-127, counted from 0) or a Control Change (controller `number`, `value`), on
// channel 1-16. A Scene's messages go out in their order.
enum class SceneMidiKind { programChange, controlChange };
inline constexpr std::size_t maxSceneMidiMessages = 16;
struct SceneMidiMessage {
    SceneMidiKind kind{SceneMidiKind::programChange};
    std::uint32_t channel{1}, number{}, value{};
    friend bool operator==(const SceneMidiMessage &, const SceneMidiMessage &) = default;
};
struct SceneDefinition {
    std::string id;
    std::vector<ParameterValue> values;
    std::vector<ControlBinding> bindings;
    std::vector<ChannelChoice> channels; // Schema 7.
    std::vector<SceneMidiMessage> midi;  // Schema 7.
    friend bool operator==(const SceneDefinition &, const SceneDefinition &) = default;
};
// A module's Channels (schema 7): recallable sets of its parameter values, A to D. A
// parameter of the module with no value in the current Scene takes the selected Channel's
// value (then its base value). Scenes select a Channel; channel is the one selected with
// Scenes off. Only parameter values: a Channel never changes the module's type or assets.
inline constexpr std::uint32_t maxModuleChannels = 4;
struct ChannelSet {
    std::string instanceId;
    std::uint32_t channel{};
    std::vector<std::vector<ParameterValue>> values; // One list per Channel (2 to 4).
    friend bool operator==(const ChannelSet &, const ChannelSet &) = default;
};
// A Modifier (schema 7): an internal control source that moves parameters. An LFO (shape,
// rate or tempo division, start phase), an envelope follower of the rig's input (attack,
// release, sensitivity) or a step sequencer (steps 0-1 at the rate or division). Its output
// (0-1, smoothed by damping) is mapped onto each target as a binding's position is.
enum class ModifierKind { lfo, envelope, sequencer };
struct ModifierDefinition {
    std::string id;
    ModifierKind kind{ModifierKind::lfo};
    std::uint32_t shape{};       // LFO: sine, triangle, square, saw up, sample and hold.
    float rateHz{1};             // LFO cycles or sequencer steps per second (division 0).
    std::uint32_t division{};    // 0: rateHz; else a tempo division (1-based, as delays).
    float phaseDegrees{};        // LFO start phase.
    float attackMs{10}, releaseMs{100}, sensitivityDb{}; // Envelope.
    std::vector<float> steps;    // Sequencer step values (1-16).
    float dampingMs{};           // Smoothing of the output.
    std::vector<BindingTarget> targets;
    friend bool operator==(const ModifierDefinition &, const ModifierDefinition &) = default;
};
struct HostSlot {
    std::uint32_t slot{};
    ParameterAddress address;
    float normalizedValue{};
    bool occupied{true};
    bool targetValid{true}; // Sticky invalid mapping; explicit release/rebind restores validity.
    friend bool operator==(const HostSlot &, const HostSlot &) = default;
};
struct StompDefinition {
    std::string id;
    std::vector<ParameterValue> onValues; // Temporary discrete bypass actions.
    bool momentary{};
    friend bool operator==(const StompDefinition &, const StompDefinition &) = default;
};
// A control of the Performance page (schema 8): a parameter under a name a player knows, moved
// only between minimum and maximum (inside the parameter's range) there. A view, not an owner:
// the parameter keeps its stored values and whatever else controls it.
inline constexpr std::size_t maxPerformanceControls = 12, maxPerformanceLabel = 32;
struct PerformanceControl {
    ParameterAddress address;
    std::string label;
    float minimum{}, maximum{1};
    friend bool operator==(const PerformanceControl &, const PerformanceControl &) = default;
};
struct ControlDocument {
    std::vector<ParameterValue> baseValues;
    std::vector<SceneDefinition> scenes;
    std::string defaultScene;
    std::vector<MacroDefinition> macros;
    std::vector<HostSlot> hostSlots;
    std::vector<StompDefinition> stomps;
    // The Control Map: bindings in force whatever the Scene, and with Scenes
    // off (schema 4). Each targets one parameter directly, or (schema 7) a macro whose
    // targets it moves; a parameter a Scene's own binding owns cannot be in it too.
    std::vector<ControlBinding> bindings;
    // Schema 7: module Channels; modules that Scenes leave alone (Scene Ignore: their values
    // are the base values in every Scene); Scene Revert: leaving a Scene drops the edits made
    // in it (its values and Channel choices), so coming back recalls it as it was entered; off
    // (the default, as Scenes always behaved), the edits stay; Modifiers.
    std::vector<ChannelSet> channels;
    std::vector<std::string> sceneIgnore;
    bool sceneRevert{};
    std::vector<ModifierDefinition> modifiers;
    // Scene MIDI: whether selecting the Scene already in force sends its messages again.
    bool sceneMidiResend{};
    std::vector<PerformanceControl> performance; // Schema 8.
    friend bool operator==(const ControlDocument &, const ControlDocument &) = default;
};
// Where a parameter's stored value lives in a document, in a Scene (sceneId; empty: Scenes
// off) and for a parameter of a module type that unit says: its module's base value if the
// module is Scene Ignore; the selected Channel's if the module has Channels (bypass, buttons and
// curves aside); else the Scene's own value if it has one; else the base value. The control
// runtime resolves values the same way. storedValue gives the value (none: no value stored, the
// default applies); storeValue writes there (a Channel or base value it adds if missing).
std::optional<float> storedValue(const ControlDocument &, std::string_view sceneId, const ParameterAddress &,
                                 std::string_view unit);
void storeValue(ControlDocument &, std::string_view sceneId, const ParameterAddress &, std::string_view unit, float value);
// The value a binding target gives its parameter at a control position 0-1, as the control
// runtime maps it (curve, log scale, rounding of choices).
float bindingValue(const BindingTarget &, float position, const ParameterDefinition &) noexcept;
// Whether a module's parameter is taken from its Channel (not bypass, a button or a curve).
bool channelParameter(std::string_view parameterId, std::string_view unit) noexcept;
// The Channel a module has in a Scene (empty: Scenes off), or none without Channels.
std::optional<std::uint32_t> selectedChannel(const ControlDocument &, std::string_view sceneId, std::string_view instanceId);
// Physical source IDs of MIDI Control Change messages in a Control Map:
// "midi:*:<channel 1-16>:cc:<controller 0-127>" ("*": any input port; a port
// name may take its place later). midiCcKey gives the number the audio thread
// uses for one (channel and controller), or 0 when the ID is not one.
std::string midiCcSourceId(std::uint32_t channel, std::uint32_t controller);
std::uint32_t midiCcKey(std::string_view sourceId) noexcept;
constexpr std::uint32_t midiCcKey(std::uint32_t channel, std::uint32_t controller) noexcept {
    return channel >= 1 && channel <= 16 && controller <= 127 ? (channel - 1) * 128 + controller + 1 : 0;
}
struct ModuleIdentity {
    std::string instanceId, typeId;
    std::uint32_t algorithmVersion{1}, parameterSchemaVersion{1};
    std::string qualityProfile{"standard"};
    friend bool operator==(const ModuleIdentity &, const ModuleIdentity &) = default;
};
struct AssetReference {
    std::string nodeId, path, sha256;
    // Which of the node's files (schema 6): empty for its main one (a Cab's microphone A, the
    // NAM model, the IR Player's file); "b" for a Cab's microphone B. Older states have none.
    std::string role;
    friend bool operator==(const AssetReference &, const AssetReference &) = default;
};
// Saved presets and DAW states carry the preset schema they were written with. Decoding an
// older one converts its parameter values (src/persistence/parameter_migration.cpp); every
// other part of the code sees only the current schema. Bump this and add a migration step when
// a module's parameter meaning, range or default changes. Schema 4 adds
// ControlDocument::bindings (the Control Map); older states have none. Schema 5 turns the
// 3-band EQ (eq.three_band) into a Parametric EQ (eq.parametric) that sounds the same. Schema 6
// adds AssetReference::role (a Cab's second microphone); older assets are the main ones.
// Schema 7 adds module Channels, Scene Ignore, Scene Revert and Modifiers; older states have
// none (Revert off: edits stay, as Scenes behaved). Schema 7 also adds macro Control Map entries
// and Scene MIDI. Schema 10 gives the catalogue amp heads their own controls (amp_topologies.hpp):
// each model's panel, a GEQ page on some, an Expert page on all; older values are carried over
// where the model has the control, dropped where it has not.
inline constexpr std::uint32_t currentPresetSchema = 10;
inline constexpr std::string_view assetRoleMicB = "b";
struct RigPreset {
    std::uint32_t schemaVersion{currentPresetSchema};
    RigDocument graph;
    std::vector<ModuleIdentity> modules;
    ControlDocument controls;
    std::vector<AssetReference> assets;
};
struct ParameterReadback {
    ParameterAddress address;
    float baseValue{}, effectiveValue{};
    std::optional<float> sceneValue;
    ControlSource source{ControlSource::base};
};
struct BindingReadback {
    std::string bindingId;
    ParameterAddress address;
    TakeoverState state{TakeoverState::inactive};
    float anchor{}, lastPosition{};
};
struct SourceReadback {
    std::string id;
    float position{};
    bool connected{};
};
struct StompReadback {
    std::string id;
    bool active{};
};
struct MacroReadback {
    std::string id;
    float position{};
    bool hasValue{};
};
struct ControlState {
    std::string sceneId;
    std::vector<ParameterReadback> parameters;
    std::vector<BindingReadback> bindings;
    std::vector<SourceReadback> sources;
    std::vector<StompReadback> stomps;
    std::vector<MacroReadback> macros;
};
struct ControlFrame {
    std::uint64_t generation{}, controlRevision{}, lastSequence{};
    ControlDocument document;
    ControlState state;
};
struct DawState {
    std::uint32_t schemaVersion{1};
    RigPreset committed;
    ControlFrame applied;
    std::optional<RigPreset> recoveryDraft;
};
enum class RigLoadMode { replaceRig, sameRigEdit, restoreDaw };
enum class ControlCommandKind {
    manual,
    scene,
    physical,
    disconnect,
    hostValue,
    bindHost,
    releaseHost,
    macro,
    stomp,
    channel // Select Channel value (0 = A) of module id, in the current Scene (or with Scenes off).
};
struct ControlCommand {
    std::uint64_t generation{}, sequence{};
    ControlCommandKind kind{ControlCommandKind::manual};
    ParameterAddress address;
    std::string id; // Scene, physical source, macro or Stomp ID.
    std::uint32_t hostSlot{};
    float value{};
    bool explicitRelease{}; // Explicitly suspend physical ownership for a manual edit.
};
enum class ControlOutcome { accepted, applied, rejected, busy, stopped, invalidTicket };
struct ControlTicket {
    std::uint32_t slot{UINT32_MAX};
    std::uint64_t serial{};
    friend bool operator==(const ControlTicket &, const ControlTicket &) = default;
};
struct ControlReceipt {
    ControlTicket ticket;
    ControlOutcome outcome{ControlOutcome::rejected};
    std::uint64_t sequence{}, generation{}, controlRevision{};
};
struct ControlPostResult {
    ControlOutcome outcome{ControlOutcome::rejected};
    ControlTicket ticket;
};
} // namespace bessel

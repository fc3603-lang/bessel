#pragma once
#include "bessel/application/rig_service.hpp"
#include "bessel/application/graph_edit.hpp"
#include "bessel/application/preset_bank.hpp"
#include "bessel/application/serial_asset_order.hpp"
#include "bessel/engine/audition.hpp"
#include "PerformanceSet.hpp"
#include "PresetTags.hpp"
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <thread>
#include <atomic>
#include <memory>

namespace bessel::desktop {
struct MeterFrame {
    float inputPeak{}, inputRms{}, outputPeak{}, outputRms{};
    // Peak of each IN / OUT pair's bus this block (index = interface pair; 0 where the host
    // carries no such bus).
    std::array<float, 4> inputPairPeaks{}, outputPairPeaks{};
    std::uint64_t sequence{};
};
// Processor-issued opaque capture; callers can retain/pass the immutable handle
// but cannot construct, copy or edit its payload or provenance.
class EditorPresetSaveSnapshot;
using EditorPresetSaveSnapshotPtr = std::shared_ptr<const EditorPresetSaveSnapshot>;
struct NativeEditToken {
    std::uint64_t owner{}, epoch{}, editEpoch{}, generation{}, requestId{};
    bool operator==(const NativeEditToken &) const = default;
};
// One placeable module of the current rig, in signal order. slot is its grid
// cell (4 rows x 12 columns; gridRow / gridColumn in graph_edit.hpp give the
// row and column) or -1 when it does not fit; presentation only.
// A module parameter in physical units. value is the applied base value when
// prepared, otherwise the configured one. Edits go through
// requestEditorParameter; they do not occupy Host Slots.
struct EditorParameter {
    std::string id, unit;
    float minimum{}, maximum{1}, defaultValue{}, value{};
    bool discrete{};
    bool logarithmic{}; // Its knob, host slot and MIDI map move on a log scale.
    std::int32_t hostSlot{-1}; // Zero-based host automation slot, -1 when not automated.
    // Its Control Map entry: MIDI CC channel 1-16 and controller 0-127, or -1.
    std::int32_t midiChannel{-1}, midiController{-1};
    TakeoverPolicy midiTakeover{TakeoverPolicy::pickup}; // How that map takes the parameter over.
    bool midiOwns{}; // The CC is moving it now: value is the one it sounds at.
    // Names of the values minimum, minimum + 1, ... when the parameter is a
    // choice; empty for numbers and switches.
    std::vector<std::string> choices;
    // The map's range: the values at the control's two ends (reversed when minimum > maximum)
    // and its curve (the position raised to it before mapping; 1 is straight).
    float midiMinimum{}, midiMaximum{1}, midiCurve{1};
    bool smoothed{}; // Its module ramps it: a Modifier can move it.
    bool operator==(const EditorParameter &) const = default;
};
// A macro: one control (its knob, a MIDI CC) moving several parameters at once, each
// between its own two ends with its own curve (BindingTarget: the value at 0 and at 1).
struct EditorMacro {
    std::string id;
    std::vector<BindingTarget> targets;
    float position{};
    bool hasPosition{}; // Moved since the rig was loaded (running only).
    // Its Control Map entry: MIDI CC channel 1-16 and controller 0-127, or -1.
    std::int32_t midiChannel{-1}, midiController{-1};
    TakeoverPolicy midiTakeover{TakeoverPolicy::pickup};
    bool operator==(const EditorMacro &) const = default;
};
struct ToneMatchReading {
    double referenceSeconds{}, localSeconds{};
    bool capturingReference{}, capturingLocal{};
};
struct LooperReading {
    int state{}; // Empty, Recording, Playing, Overdub, Stopped.
    std::uint32_t length{}, position{};
    bool undoable{};
};
struct EditorNode {
    std::string instanceId, typeId, assetPath;
    std::int32_t slot{-1};
    // Empty for the host-mapped Utility Gain "g"; file modules expose "bypass".
    std::vector<EditorParameter> parameters;
    std::string assetPathB; // A Cab's microphone B file, if it has one.
    // Channels (0: none, else 2-4), the one selected in the shown Scene (-1: none), and whether
    // Scenes leave the module alone (Scene Ignore).
    std::uint32_t channels{};
    std::int32_t channel{-1};
    bool sceneIgnore{};
    bool operator==(const EditorNode &) const = default;
};
// A module type the editor can add. file is empty, or the file kind the
// module needs ("nam" / "wav").
struct EditorModuleType {
    std::string typeId, title, category, file;
};
// A graph edit addressed by stable instance IDs, never by screen position. The grid is four
// tracks (graph_edit.hpp, "Tracks"); every edit keeps them whole.
// input / output: pair >= 0 an interface pair; these for the rest.
inline constexpr std::int32_t trackOff = -1, trackNeighbour = -2, trackMerge = -3;
struct EditorGraphEdit {
    enum class Kind {
        swap,     // Exchange the places of first and second (cells and places in the signal).
        place,    // Move first to the empty cell slot (same or another track).
        remove,   // Remove first; its track closes behind it.
        insert,   // Add a typeId module in the empty cell slot (-1: the next empty cell after first on its
                  // track; after the input level "g", on the track IN 1 feeds from its first cell).
        replace,  // Put a typeId module in first's place.
        input,    // Track row's input: an interface pair, trackOff, or trackNeighbour (the track above).
        output,   // Track row's end: an interface pair, trackOff, trackNeighbour (on into the track
                  // below) or trackMerge (back into its Split's Merge).
        split,    // A Split in gap `gap` of track row, to the track below, with its Merge.
        junction, // Move Split / Merge first to gap `gap` of its track.
        unsplit,  // Remove Split / Merge first with its partner; the track below's modules move
                  // into the track above (keep) or are removed (!keep). Never implicit.
        aux,      // Feed aux input firstPort of first from second (an input endpoint or a module,
                  // its output secondPort); second empty disconnects it.
        convert   // Save an older rig's routing as the tracks it is shown on (same sound).
    } kind{Kind::swap};
    std::string first, second;
    std::int32_t slot{-1};
    // insert / replace: an editorModuleTypes() typeId; types that need a file ("amp", "cab") also
    // need assetPath.
    std::string typeId, assetPath;
    std::int32_t pair{-1};          // input / output.
    std::int32_t row{-1}, gap{-1};  // input / output / split: the track; split / junction: the gap.
    bool keep{true};                // unsplit.
    std::string firstPort, secondPort; // aux.
};
// A Split or Merge of the current rig, in gap `gap` of track `row` (graph_edit "Tracks"); partner
// is its Merge (Split), empty for a Split whose track below has its own OUT.
struct EditorJunction {
    std::string instanceId;
    bool split{};
    std::int32_t row{-1}, gap{-1};
    std::string partner;
    // False for one an older rig is only shown with (laid out on tracks, not saved yet): its
    // settings change once its routing is converted (Kind::convert or any routing edit).
    bool stored{true};
    // A Split's mode, balance and crossover; a Merge's levels, pans and B polarity.
    std::vector<EditorParameter> parameters;
    bool operator==(const EditorJunction &) const = default;
};
// What the tuner hears on the main input: the note nearest the detected pitch
// and how far the pitch is from it.
struct TunerReading {
    double hz{}, cents{};
    std::string note; // "E", "F#", ...
    int octave{};
};
inline constexpr std::size_t editorSceneCount = 4;
// Module parameters a rig may have in all (every module of the 32 grid cells
// with room to spare, for modules with many more parameters later). Storage
// for them is allocated when the engine is made, in prepareToPlay.
inline constexpr std::size_t editorParameterCapacity = 512;
// The two level trims: gain modules of the rig that take no grid cell. The
// input one is driven by Host Slot 001; the output one is an ordinary module
// parameter ("gain", linear) and so belongs to Scenes.
inline constexpr const char *inputLevelId = "g", *outputLevelId = "level";
// The level trim of interface pair `pair` (IN / OUT pair + 1): the two above
// for the main pair, else "level_in2".."level_in4" / "level_out2".."level_out4"
// (an ordinary gain parameter, as for the output level).
std::string interfaceLevelId(bool input, std::int32_t pair);
// Whether an interface pair carries audio: interfaceAvailable(input, pair,
// layout) in host_contract.hpp. The plug-in passes the main IN / OUT and IN2
// (the side-chain); the others are kept and drawn but carry no audio there.
// The Standalone processor has them all.
// One IN or OUT marker beside a grid row.
struct EditorInterface {
    std::string endpointId; // Empty while the rig has no endpoint for this pair.
    std::string levelId;    // Its level trim, when present.
    std::vector<std::string> members; // Endpoint, adaptor and trim: drawn at the marker.
    // An input endpoint's own parameters (01: "channel", "threshold"); the
    // endpoint is not among EditorState::nodes, so the marker carries them.
    std::vector<EditorParameter> parameters;
    bool available{};
};
struct EditorState {
    // Scenes: off until one is first selected; scene is the one in force.
    bool scenesEnabled{};
    std::int32_t scene{0};
    // Modules and audio connections of the applied (or configured) rig.
    std::vector<EditorNode> nodes;
    std::vector<Connection> connections;
    std::vector<EditorJunction> junctions;
    // The four tracks: each one's input and end (graph_edit Track; modules by their cells), and
    // the aux inputs. routingLocked: why the rig's routing cannot be edited (an older free-cable
    // rig that does not fit on tracks; it plays as it is), else empty.
    struct Track {
        TrackSource source{TrackSource::none};
        std::int32_t inputPair{-1};
        TrackSink sink{TrackSink::none};
        std::int32_t outputPair{-1};
        bool operator==(const Track &) const = default;
    };
    std::array<Track, gridRows> tracks;
    std::vector<AuxInput> aux;
    std::string routingLocked;
    std::string inputId, outputId; // Main interface endpoints, drawn beside the grid.
    // IN 1-4 and OUT 1-4, one per grid row (index = interface pair).
    std::array<EditorInterface, 4> inputs, outputs;
    // The grid row each pair's IN / OUT is drawn beside (RigDocument::inputRows / outputRows).
    std::array<std::uint8_t, 4> inputRows{0, 1, 2, 3}, outputRows{0, 1, 2, 3};
    // Present only while the shown rig is editable and nothing is pending.
    std::optional<NativeEditToken> editToken;
    std::vector<EditorMacro> macros;
    // Modifiers (LFO, envelope follower, sequencer), each with its targets.
    std::vector<ModifierDefinition> modifiers;
    // Scene MIDI: each Scene's messages (empty with Scenes off) and whether selecting the Scene
    // in force sends them again.
    std::vector<std::vector<SceneMidiMessage>> sceneMidi;
    bool sceneMidiResend{};
    bool sceneRevert{}; // Leaving a Scene drops the edits made in it.
    std::vector<PerformanceControl> performanceControls; // The Performance page, in order.
    // The processor was busy at the moment of reading: the last full reading
    // with editing withheld (no tokens, pending), not a change of the rig.
    bool contended{};
    SerialAssetOrder assetOrder{SerialAssetOrder::ampThenCab};
    std::optional<NativeEditToken> swapToken; // editToken while both amp and cab exist.
    bool prepared{}, supportedGain{}, pending{};
    bool canUndo{}, canRedo{}; // History is available for the shown, editable rig.
    bool assetEditingAvailable{}, assetLoading{}, namAvailable{}, editorBusy{};
    float requestedGain{1};
    std::optional<float> appliedGain;
    std::string rigName, error;
    std::string ampPath, cabPath, requestedAmpPath, requestedCabPath;
    std::string bankRoot, activePresetName, presetStatus;
    std::shared_ptr<const PresetBankSnapshot> bank;
    // Each position's tags (PresetTags.hpp; none without a library or when its file cannot be
    // read: presetTagsError says why).
    std::shared_ptr<const PresetTagSet> presetTags;
    std::string presetTagsError;
    // The library's Songs, Setlists and layouts (empty set without a library), why they could
    // not be read, and where the player is in them (none until a section is played).
    std::shared_ptr<const PerformanceSet> performance;
    std::string performanceError;
    std::optional<SetlistPosition> setlistPosition;
    std::uint32_t footLayout{}, footPage{}; // The footswitch layout and page shown.
    std::uint32_t tunerToggles{};           // Counts tuner switches: show / hide it on a change.
    std::optional<std::uint32_t> activePresetSlot;
    PresetSlotToken activePresetToken;
};
// DI audition (design 13.1, Phase 6): a loaded DI played in place of the live input, two captured
// rigs (A and B) to switch between, and a trim at the end of the chain that can make B as loud as
// A. None of it is saved with a preset or the host state, and nothing plays until asked.
struct AuditionReading {
    enum class Clip { none, loading, ready, failed };
    Clip clip{Clip::none};
    std::string name;  // The file's name (never saved anywhere).
    std::string error; // Why the last load failed.
    std::string note;  // The last refusal or warning, for the user.
    double seconds{}, sourceRate{};
    std::uint32_t channels{};
    std::uint64_t hash{}; // auditionHash of the decoded file: which DI a comparison used.
    bool playing{}, sounding{};
    double position{};
    std::array<double, 2> loop{};
    // What the chain plays now: measured under the rig now sounding, after the last capture or
    // switch (levelCurrent), and the level each slot got that way.
    AuditionLevel level;
    bool levelCurrent{};
    std::array<bool, 2> captured{};
    std::array<std::optional<AuditionLevel>, 2> slotLevel;
    std::int32_t slot{-1}; // The captured rig that sounds (-1: none, or changed since).
    // A captured rig was switched in: saves keep the rig from before the first switch until Adopt
    // (or another rig change); Reset puts that rig back.
    bool candidate{};
    bool matching{};
    float trimDb{};
};
// The footswitch page shown, if the set has it.
const FootswitchPage *footPageOf(const EditorState &);
// Names shown for a module and for one of its parameters, in the editor and
// (joined) as the host's name for an automated parameter.
juce::String editorModuleTitle(const std::string &instanceId, const std::string &typeId);
juce::String editorParameterCaption(const std::string &parameterId);
// prepare/release/destruction require externally stopped and joined callbacks.
// Non-RT application/state calls are serialized internally; process has one consumer.
class BesselProcessor final : public juce::AudioProcessor {
  public:
    // plugin: the buses a host sees (main in and out, the side-chain Aux).
    // standalone: also IN3, IN4 and OUT2-OUT4, all stereo and always
    // enabled; the Standalone maps each pair to device channels (a pair it
    // does not map reads silence and goes nowhere).
    enum class Interfaces { plugin, standalone };
    // midiInput: the host or the Standalone delivers MIDI to processBlock
    // (the VST3, the aumf AU trial and the Standalone). Off for the aufx AU.
    explicit BesselProcessor(Interfaces = Interfaces::plugin, bool midiInput = false);
    ~BesselProcessor() override;
    bool isStandalone() const noexcept { return interfaces_ == Interfaces::standalone; }
    const juce::String getName() const override;
    void prepareToPlay(double, int) override;
    void releaseResources() override;
    void processBlock(juce::AudioBuffer<float> &, juce::MidiBuffer &) override;
    // Bypassed by the host: the audio passes as JUCE passes it; no MIDI goes out (incoming MIDI
    // is not echoed).
    void processBlockBypassed(juce::AudioBuffer<float> &buffer, juce::MidiBuffer &midi) override {
        juce::AudioProcessor::processBlockBypassed(buffer, midi);
        midi.clear();
    }
    // Milliseconds without host audio after which readEditorState() applies
    // what is waiting for an audio block by running silent blocks itself.
    // Negative: never. Process-wide; tests of the waiting state turn it off.
    static inline std::atomic<int> idleApplyMilliseconds{250};
    bool isBusesLayoutSupported(const BusesLayout &) const override;
    bool acceptsMidi() const override { return midiInput_; }
    // Scene MIDI goes out where MIDI comes in (the VST3, the aumf AU trial, the Standalone);
    // the aufx AU has neither.
    bool producesMidi() const override { return midiInput_; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor *createEditor() override;
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String &) override {}
    void getStateInformation(juce::MemoryBlock &) override;
    void setStateInformation(const void *, int) override;
    std::optional<DawState> readAppliedState() const;
    std::string lastError() const;
    MeterFrame readMeters() const noexcept; // Bounded lock-free read; sequence 0 = unavailable.
    // Tap tempo (20-300 BPM), used whenever the host sends no tempo; not saved. Any thread.
    void setTapTempo(double beatsPerMinute) noexcept;
    // The tempo in force: the host's while it sends one, else the tapped one, else 120.
    double tempoInForce() const noexcept;
    bool tempoFromHost() const noexcept;
    EditorState readEditorState() const; // Non-RT only; never called by processBlock.
    // Non-RT: empty paths remove modules. Accepted means background work only;
    // readEditorState distinguishes loading, queued, configured and applied.
    bool requestEditorAssets(std::string ampPath, std::string cabPath);
    // Non-RT: accepted means background work only. The token must be the one
    // shown with the rig being edited; stale or foreign tokens are rejected and
    // a failed preparation keeps the current sound and order.
    bool requestEditorGraphEdit(EditorGraphEdit edit, NativeEditToken expected);
    bool requestEditorSwapAssets(NativeEditToken expected);
    // Gives an existing NAM amp or Cab IR module another file (a .nam or a
    // .wav). The module keeps its identity, cell, Scene values and automation;
    // only its file (and, for NAM, the architecture it reads) changes. Same
    // token and acceptance rules as a graph edit; an unreadable file is
    // refused by the background preparation and keeps the current sound.
    // With micB, the file of a Cab's microphone B instead (an empty path removes it); its main
    // file stays. Only a Cab takes one.
    bool requestEditorModuleAsset(const std::string &instanceId, std::string path, NativeEditToken expected,
                                  bool micB = false);
    // Non-RT: the pitch of the most recent main input (channels summed), read
    // before any processing. Empty when unprepared, or when the input is too
    // quiet or not clearly pitched. The audio thread only copies samples into
    // a fixed lock-free buffer; the analysis runs in this call.
    std::optional<TunerReading> readTuner() const;
    // Non-RT: the latest frames (at most SignalTap::frames) the analyser module instanceId
    // passed on, per channel, oldest first. False while that module has passed nothing yet.
    bool readAnalyser(const std::string &instanceId, std::vector<float> &left, std::vector<float> &right,
                      std::size_t frames) const;
    // How many audio blocks have been processed (a button's release waits for one).
    std::uint64_t processedBlocks() const noexcept;
    // Several parameters of one module at once: all are taken, or none (a tone match's curve).
    bool requestEditorParameters(const std::string &instanceId, const std::vector<std::pair<std::string, float>> &values);
    // Non-RT: the tone match module instanceId's captures as it last published them.
    std::optional<ToneMatchReading> readToneMatch(const std::string &instanceId) const;
    // Makes the tone match's curve from both captures (at its smoothing) and stores it in its
    // curve parameters. False, with lastError(), when a capture is missing or it is busy.
    bool requestToneMatch(const std::string &instanceId);
    // Non-RT: the looper module instanceId's transport as it last published it.
    std::optional<LooperReading> readLooper(const std::string &instanceId) const;
    // Tuner settings, kept for this processor's lifetime (not in the project).
    // Reference: the pitch of A4 that notes are named against (clamped to
    // tunerReferenceMin..Max, 440 Hz at first). Muted: the tuner's Mute, as the
    // editor reports it (only while its window shows); the audio thread fades
    // the output out and back in over one block.
    static constexpr double tunerReferenceMin = 430, tunerReferenceMax = 450;
    void setTunerReference(double hz);
    double tunerReference() const;
    void setTunerMuted(bool muted);
    // Steps back (or forward again) through the rig edits made in this editor
    // session: add, remove, replace, move, swap, parallel paths and file
    // choices. Parameter values and automation of modules that exist on both
    // sides keep their current state. Loading a preset or a host state clears
    // the history. Same token and acceptance rules as a graph edit.
    bool requestEditorUndo(bool redo, NativeEditToken expected);
    // Adds the output level trim (outputLevelId, a gain module shown inside
    // the OUT marker) when the rig has none yet. Not an undo step; once added
    // it stays through later edits and undo. Same token rules as a graph edit.
    bool requestEditorOutputLevel(NativeEditToken expected);
    // Selects one of the editorSceneCount Scenes. A Scene holds its own value
    // of every module parameter (switches and knobs); an edit belongs to the
    // Scene it is made in. The first selection of a Scene other than the
    // first turns Scenes on: all start as copies of the current sound.
    // Selecting never rebuilds the rig. Same token rules as a graph edit.
    bool requestEditorScene(std::uint32_t index, NativeEditToken expected);
    // Module Channels (A to D): on, a module's values come from the Channel each Scene selects
    // (made from each Scene's values as they are, so nothing changes until a Scene selects
    // another Channel); off, each Scene keeps the values of its Channel. A graph edit (undo
    // history). Effect modules only. Same token rules as a graph edit.
    bool requestEditorChannels(const std::string &instanceId, bool on, NativeEditToken expected);
    // Selects Channel channel (0 = A) of a module that has Channels, in the shown Scene (or with
    // Scenes off, or for a Scene Ignore module, for every Scene). Never rebuilds the rig.
    bool requestEditorChannel(const std::string &instanceId, std::uint32_t channel, NativeEditToken expected);
    // Scene Ignore: Scenes leave the module alone (it keeps the values it has now in every
    // Scene); off, each Scene's stored values come back. A graph edit.
    bool requestEditorSceneIgnore(const std::string &instanceId, bool on, NativeEditToken expected);
    // Module types offered by the add menu, in menu order.
    static const std::vector<EditorModuleType> &editorModuleTypes(); // Built once.
    // Non-RT: sets one module parameter in physical units. Prepared rigs post a
    // manual control applied at the next audio block (latest value per target
    // wins while the bounded control queue is busy); unprepared rigs store the
    // base value. False for unknown targets, out-of-range values, host-mapped
    // parameters or while the rig is changing.
    bool requestEditorParameter(const std::string &instanceId, const std::string &parameterId,
                                float value);
    // Non-RT: gives the parameter the lowest free host automation slot at its
    // current value, or releases its slot keeping the current value. While a
    // parameter is automated, requestEditorParameter writes the host parameter
    // instead, so the host records the move. Slot 001 stays with Utility Gain.
    // Non-RT, undoable: maps MIDI CC `controller` on `channel` (1-16) to the
    // parameter over its whole range with pickup takeover, in force in every
    // Scene (the Control Map), replacing its earlier map; channel 0 removes
    // it. Accepted means background work, as for a graph edit.
    // takeover: pickup (the default), immediate (jumps to the control at
    // once) or hold (takes over when the control moves).
    bool requestEditorMidiMap(const std::string &instanceId, const std::string &parameterId,
                              std::uint32_t channel, std::uint32_t controller, NativeEditToken expected,
                              TakeoverPolicy takeover = TakeoverPolicy::pickup);
    // The last MIDI CC processBlock saw: (count << 32) | midiCcKey, 0 before
    // any. Learn waits for the count to change. Lock-free; any thread.
    std::uint64_t lastMidiCc() const noexcept;
    // The range of a parameter's Control Map entry: its value at the control's heel and toe
    // (inside the parameter's range, whole numbers when it is discrete; heel above toe
    // reverses it) and the curve (above 0 up to 64; 1 is straight). Mapping again with requestEditorMidiMap keeps the range. A graph edit.
    bool requestEditorMidiRange(const std::string &instanceId, const std::string &parameterId, float minimum,
                                float maximum, float curve, NativeEditToken expected);
    // Non-RT, undoable (a graph edit): gives macro `id` these targets, creating it, or with none
    // removes it and its Control Map entry. Each target is an editable number, switch or choice
    // of the rig (not a button or curve) with ends inside its range (whole numbers when
    // discrete) and a curve above 0 up to 64; a parameter is in one macro at most and not also
    // mapped to MIDI on its own.
    bool requestEditorMacro(const std::string &id, std::vector<BindingTarget> targets, NativeEditToken expected);
    // Non-RT, undoable: maps MIDI CC `controller` on `channel` (1-16) to macro `id`, in force in
    // every Scene; channel 0 removes it. As requestEditorMidiMap.
    bool requestEditorMacroMidi(const std::string &id, std::uint32_t channel, std::uint32_t controller,
                                NativeEditToken expected, TakeoverPolicy takeover = TakeoverPolicy::pickup);
    // Non-RT, undoable (a graph edit): the Performance page's controls, in order: editable
    // numbers, switches or choices of the rig (not buttons or curves), each once, limits inside
    // the parameter's range, labels up to maxPerformanceLabel bytes; at most
    // maxPerformanceControls. They are saved with the preset.
    bool requestEditorPerformanceControls(std::vector<PerformanceControl> controls, NativeEditToken expected);
    // Moves Performance page control `index` to value, kept inside its limits (as
    // requestEditorParameter: its other owners, a host slot say, still apply).
    bool requestEditorPerformanceValue(std::size_t index, float value);
    // Non-RT: moves macro `id` to `position` (0-1): every target at once, or none when one is
    // automated by the host (or the edit cannot be taken now).
    bool requestEditorMacroPosition(const std::string &id, float position);
    // Non-RT, undoable: gives Modifier `modifier.id` these settings and targets, creating it, or
    // with no targets removes it. Settings as a preset holds them (rate 0-100 Hz or a division
    // 1-6 as the delays', phase 0-360, attack / release / damping 0-5000 ms, sensitivity
    // +-48 dB, 1-16 sequencer steps 0-1). Each target a number its module ramps (no choice,
    // switch, button, curve or unramped parameter) with ends inside its range and a curve above
    // 0 up to 64, moved by nothing else (no MIDI map, macro, host slot or other Modifier); 16
    // targets in all.
    bool requestEditorModifier(ModifierDefinition modifier, NativeEditToken expected);
    // Non-RT, undoable: the MIDI messages Scene `scene` (0-based) sends when entered, in order
    // (at most 16; channel 1-16, numbers and values 0-127), through the plug-in's MIDI output
    // (the VST3, the MIDI AU). Needs Scenes on.
    bool requestEditorSceneMidi(std::uint32_t scene, std::vector<SceneMidiMessage> messages, NativeEditToken expected);
    // Non-RT, undoable: whether selecting the Scene in force sends its messages again.
    bool requestEditorSceneMidiResend(bool resend, NativeEditToken expected);
    // Non-RT, undoable: Scene Revert. On, leaving a Scene (or selecting it again) drops the
    // edits made in it since it was entered, its values and Channel choices (not the Channels'
    // own values, which every Scene on them shares); off (the default), they stay.
    bool requestEditorSceneRevert(bool revert, NativeEditToken expected);
    // MIDI Program Change n (0-127, any channel) that reaches processBlock
    // recalls library position n + 1 (PC 0 = 001); one past 120 or an empty
    // position is ignored, never wrapped. (A VST3 host has no Program Change
    // event for an effect; whether Cubase delivers one is not verified.) Handled by a processor-owned worker that runs while the
    // processor is prepared (with or without an editor), latest PC first.
    // The last one acted on, or -1; for tests and the editor's note.
    std::int32_t lastProgramChange() const noexcept;
    bool requestEditorAutomation(const std::string &instanceId, const std::string &parameterId,
                                 bool assign);
    // Brackets a knob drag for the host (touch/latch automation). Several may be open at once (an
    // EQ dot moves frequency and gain); an end closes that parameter's gesture, and an end with
    // empty IDs closes every open one. Calls for unmapped parameters do nothing.
    void editorParameterGesture(const std::string &instanceId, const std::string &parameterId,
                                bool begin);
    bool requestEditorBank(std::string root);
    bool requestEditorSavePreset(std::uint32_t slot, std::string name, PresetSlotToken expected,
                                 bool replaceOccupied);
    // A refusal sets refusal (when given) to why: busy now, or a reason that
    // lasts for this rig.
    // scene: the Scene (0..3) the preset opens in instead of its default one; -1 keeps the default.
    // Whether the sound differs from the preset as last loaded or saved (the Scene in force aside).
    // None when that cannot be told now: busy, still applying, or a rig that cannot be saved.
    // Message thread.
    std::optional<bool> editorSoundEdited();
    bool requestEditorLoadPreset(std::uint32_t slot, PresetSlotToken expected, std::string *refusal = nullptr,
                                 std::int32_t scene = -1);
    // Plays a Song section: preset position slot in Scene scene (-1: the preset's default).
    // The preset already playing at that position only changes Scene (its edits stay, Scene
    // MIDI is sent as for any Scene change; -1 changes nothing); another is loaded straight
    // into that Scene (a rig load: no Scene MIDI).
    bool requestEditorRecall(std::uint32_t slot, std::int32_t scene, std::string *refusal = nullptr);
    // Replaces the library's Songs, Setlists and footswitch layouts (written to the library
    // folder). False, with lastError(), when there is no library, it is invalid or cannot be
    // written.
    bool requestEditorPerformanceSet(PerformanceSet next);
    // Moves to a place in a Setlist and plays its section.
    bool requestEditorSetlistPosition(SetlistPosition position, std::string *refusal = nullptr);
    // Next / previous section or Song, or the Song's start, from where the player is.
    bool requestEditorNavigate(SwitchAction action, std::string *refusal = nullptr);
    // Takes a footswitch action now (an on-screen switch, or the program thread for the foot
    // controller): a preset (in its default Scene), a Scene, a module's bypass toggled or its
    // Channel, a Setlist move, the layout's next / previous page, or the tuner shown / hidden
    // (tunerToggles counts up; the editor follows).
    bool requestEditorSwitchAction(const SwitchBinding &, std::string *refusal = nullptr);
    // Switch `index` of the page shown: its press or its hold action.
    bool requestEditorSwitch(std::size_t index, bool hold, std::string *refusal = nullptr);
    // Shows this layout's page (for this window; a new one opens the set's startup layout).
    bool requestEditorFootLayout(std::uint32_t layout, std::uint32_t page);
    // Replaces the rig with an empty one (input level 0 dB, no modules, no
    // Scenes), as recalling a preset would, bound to no library position.
    bool requestEditorBlankRig(std::string *refusal = nullptr);
    CodecResult<RigPreset> snapshotEditorPresetForSave() const;
    CodecResult<EditorPresetSaveSnapshotPtr> captureEditorPresetSaveSnapshot() const;
    // tags: the position's tags once saved (none: as they are).
    bool requestEditorSavePresetSnapshot(EditorPresetSaveSnapshotPtr snapshot, std::uint32_t slot,
                                         std::string name, PresetSlotToken expected,
                                         bool replaceOccupied, std::optional<TagMask> tags = std::nullopt);
    // Writes a library position without touching the sound (12-08 preset browser). Without a
    // preset: renames the one there (read from the library, so edits not saved stay unsaved; this
    // window stays bound to it). With one: imports it into the empty position (expected empty).
    // tags: the position's tags once written (none: as they are). A refusal says why.
    // tagBits: which tags are written (the rest stay as the file has them: a Rename writes only
    // the ones the user changed, so another window's tags are not undone).
    bool requestEditorStorePreset(std::uint32_t slot, std::string name, PresetSlotToken expected,
                                  std::optional<RigPreset> preset, std::optional<TagMask> tags,
                                  std::string *refusal = nullptr, TagMask tagBits = ~TagMask{});
    // Sets a position's tags only: the bits in tagBits become those of tags.
    bool requestEditorPresetTags(std::uint32_t slot, TagMask tags, TagMask tagBits, std::string *refusal = nullptr);
    BeginResult loadPreset(RigPreset, RigLoadMode = RigLoadMode::replaceRig,
                           bool adoptPresetHostBindings = false);
    // DI audition, message thread. A refusal says why in refusal (when given) and in the reading's
    // note. Load: decodes and converts the file in the background (stops playing first). Play:
    // never otherwise (not on load, prepare, a host state or the editor opening). The DI replaces
    // every live input while it sounds; an offline render never gets it.
    bool auditionLoad(std::string path, std::string *refusal = nullptr);
    bool auditionPlay(bool play, std::string *refusal = nullptr);
    void auditionLoop(double startSeconds, double endSeconds);
    // Capture: the rig as it sounds now becomes slot A (0) or B (1). Switch: that slot's rig
    // replaces the sounding one (the first switch keeps the rig from before it), the loop starts
    // again and the slot's level is measured anew.
    bool auditionCapture(std::int32_t slot, std::string *refusal = nullptr);
    bool auditionSwitch(std::int32_t slot, std::string *refusal = nullptr);
    // Match: B gets A's level (A minus B, within auditionTrimLimitDb) once both are measured; off:
    // no trim. Only the audition trim moves, never a parameter of the rig.
    bool auditionMatch(bool on, std::string *refusal = nullptr);
    // Adopt: the trim goes into OUT 1's level (an ordinary parameter edit) and the sounding rig
    // stays as the rig; the A/B session ends.
    bool auditionAdopt(std::string *refusal = nullptr);
    // Reset (and closing the bar or editor): stops, no trim, no slots, and the rig from before the
    // first switch comes back, unless the rig was changed by other means since.
    void auditionReset();
    AuditionReading readAudition();

  private:
    static BusesProperties busesFor(Interfaces);
    // setStateInformation's work; audition: an A/B switch (keeps the library binding and the
    // audition session). Returns the accepted request's ticket, or none.
    std::optional<PlanTicket> restoreState(const void *, int, bool audition);
    bool auditionRefuse(std::string *refusal, std::string why);
    void startProgramChanges();
    static void reportAfterRecall(BesselProcessor &, std::shared_ptr<std::atomic<bool>> alive, int left);
    void stopProgramChanges() noexcept; // Joins; call before taking the processor's locks.
    std::jthread programChanges_;
    Interfaces interfaces_;
    bool midiInput_;
    void render(juce::AudioBuffer<float> &, bool idle);
    struct Impl;
    struct ParameterLookup;
    // Message thread: toggles a host-automated bypass for a footswitch (its host slot) now,
    // from the host parameter's own value, retried while busy; dropped once the rig changed.
    void toggleHostBypass(std::string instanceId, std::size_t slot, std::uint64_t epoch, int attempts);
    std::unique_ptr<Impl> impl_;
};
} // namespace bessel::desktop

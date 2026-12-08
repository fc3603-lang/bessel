#pragma once

#include <deque>

#include <optional>
#include "BesselProcessor.hpp"
#include "AnalyserView.hpp"
#include "PresetSaveForm.hpp"
#include "PresetBrowser.hpp"
#include "LivePanel.hpp"
#include "ModelBrowser.hpp"
#include "CabStageView.hpp"
#include "EqCurveView.hpp"
#include "GlobalEqPanel.hpp"
#include "AuditionBar.hpp"
#include "InlineTuner.hpp"
#include "GlobalPanel.hpp"
#include "Appearance.hpp"
#include <array>
#include <functional>
#include <tuple>

namespace bessel::desktop {
class BesselEditor final : public juce::AudioProcessorEditor, private juce::Timer {
  public:
    // Reads that find the processor busy within this long of the last full
    // one leave the shown state as it was: showing one would disable every
    // control for a frame, which closes any open menu.
    static constexpr double contendedHoldMs = 500;
    explicit BesselEditor(BesselProcessor &);
    ~BesselEditor() override;
    void refreshFromProcessor();
    // When the last refresh found the processor free (Time::getMillisecondCounterHiRes).
    // Busy reads within contendedHoldMs of it keep the shown state. Public for tests.
    double lastFullReadMs() const { return lastFullReadMs_; }
    // Whether a refresh keeps what is shown instead of a read: a busy read (cached state, no
    // edit token) over a shown free state within contendedHoldMs of the last free read.
    static constexpr bool holdsBusyRead(bool readContended, bool shownContended, double readAtMs,
                                        double lastFullReadAtMs) {
        return readContended && !shownContended && readAtMs - lastFullReadAtMs <= contendedHoldMs;
    }
    void setGlobalSetupCallback(std::function<void()> callback);
    // Standalone only: the sound card channels behind each IN / OUT (a local device setting,
    // never in the preset). choices lists them (index 0: not connected, index k + 1: from
    // device channel k); start gives the one in use (-1: not connected); set changes it and
    // returns why it could not (empty when done).
    struct DeviceChannels {
        std::function<juce::StringArray(bool input, std::int32_t pair)> choices;
        std::function<std::int32_t(bool input, std::int32_t pair)> start;
        std::function<juce::String(bool input, std::int32_t pair, std::int32_t start)> set;
    };
    void setDeviceChannels(DeviceChannels channels) { deviceChannels_ = std::move(channels); }
    // The IN / OUT menu beside a grid row: which interface pair is drawn there, and (Standalone)
    // its sound card channels. Public for tests: assignPort does what the menu's choice does.
    void showPortMenu(bool input, std::int32_t row);
    // Tap tempo, as the Tap button does at this time (ms): taps more than 3 s apart start
    // again; the last five give the tempo, 20-300 BPM. Returns the tempo set, or 0.
    double tapTempoAt(double milliseconds);
    bool typeTempo(const juce::String &); // What typing in the tempo field does: a number of 20-300 BPM is the tempo.
    bool tunerMuted() const { return tunerMuted_; }
    bool tunerOpen() const { return tunerOpen_; }
    // The empty grid cell a click selected (-1: none); right-click or double-click, or Add
    // module..., offers what to put there.
    std::int32_t selectedCell() const { return selectedCell_; }
    bool assignPort(bool input, std::int32_t row, std::int32_t pair);
    // Shows Global Setup's tuner and display page (Settings > Global Setup... does in the plug-in).
    void showGlobalPanel();
    GlobalPanel &globalSetup() { return globalPanel_; } // The Standalone adds its device sections.
    bool dialogOpen() const { return chooserActive_ || presetDialogOpen_; } // A file chooser or the preset form.
    // Global EQ (Tools > Global EQ...): the panel over the window, OUT1 first (or pair).
    void showGlobalEqPanel(std::size_t pair = 0);
    // Standalone: where Global EQ edits play at once (the audio bridge), and each output pair's
    // recent samples for the spectrum behind its curve, and the rate they play at (the curves
    // are drawn for it). A plug-in sets none of them. The sink gets one pair at a time.
    void setGlobalEqSink(std::function<void(std::size_t pair, const OutputEq &)>);
    void setOutputSpectrum(std::function<bool(std::size_t pair, std::vector<float> &, std::vector<float> &)>);
    void setOutputSampleRate(double);
    // The output pair whose Global EQ a drag is changing (not yet in the file), if any.
    std::optional<std::size_t> globalEqEditing() const;
    // An OUT marker's inspector: its preset settings (level, Stereo / Mono, Mute) or this
    // machine's Global EQ of that output. Public for tests.
    void showOutputGlobalEq(bool global);
    bool showsOutputGlobalEq() const { return outputGlobal_; }
    void paint(juce::Graphics &) override;
    void paintOverChildren(juce::Graphics &) override;
    void resized() override;
    // Sends a graph edit for the rig currently shown. False when it was not
    // accepted; accepted work is confirmed only by a later processor readback.
    bool requestGraphEdit(EditorGraphEdit edit);
    // Adds a module at an empty grid cell. It is inserted on the connection
    // drawn through that cell, or else before the output. assetPath is required
    // for module types that need a file.
    bool requestAddModule(std::int32_t slot, const std::string &typeId, const std::string &assetPath = {});
    // Opens a preset library folder the user chose; it is remembered for new
    // windows once it opens.
    bool openLibrary(const juce::String &folder);
    void mouseUp(const juce::MouseEvent &) override;
    bool keyPressed(const juce::KeyPress &) override;
    void mouseDown(const juce::MouseEvent &) override;
    void mouseDrag(const juce::MouseEvent &) override;
    // Tracks (graph_edit.hpp): a click on a gap of a track that is on offers a Split to the
    // track below; a Split or Merge (a diamond in its gap) is selected by a click (its settings
    // below), dragged along its track to another gap, and removed from its right-click menu.
    // The gap of a track within reach of this point of the window, if any.
    std::optional<std::pair<std::int32_t, std::int32_t>> gapAt(juce::Point<int> position) const;
    void showGapMenu(std::int32_t row, std::int32_t gap);
    void showJunctionMenu(const std::string &instanceId);
    // Where a Split / Merge sits (design coordinates): its gap's middle, a Split and Merge in one
    // gap drawn side by side.
    std::optional<juce::Point<float>> junctionPoint(const std::string &instanceId) const;
    // A dragged Split / Merge let go here: the nearest gap of its track takes it (none in reach,
    // or its own gap: nothing changes). False when nothing was sent.
    bool dropJunction(const std::string &instanceId, juce::Point<int> position);
    // Feeds aux input port of module id (a vocoder's modulator, Tone Match's reference, a
    // mixer's B-D) from source: an input endpoint ("in2"), a module (its output sourcePort,
    // empty: its first), or nothing (empty).
    bool requestAuxInput(const std::string &id, const std::string &port, const std::string &source,
                         const std::string &sourcePort = {});
    // The middle of gap `gap` of a track (between column gap - 1 and gap), in design coordinates.
    static juce::Point<float> gapPoint(std::int32_t row, std::int32_t gap);
    // A grid cell's centre in design coordinates; the cell under a point of this window.
    static juce::Point<float> cellCentre(std::int32_t slot);
    std::int32_t cellAt(juce::Point<int> position) const;
    // Steps back or forward through this session's rig edits.
    bool requestUndo(bool redo);
    bool requestScene(std::uint32_t index); // One of the editorSceneCount Scenes.
    // Toggles the module's own bypass. False when it has none or the rig is busy.
    bool toggleBypass(const std::string &instanceId);
    // Puts another module type in this module's cell and place in the chain.
    bool requestReplaceModule(const std::string &instanceId, const std::string &typeId,
                              const std::string &assetPath = {});
    // Polyline of a drawn connection in the 1000 x 760 design space; empty
    // when it is not drawn. Pass a connection of the shown rig.
    std::vector<juce::Point<float>> wirePoints(const Connection &) const;
    const EditorState &shownState() const { return state_; }
    const std::optional<TunerReading> &shownTuner() const { return tunerReading_; }
    // Where a module, endpoint or junction is drawn (design space); empty
    // when it is not drawn.
    std::optional<juce::Point<float>> pointOf(const std::string &id, bool source, int depth = 0) const;
    // The grid in the 1000 x 760 design space: cell (column, row) is centred at
    // (gridLeft + column * gridStepX, gridTop + row * gridStepY).
    static constexpr float gridLeft = 112, gridStepX = 70, gridTop = 148, gridStepY = 100;
    // The menu bar: flat menus (Logic did not deliver a nested submenu's
    // choice), each item an existing command. Built fresh when opened, and
    // checked again when an item is run: the rig may have changed meanwhile.
    struct MenuEntry {
        enum class Kind { item, header, separator } kind{Kind::item};
        int id{};
        juce::String label, shortcut;
        bool enabled{true}, ticked{};
    };
    static constexpr std::array<const char *, 4> menuNames{"Settings", "Preset", "Block", "Tools"};
    static constexpr std::size_t settingsMenu = 0, presetMenu = 1, blockMenu = 2, toolsMenu = 3;
    enum MenuCommand : int {
        menuPresets = 1, menuSave, menuSaveAs, menuChooseLibrary,
        menuUndo = 10, menuRedo, menuMoveLeft, menuMoveRight,
        menuTuner = 20, menuControlMap, menuLive, menuGlobalEq, menuAudition,
        menuGlobalSetup = 30, menuNight, menuDay, menuSystem, menuCustom,
        menuSize100 = 40, menuSize125, menuSize150,
    };
    // blockId: the module the Block menu was opened for (the selected one).
    std::vector<MenuEntry> menuEntries(std::size_t menu, const std::string &blockId) const;
    std::vector<MenuEntry> menuEntries(std::size_t menu) const { return menuEntries(menu, selected_); }
    // False when the item is no longer there or enabled.
    bool runMenuCommand(int id, const std::string &blockId);
    bool runMenuCommand(int id) { return runMenuCommand(id, selected_); }

  private:
    // One button per module of the shown rig, identified by instance ID.
    // A module drawn as a flat disc (a shunt as a "+" point on its cable). Hover, press and
    // selection move it on springs, repainting at 60 Hz only while one is moving; hit-testing
    // never depends on them.
    class ModuleButton final : public juce::Button, private juce::Timer {
      public:
        ModuleButton(BesselEditor &, std::string instanceId);
        bool hitTest(int x, int y) override;
        const std::string instanceId;
        bool bypassed{};
        bool animating() const { return isTimerRunning(); }
      private:
        void paintButton(juce::Graphics &, bool over, bool down) override;
        bool keyPressed(const juce::KeyPress &) override;
        void mouseDown(const juce::MouseEvent &) override;
        void mouseDrag(const juce::MouseEvent &) override;
        void mouseUp(const juce::MouseEvent &) override;
        void mouseMove(const juce::MouseEvent &) override;
        void mouseDoubleClick(const juce::MouseEvent &) override;
        void timerCallback() override;
        // Settles on its target with a little overshoot; true while still moving.
        struct Spring {
            float value{}, velocity{};
            bool step(float target, float seconds);
        };
        void animateTowards(bool over, bool down);
        BesselEditor &owner_;
        bool menuClick_{};
        Spring hover_, press_, select_;
        bool overTarget_{}, downTarget_{};
    };
    void timerCallback() override;
    // Colours from the appearance in use: the look-and-feel and the colours set on components.
    void applyTheme();
    std::uint64_t paletteSeen_{};
    Appearance shownAppearance_{Appearance::night}; // For the status line.
    void selectModule(const std::string &instanceId);
    void selectOutputLevel(); // Adds the output level to the rig on first use.
    std::string pendingSelect_;
    ModuleButton &moduleButton(const std::string &instanceId);
    const EditorNode *shownNode(std::string_view instanceId) const;
    // The module, or the Merge standing in as one, shown in the inspector.
    const EditorNode *inspected(std::string_view instanceId) const;
    std::vector<EditorNode> junctionNodes_;
    void syncModuleButtons();
    void removeModule(bool amp);
    void swapSelected(int direction);
    bool sendGraphEdit(EditorGraphEdit edit, std::optional<NativeEditToken> token);
    // Grid geometry in the 1000 x 760 design space.
    ModuleButton *moduleAt(juce::Point<int> position, const ModuleButton *except);
    void beginDrag(ModuleButton &);
    void dragTo(ModuleButton &, juce::Point<int> position);
    void endDrag(ModuleButton &, juce::Point<int> position);
    void sendGain();
    void chooseAsset(bool amp);
    void chooseMicB(); // The selected Cab's second microphone file, or none.
    // A flat menu of the NAM or IR library (numbered entries, current one
    // ticked) with "Add a file..." (which also stores it); calls then with
    // the chosen file.
    // With allowNone, the menu also offers to clear the file (then is called with "").
    void pickAsset(bool amp, juce::Component &near, const std::string &current,
                   std::function<void(std::string)> then, bool allowNone = false);
    void requestAssets(std::string amp, std::string cab);
    void chooseLibrary();
    void saveTuner(); // The tuner settings into Global Setup.
    void showPresets(); // The preset browser (or the library chooser when there is no library).
    void savePreset();
    void showSaveAs(std::optional<std::uint32_t> slot = {});
    // The preset browser's rows, its choices, its menus and their file actions.
    void fillPresetBrowser();
    void choosePreset(const PresetRow &, bool close);
    void loadChosen(std::uint32_t slot, PresetSlotToken token, bool close);
    // A click on a preset while the sound has unsaved edits (12-09): asked first; with Save, it waits
    // here until the save is done (loaded then) or failed or cancelled (dropped, with a note).
    struct WaitingChoice {
        std::uint32_t slot{};
        PresetSlotToken token;
        std::string root;
        bool close{}, saving{};
    };
    std::optional<WaitingChoice> waitingChoice_;
    void settleWaitingChoice();
    void presetRowMenu(const PresetRow &);
    void presetFileMenu();
    void exportLibrary();
    void importPresetFile(std::uint32_t slot);
    void exportPresetFile(std::uint32_t slot);
    void renamePreset(std::uint32_t slot);
    void toggleFavorite(std::uint32_t slot);
    TagMask tagsOf(std::uint32_t slot) const;
    // A file chooser (one at a time); then gets the file chosen, or none.
    void chooseFile(const juce::String &title, const juce::File &initial, int flags, const juce::String &patterns,
                    std::function<void(const juce::File &)> then);
    BesselProcessor &processor_;
    FlatLook look_;
    juce::Slider gain_;
    std::vector<std::unique_ptr<ModuleButton>> modules_;
    std::string selected_{"g"};
    // The edit token is captured when a drag starts, so a drop can never edit
    // a rig that changed underneath the pointer.
    std::string dragId_;
    std::optional<NativeEditToken> dragToken_;
    juce::Point<int> dragAt_;
    bool dragging_{};
    juce::TextButton swapPrev_{"< Move"}, swapNext_{"Move >"};
    // A Split / Merge being dragged along its track (design coordinates). The token is the rig's
    // when the drag began: a rig changed meanwhile refuses the drop.
    struct JunctionDrag {
        std::string id;
        juce::Point<float> pointer;
        std::optional<NativeEditToken> token;
        bool moved{};
    };
    std::optional<JunctionDrag> junctionDrag_;
    // A module's aux inputs (its inputs after the first): a source chosen from a flat list.
    static constexpr std::size_t auxCount = 3;
    std::array<juce::ComboBox, auxCount> aux_;
    std::array<std::string, auxCount> auxPorts_;
    std::array<std::vector<std::pair<std::string, std::string>>, auxCount> auxSources_; // Item id - 1 -> (node, port).
    void syncAux(const EditorNode *selected, bool editable);
    DeviceChannels deviceChannels_;
    std::vector<double> tapTimes_;
    double shownTempo_{120};
    std::int32_t selectedCell_{-1};
    juce::TextButton addHere_{"Add module..."};
    void mouseDoubleClick(const juce::MouseEvent &) override;
    // Shown while an IN / OUT level is selected: the interface pair drawn beside its row.
    juce::ComboBox port_;
    bool isShunt(std::string_view instanceId) const; // An older rig's cable point (shown read-only).
    juce::TextButton undo_{"Undo"}, redo_{"Redo"};
    std::array<juce::TextButton, editorSceneCount> scenes_;
    // Tuner: a layer over the whole editor while the Tuner button is on. It
    // takes every click: inside its panel for its own controls, anywhere else
    // to close it.
    class TunerOverlay final : public juce::Component {
      public:
        explicit TunerOverlay(BesselEditor &);
        void paint(juce::Graphics &) override;
        void resized() override;
        void mouseDown(const juce::MouseEvent &) override;
        juce::Rectangle<float> panel() const;
        void sync(); // Shows the processor's reference and mute choice.
      private:
        BesselEditor &owner_;
        juce::TextButton mute_{"Mute"}, lower_{"-"}, higher_{"+"}, close_{"x"};
    };
    // Save As, inside the editor rather than in a window of its own: a host
    // (Logic) need not pass key presses to a window a plug-in opens, so the
    // name could not be typed there.
    class SavePanel final : public juce::Component {
      public:
        SavePanel();
        void show(PresetSaveForm &form, std::function<void(bool save)> done, juce::String title = "Save Preset As");
        void close(bool save);
        void paint(juce::Graphics &) override;
        void resized() override;
        bool keyPressed(const juce::KeyPress &) override;
        void mouseDown(const juce::MouseEvent &) override {} // Nothing behind it takes the click.
        juce::Rectangle<int> panel() const;
      private:
        PresetSaveForm *form_{};
        juce::String title_;
        juce::Rectangle<int> formSize_; // The form's own size when shown.
        std::function<void(bool)> done_;
        juce::TextButton save_{"Save"}, cancel_{"Cancel"};
    };
    // The full tuner (over the grid), opened from the top bar's tuner; Mute silences the output
    // whether it is open or not (only while the window shows: a hidden one never leaves it silent).
    void showTuner(bool shown);
    void setTunerMuted(bool);
    bool tunerOpen_{}, tunerMuted_{}, tempoLocked_{};
    static constexpr double tunerInTuneCents = InlineTuner::inTuneCents;
    std::optional<TunerReading> tunerReading_;
    double lastFullReadMs_{};
    // Generic inspector: one knob per continuous parameter of the selected
    // module (reconfigured when the selection changes) plus its bypass.
    static constexpr std::size_t knobCount = 16, knobColumns = 8; // Two rows of eight.
    std::array<juce::Slider, knobCount> knobs_;
    std::array<std::string, knobCount> knobIds_;
    std::array<std::pair<std::string, std::string>, knobCount> knobGestures_; // (target, id) a knob drag began on.
    // Per knob: assigns or releases a host automation slot ("A" / "A2").
    std::array<juce::TextButton, knobCount> automate_;
    // MIDI Learn beside each knob (when the processor takes MIDI): the next
    // CC heard after learnSince maps to this parameter.
    std::array<juce::TextButton, knobCount> learn_;
    struct Learning {
        std::string instance, parameter; // A macro's: no instance, its ID as the parameter.
        std::uint64_t since{};
        bool macro{};
    };
    std::optional<Learning> learning_;
    void learnClicked(std::size_t knob);
    void checkLearn();
    std::string knobsFor_;
    std::string knobsTarget_; // The instance the knobs are for.
    std::size_t knobPage_{};  // Shown tab of its knobs, for knobPageFor_.
    std::string knobPageFor_;
    std::array<juce::TextButton, 6> knobTabs_; // A module with more knobs than fit: its tabs by function.
    EditorNode markerKnobs_;  // A selected IN marker's endpoint, as the knobs see it.
    int knobShift_{};         // Knob columns left free (for the level fader).
    juce::ToggleButton bypass_{"Bypass"};
    juce::TextButton removeModule_{"Remove"};
    // A Split / Merge an older rig is only shown with: its knobs wait for this.
    juce::TextButton convert_{"Convert"};
    juce::Label convertNote_;
    void configureKnobs(const EditorNode *selected, bool show, int shift = 0);
    void showAddMenu(std::int32_t slot);
    // The drawn connection that passes through an empty cell, if any.
    void showModuleMenu(const std::string &instanceId);
    void showReplaceMenu(const std::string &instanceId);
    // Replaces a module and keeps its cell selected (the replacement has a new identity).
    bool replaceAndSelect(const std::string &instanceId, const std::string &typeId, const std::string &file);
    std::int32_t pendingSlot_{-1};
    juce::TextButton modelButton_;      // The selected module's model (a head, a drive): opens the model browser.
    bool modelEditable_{};              // Whether the module shown may be replaced now.
    juce::ComboBox kindBox_;            // The selected block's kind (Delay: Multitap...), when it has several: replaces it.
    static const EditorModuleType *kindDefault(const BlockKind &);
    // Calls then with a chosen file, or at once with "" for types that need none.
    void withModuleFile(const EditorModuleType &, std::function<void(std::string)> then);
    std::array<juce::TextButton, menuNames.size()> menus_;
    void showMenu(std::size_t menu);
    // The module's own menu (right-click), also the middle of the Block menu.
    std::vector<MenuEntry> moduleMenuEntries(const std::string &instanceId) const;
    void runModuleCommand(const std::string &instanceId, int command);
    void toggleMapPanel();
    void toggleLivePanel();
    void openGlobalSetup();
    void storeGlobal(const std::function<void(GlobalSettings &)> &change);
    juce::TextButton tap_{"Tap"}, tunerMute_{"Mute"}, midi_{"MIDI"},
        save_{"Save"}, saveAs_{"Save As"}, library_{"Library..."}, preset_{"Choose library..."};
    juce::Label tempo_;      // The tempo in force; typed in (20-300 BPM) while the host sends none.
    InlineTuner tuner_;      // Always on; a click opens the full tuner.
    juce::TextButton spectrum_{"Spectrum"}; // The selected analyser module's display.
    // The selected looper's transport: a click sends its button 1, the next refresh 0 (the
    // engine takes one value per parameter a block, so the two must not arrive together).
    // The selected tone match's captures (buttons, released as the looper's) and Generate.
    std::array<juce::TextButton, 3> toneMatch_{juce::TextButton{"Capture ref"}, juce::TextButton{"Capture local"},
                                               juce::TextButton{"Generate"}};
    struct Release {
        std::string module, button;
        std::uint64_t pressedAt; // processedBlocks() when pressed: released after a block more.
    };
    std::vector<Release> releases_;
    void sendReleases(bool now);
    std::array<juce::TextButton, 5> looper_{juce::TextButton{"Record"}, juce::TextButton{"Play"}, juce::TextButton{"Overdub"},
                                            juce::TextButton{"Undo"}, juce::TextButton{"Stop"}};
    // The selected module's Channels (shown when it has them): a click selects one in the shown Scene.
    std::array<juce::TextButton, 4> channels_{juce::TextButton{"A"}, juce::TextButton{"B"}, juce::TextButton{"C"},
                                              juce::TextButton{"D"}};
    juce::TextButton selectAmp_{"NAM library..."}, selectCab_{"IR library..."},
        removeAmp_{"Remove"}, removeCab_{"Remove"}, micB_{"Mic B..."};
    juce::Label stateLabel_, meterIn_, meterOut_, setupNote_, ampFile_, cabFile_, assetState_, presetState_, inspectorTitle_;
    TunerOverlay tunerOverlay_{*this};
    AnalyserView analyser_{processor_, [this] { return analyserSettings(); }};
    AnalyserSettings analyserSettings() const; // The shown analyser module's display parameters.
    std::unique_ptr<juce::FileChooser> chooser_;
    PresetBrowser presetBrowser_;
    SavePanel savePanel_;
    std::vector<std::uint32_t> favorites_; // This user's, for the library open now (AssetLibrary).
    std::optional<std::uint32_t> presetChosen_; // Loaded by the browser's last click.
    std::string favoritesRoot_; // The library favorites_ belong to.
    // What the browser rows were built from.
    std::tuple<const void *, const void *, std::optional<std::uint32_t>, std::vector<std::uint32_t>> presetRowsFrom_;
    // MIDI > Control Map: every MIDI CC map of the rig, each with its takeover, range and
    // Remove; then the macros, each with its knob, M (MIDI Learn), Remove and its targets.
    class MapPanel final : public juce::Component {
      public:
        explicit MapPanel(BesselEditor &);
        void sync(); // Rows from the shown rig.
        void paint(juce::Graphics &) override;
        void resized() override;
        bool keyPressed(const juce::KeyPress &) override;
        void mouseDown(const juce::MouseEvent &) override {}
        juce::Rectangle<int> panel() const;
      private:
        // Min, Max (the values at the control's two ends) and Curve. Typed text (unlike `shown`,
        // the text last put there) stays until Return or leaving the three fields sends it; then
        // the applied range shows.
        struct Range {
            std::array<std::unique_ptr<juce::TextEditor>, 3> fields;
            std::array<juce::String, 3> shown;
            std::array<float, 3> applied{};
            std::function<void(std::array<float, 3>)> send;
        };
        std::unique_ptr<Range> makeRange(const juce::String &idSuffix, std::function<void(std::array<float, 3>)> send);
        void showRange(Range &, std::array<float, 3> values, bool enabled);
        void commitRange(Range &);
        struct Row {
            std::string instance, parameter;
            juce::String key; // The label without "(moving it)": a change of it rebuilds the rows.
            std::unique_ptr<juce::Label> text;
            std::unique_ptr<juce::ComboBox> takeover; // Immediate, Pickup, Hold.
            std::unique_ptr<juce::TextButton> remove;
            std::unique_ptr<Range> range;
        };
        struct MacroTarget {
            ParameterAddress address;
            std::unique_ptr<juce::Label> text;
            std::unique_ptr<Range> range;
            std::unique_ptr<juce::TextButton> remove;
        };
        struct MacroRow {
            std::string id;
            std::unique_ptr<juce::Label> name;
            std::unique_ptr<juce::Slider> knob; // Its position, 0-1.
            std::unique_ptr<juce::TextButton> learn, remove;
            std::vector<MacroTarget> targets;
            std::unique_ptr<juce::ComboBox> add; // Adds one of `candidates`.
            std::unique_ptr<juce::ComboBox> takeover; // Of its MIDI map: Immediate, Pickup, Hold.
        };
        // Parameters a macro can take: not a button or curve, not mapped on their own, in no macro.
        std::vector<std::pair<ParameterAddress, juce::String>> candidates_;
        std::unique_ptr<juce::ComboBox> newMacro_; // Picking a parameter makes a macro of it.
        juce::String macroKey_;                    // What the macro rows were built from.
        void syncMacros();
        void addTarget(const std::string &macro, const ParameterAddress &);
        // Modifiers: kind, LFO shape, tempo division, settings typed as numbers, targets.
        struct Setting {
            std::unique_ptr<juce::TextEditor> field;
            juce::String shown;
            int which{}; // ModifierSetting.
        };
        struct ModifierRow {
            std::string id;
            std::unique_ptr<juce::Label> name;
            std::unique_ptr<juce::ComboBox> kind, shape, division;
            std::vector<Setting> settings;
            std::unique_ptr<juce::TextButton> remove;
            std::vector<MacroTarget> targets;
            std::unique_ptr<juce::ComboBox> add;
        };
        std::vector<std::pair<ParameterAddress, juce::String>> modifierCandidates_;
        std::unique_ptr<juce::ComboBox> newModifier_;
        juce::String modifierKey_;
        std::vector<ModifierRow> modifiers_;
        juce::Label modifiersTitle_;
        void syncModifiers();
        void sendModifier(const std::string &id, const std::function<void(ModifierDefinition &)> &change);
        void commitSetting(ModifierRow &, Setting &);
        // Scene MIDI of the shown Scene: one row per message (PC or CC, channel, number, value).
        struct MidiRow {
            std::unique_ptr<juce::ComboBox> kind;
            std::array<std::unique_ptr<juce::TextEditor>, 3> fields; // Channel, number, value.
            std::array<juce::String, 3> shown;
            std::unique_ptr<juce::TextButton> remove;
        };
        std::vector<MidiRow> sceneMidi_;
        std::int32_t sceneMidiScene_{-1}; // The Scene the rows were built for (and edit).
        juce::String sceneMidiKey_;
        juce::Label sceneMidiTitle_;
        juce::TextButton addProgram_{"Add PC"}, addControl_{"Add CC"};
        juce::ToggleButton resend_{"Send again when the Scene in force is selected"};
        juce::ToggleButton revert_{"Scene Revert: leaving a Scene drops the edits made in it"};
        void syncSceneMidi();
        void sendSceneMidi(const std::function<void(std::vector<SceneMidiMessage> &)> &change);
        BesselEditor &owner_;
        std::vector<Row> rows_;
        std::vector<MacroRow> macros_;
        juce::Label note_, macrosTitle_;
        juce::Viewport viewport_;
        juce::Component content_;
        juce::TextButton close_{"Close"};
    };
    MapPanel mapPanel_{*this};
    // Live: footswitches, Setlist, Songs and the Performance page.
    LivePanel livePanel_{processor_, [this] { refreshFromProcessor(); }};
    ModelBrowser modelBrowser_{[this](const std::string &type) {
        const auto *node = shownNode(selected_);
        if (!node || node->typeId == type) return;
        if (type.rfind("file:", 0) == 0) { useFile(type.substr(5)); return; } // A User file.
        replaceAndSelect(selected_, type, {});
    }};
    // The Cab's and the NAM Amp's browser: Factory (the catalogue cabs) and User (the asset
    // library's files). Kind 0: NAM, 1: IR; -1: neither.
    static int shelfKind(const EditorNode &);
    static std::string shelfCurrent(const EditorNode &); // "file:" + its file, or its type.
    std::array<ModelCatalogue, 2> shelves_;
    std::array<std::deque<std::string>, 2> shelfText_; // What the shelves' entries point into.
    int shownShelf_{-1};
    void fillShelf(int kind);
    void openShelf(const EditorNode &);
    void useFile(const std::string &path);
    void importToShelf(int kind);
    void exportFromShelf(int kind);
    // A catalogue cab's microphone placement, beside its knobs.
    CabStageView cabStage_;
    std::string stageTarget_; // The module a canvas drag edits, from its gesture's begin to its end.
    juce::TextButton live_{"Live"};
    GlobalPanel globalPanel_{processor_, [this](const GlobalSettings &g) { applyDisplay(g); }};
    // A Parametric EQ's curve, beside its selected band's knobs; the module a curve drag edits
    // (from the first gesture's begin to the last one's end) and how many of its gestures are open.
    EqCurveView peqView_;
    std::string peqTarget_;
    int peqGestures_{};
    // Global EQ: the panel over the window, and the card in an OUT marker's inspector.
    GlobalEqPanel globalEq_{GlobalEqPanel::Mode::overlay, processor_.isStandalone()};
    GlobalEqPanel globalEqCard_{GlobalEqPanel::Mode::card, processor_.isStandalone()};
    std::array<juce::TextButton, 2> outputTabs_{juce::TextButton{"Preset Output"}, juce::TextButton{"Global EQ (this machine)"}};
    // DI Audition (Tools): the strip over the bottom of the grid. Closing the window is its Reset.
    AuditionBar audition_{processor_};
  public:
    AuditionBar &auditionBar() noexcept { return audition_; }
  private:
    bool outputGlobal_{};
    void applyDisplay(const GlobalSettings &); // Window size (when it changed) and the appearance.
    int displayScale_{100};
    double tunerAt_{}; // When the top bar's tuner last read (the analysis takes a few ms).
    std::optional<std::uint32_t> tunerToggles_; // The processor's count last seen (a switch shows / hides the tuner).
    std::unique_ptr<PresetSaveForm> saveForm_;
    juce::String assetNote_;
    juce::String presetNote_;
    // The preset library folder this account chose last (a project does not
    // record it): reopened when this window's processor has none.
    juce::String rememberedLibrary_, chosenLibrary_;
    // The empty library position a blank preset was opened at, until saved.
    std::optional<std::uint32_t> blankSlot_;
    std::string blankRoot_; // The library blankSlot_ belongs to.
    bool libraryReopened_{};
    std::function<void()> setupCallback_;
    EditorState state_;
    MeterFrame meters_;
    std::uint64_t lastSequence_{};
    double lastCallbackMs_{};
    bool callbackFresh_{}, observedCallback_{}, gesture_{}, chooserActive_{}, closing_{}, presetDialogOpen_{};
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BesselEditor)
};
}

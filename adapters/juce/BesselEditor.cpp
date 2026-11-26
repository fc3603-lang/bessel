#include "BesselEditor.hpp"
#include "AssetLibrary.hpp"
#include "GlobalSetup.hpp"
#include "Appearance.hpp"
#include "bessel/application/graph_edit.hpp"
#include "bessel/modules/effects.hpp"
#include <cctype>
#include <regex>
#include <map>
#include <cmath>
#include <vector>

namespace bessel::desktop {
namespace {
// Colours by role from the appearance in use (they follow its changes: Global Setup > Display).
const Palette &pal = currentPalette();
const juce::Colour &paper = pal.background, &ink = pal.text, &line = pal.line, &accent = pal.accent;
// Levels are linear gains in the rig and decibels on screen. The bottom of
// the knob is silence.
const double levelFloorDb = -60, levelCeilingDb = 24;
double toDb(float linear) {
    const auto level = std::abs(static_cast<double>(linear));
    return level < 1e-3 ? levelFloorDb : juce::jlimit(levelFloorDb, levelCeilingDb, 20 * std::log10(level));
}
float toLinear(double db) { return db <= levelFloorDb ? 0.f : static_cast<float>(std::pow(10.0, db / 20)); }
juce::String levelText(double db) {
    return db <= levelFloorDb ? juce::String("-inf dB") : juce::String(db, 1) + " dB";
}
juce::String number(float value) { return levelText(toDb(value)); }
bool isLevel(const std::string &id) {
    for (std::int32_t pair = 0; pair < interfacePairs; ++pair)
        if (id == interfaceLevelId(true, pair) || id == interfaceLevelId(false, pair)) return true;
    return false;
}
bool isAmp(const std::string &type) { return type.rfind("amp.", 0) == 0; }
// File-backed impulse responses: the Cab and the IR Player both take a WAV file.
bool isCab(const std::string &type) { return type == "cab.ir" || type == "ir.player"; }
// Stable component IDs: the three original modules keep their established IDs.
juce::String moduleComponentId(const std::string &id) {
    if (id == "g") return "moduleGain";
    if (id == "amp") return "moduleAmp";
    if (id == "cab") return "moduleCab";
    return "module:" + juce::String(id);
}
juce::String moduleCaption(const std::string &type) {
    if (isAmp(type)) return "AMP";
    if (type == "ir.player") return "IR";
    if (isCab(type)) return "CAB";
    for (const auto &effect : bessel::effectTypes())
        if (effect.typeId == type) return juce::String(std::string(effect.caption));
    // "utility.gain" -> GAIN.
    return juce::String(type).fromFirstOccurrenceOf(".", false, false).toUpperCase().substring(0, 6);
}
juce::String moduleTitle(const EditorNode &node) { return editorModuleTitle(node.instanceId, node.typeId); }
juce::String parameterCaption(const std::string &id) { return editorParameterCaption(id); }
// Twelve columns between the IN and OUT markers.
constexpr float gridLeft = BesselEditor::gridLeft, gridStepX = BesselEditor::gridStepX,
                gridTop = BesselEditor::gridTop, gridStepY = BesselEditor::gridStepY;
// IN n / OUT n beside grid row n - 1; IN1 and OUT1 are the main bus.
constexpr float inputX = 46, outputX = 954;
juce::Point<float> markerPoint(bool input, std::int32_t pair) {
    return {input ? inputX : outputX, gridTop + static_cast<float>(pair) * gridStepY};
}
const juce::Point<float> inputPoint = markerPoint(true, 0), outputPoint = markerPoint(false, 0);
bool atInputMarker(juce::Point<float> p) { return p.x == inputX; }
bool atOutputMarker(juce::Point<float> p) { return p.x == outputX; }
struct Marker {
    bool input{};
    std::int32_t pair{};
    const EditorInterface &shown;
    // The endpoint a cable names at this marker (the one to add when absent).
    std::string endpoint() const { return shown.endpointId.empty() ? interfaceEndpointId(input, pair) : shown.endpointId; }
    juce::String title() const { return juce::String(input ? "IN" : "OUT") + juce::String(pair + 1); }
};
// The marker a node (endpoint, adaptor, level trim) or endpoint name stands at.
std::optional<Marker> markerOf(const EditorState &state, const std::string &id) {
    for (std::int32_t pair = 0; pair < interfacePairs; ++pair)
        for (const bool input : {true, false}) {
            const Marker marker{input, pair, (input ? state.inputs : state.outputs)[static_cast<std::size_t>(pair)]};
            const auto &members = marker.shown.members;
            if (id == marker.endpoint() || id == interfaceLevelId(input, pair) ||
                std::find(members.begin(), members.end(), id) != members.end())
                return marker;
        }
    return std::nullopt;
}
juce::String db(float value) {
    return value > 0 ? juce::String(juce::Decibels::gainToDecibels(value), 1) + " dBFS"
                     : juce::String("-inf dBFS");
}
}
BesselEditor::ModuleButton::ModuleButton(BesselEditor &owner, std::string id)
    : juce::Button(juce::String(id)), instanceId(std::move(id)), owner_(owner) {
    setComponentID(moduleComponentId(instanceId));
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(true);
}
void BesselEditor::ModuleButton::mouseDown(const juce::MouseEvent &event) {
    // A context click opens the module menu and is never a click or a drag.
    menuClick_ = event.mods.isPopupMenu();
    // The level trims in the IN / OUT markers are selected, nothing else:
    // no menu, no drag.
    const bool level = isLevel(instanceId);
    if (menuClick_) {
        if (isEnabled() && !level) owner_.showModuleMenu(instanceId);
        return;
    }
    if (isEnabled() && !level) owner_.beginDrag(*this);
    juce::Button::mouseDown(event);
}
void BesselEditor::ModuleButton::mouseDoubleClick(const juce::MouseEvent &event) {
    if (!isEnabled() || event.mods.isPopupMenu() || isLevel(instanceId)) return;
    // A shunt has no bypass: as on an empty cell, it offers a module to put
    // there, which keeps its cables.
    if (owner_.isShunt(instanceId)) owner_.showReplaceMenu(instanceId);
    else owner_.toggleBypass(instanceId);
}
void BesselEditor::ModuleButton::mouseDrag(const juce::MouseEvent &event) {
    if (menuClick_) return;
    juce::Button::mouseDrag(event);
    if (event.getDistanceFromDragStart() > 6)
        owner_.dragTo(*this, event.getEventRelativeTo(&owner_).getPosition());
}
void BesselEditor::ModuleButton::mouseUp(const juce::MouseEvent &event) {
    if (menuClick_) return;
    // A drop outside this button is not a click, so selection stays unchanged.
    owner_.endDrag(*this, event.getEventRelativeTo(&owner_).getPosition());
    juce::Button::mouseUp(event);
}
bool BesselEditor::ModuleButton::hitTest(int x, int y) {
    const auto area = getLocalBounds().toFloat().reduced(2);
    if (area.isEmpty()) return false;
    const auto dx = (x - area.getCentreX()) / (area.getWidth() * .5f);
    const auto dy = (y - area.getCentreY()) / (area.getHeight() * .5f);
    return dx * dx + dy * dy <= 1;
}
bool BesselEditor::ModuleButton::keyPressed(const juce::KeyPress &key) {
    // Handle a key routed to this focused component, never a global shortcut
    // shared by all modules (which could activate several or reach transport).
    if (isEnabled() && key.isKeyCode(juce::KeyPress::spaceKey) &&
        !key.getModifiers().isAnyModifierKeyDown()) {
        triggerClick();
        return true;
    }
    return juce::Button::keyPressed(key);
}
void BesselEditor::ModuleButton::paintButton(juce::Graphics &g, bool over, bool down) {
    const auto area = getLocalBounds().toFloat();
    if (owner_.isShunt(instanceId)) { // A shunt is a small dot on its cable.
        g.setColour(isEnabled() ? accent : accent.withAlpha(.45f));
        g.fillEllipse(area.withSizeKeepingCentre(12, 12));
        if (getToggleState() || hasKeyboardFocus(true) || over) {
            g.setColour(getToggleState() ? ink : accent);
            g.drawEllipse(area.withSizeKeepingCentre(22, 22), 2.f);
        }
        return;
    }
    // A bypassed module is dimmed: the signal passes it unchanged.
    const auto body = bypassed ? pal.bypassed : accent;
    g.setColour(isEnabled() ? down ? body.darker(.15f) : over ? body.brighter(.12f) : body
                            : body.withAlpha(.45f));
    g.fillEllipse(area.reduced(6));
    if (getToggleState() || hasKeyboardFocus(true) || over) {
        g.setColour(getToggleState() ? ink : accent);
        g.drawEllipse(area.reduced(2), hasKeyboardFocus(true) ? 3.f : 2.f);
    }
    g.setColour((bypassed ? pal.onBypassed : pal.onAccent).withAlpha(isEnabled() ? 1.0f : .6f));
    g.setFont(juce::FontOptions(juce::jlimit(9.f, 12.f, getWidth() * .18f), juce::Font::bold));
    g.drawText(getButtonText(), area.reduced(5), juce::Justification::centred);
}
BesselEditor::BesselEditor(BesselProcessor &processor)
    : AudioProcessorEditor(processor), processor_(processor) {
    { // The tuner's settings are this user's (Global Setup), the same in every window.
        const auto global = GlobalSetup().read();
        processor_.setTunerReference(global.tunerReference);
        processor_.setTunerMutes(global.tunerMutes);
        displayScale_ = global.displayScale;
        smallTunerOn_ = global.smallTuner;
        useAppearance(global);
        shownAppearance_ = global.appearance;
    }
    applyPalette(look_, pal);
    paletteSeen_ = appearanceGeneration();
    setLookAndFeel(&look_);
    // JUCE V2::createSliderTextBox copies explicit slider colours into its Label
    // and TextEditor. Set them on the slider before creating its text box.
    gain_.setColour(juce::Slider::textBoxTextColourId, ink);
    gain_.setColour(juce::Slider::textBoxBackgroundColourId, pal.field);
    gain_.setColour(juce::Slider::textBoxOutlineColourId, line);
    gain_.setComponentID("gain");
    gain_.setName("Level");
    gain_.setRange(levelFloorDb, levelCeilingDb, 0);
    gain_.textFromValueFunction = [](double value) { return levelText(value); };
    gain_.valueFromTextFunction = [](const juce::String &text) {
        return text.trim().startsWithIgnoreCase("-inf") ? levelFloorDb : text.getDoubleValue();
    };
    gain_.setSliderStyle(juce::Slider::RotaryVerticalDrag);
    gain_.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 110, 26);
    for (auto *child : gain_.getChildren())
        if (auto *label = dynamic_cast<juce::Label *>(child)) {
            label->setColour(juce::Label::textColourId, ink);
            label->setColour(juce::Label::textWhenEditingColourId, ink);
            label->setColour(juce::TextEditor::textColourId, ink);
            label->setColour(juce::TextEditor::backgroundColourId, pal.field);
        }
    gain_.setDoubleClickReturnValue(true, 0);
    gain_.setTooltip("Level in dB: 0 dB leaves the signal as it is, the bottom is silence. "
                     "Drag, use arrow keys, enter a value or double-click for 0 dB.");
    gain_.onDragStart = [this] {
        if (gain_.isEnabled() && !gesture_ && selected_ == inputLevelId) {
            processor_.getParameters()[0]->beginChangeGesture();
            gesture_ = true;
        }
    };
    gain_.onDragEnd = [this] {
        if (gesture_) {
            processor_.getParameters()[0]->endChangeGesture();
            gesture_ = false;
            refreshFromProcessor();
        }
    };
    gain_.onValueChange = [this] { sendGain(); };
    inspectorTitle_.setComponentID("moduleInspectorTitle");
    // Text only: it spans the inspector header and must not take clicks meant
    // for controls placed on it (the model selector).
    inspectorTitle_.setInterceptsMouseClicks(false, false);
    swapPrev_.setComponentID("swapPrev");
    swapNext_.setComponentID("swapNext");
    swapPrev_.setTooltip("Swap this module with the one before it in the signal path");
    swapNext_.setTooltip("Swap this module with the one after it in the signal path");
    undo_.setComponentID("undo");
    redo_.setComponentID("redo");
    undo_.setTooltip("Undo the last change to the signal routing (Cmd/Ctrl+Z)");
    redo_.setTooltip("Redo the change that was undone (Shift+Cmd/Ctrl+Z)");
    for (std::size_t i = 0; i < scenes_.size(); ++i) {
        auto &button = scenes_[i];
        button.setButtonText(juce::String(static_cast<int>(i) + 1));
        button.setComponentID("scene" + juce::String(static_cast<int>(i) + 1));
        button.setTooltip("Scene " + juce::String(static_cast<int>(i) + 1) +
                          ": its own setting of every switch and knob. Changes belong to the Scene they are made in.");
        button.onClick = [this, i] { requestScene(static_cast<std::uint32_t>(i)); };
        addAndMakeVisible(button);
    }
    undo_.onClick = [this] { requestUndo(false); };
    redo_.onClick = [this] { requestUndo(true); };
    swapPrev_.onClick = [this] { swapSelected(-1); };
    swapNext_.onClick = [this] { swapSelected(1); };
    for (std::size_t m = 0; m < menus_.size(); ++m) {
        menus_[m].setButtonText(menuNames[m]);
        menus_[m].setComponentID("menu" + juce::String(menuNames[m]));
        menus_[m].onClick = [this, m] { showMenu(m); };
        addAndMakeVisible(menus_[m]);
    }
    tap_.setEnabled(false);
    tap_.setTooltip("Available in a future editor update");
    pagePrev_.setComponentID("pagePrev");
    pageNext_.setComponentID("pageNext");
    pageLabel_.setComponentID("pageLabel");
    pageLabel_.setJustificationType(juce::Justification::centred);
    pagePrev_.setTooltip("Previous page of this module's controls");
    pageNext_.setTooltip("Next page of this module's controls");
    const auto flip = [this](int by) {
        knobPage_ = static_cast<std::size_t>(std::max(0, static_cast<int>(knobPage_) + by));
        learning_.reset(); // Learn was for a knob of the other page.
        refreshFromProcessor();
    };
    pagePrev_.onClick = [flip] { flip(-1); };
    pageNext_.onClick = [flip] { flip(1); };
    for (auto *c : std::initializer_list<juce::Component *>{&pagePrev_, &pageLabel_, &pageNext_}) addChildComponent(c);
    midi_.setComponentID("midi");
    midi_.setTooltip("Control Map: the MIDI controls mapped to this rig's knobs");
    midi_.onClick = [this] { toggleMapPanel(); };
    live_.setComponentID("live");
    live_.setTooltip("Live: footswitches, Setlists and Songs, and the Performance page");
    live_.onClick = [this] { toggleLivePanel(); };
    addAndMakeVisible(live_);
    addChildComponent(livePanel_);
    addChildComponent(globalPanel_);
    smallTuner_.setComponentID("smallTuner");
    smallTuner_.setJustificationType(juce::Justification::centred);
    smallTuner_.setTooltip("What the tuner hears (Global Setup > Display)");
    addChildComponent(smallTuner_);
    tuner_.setComponentID("tuner");
    tuner_.setClickingTogglesState(true);
    tuner_.setTooltip("Show the tuner: the pitch of the main input, before any processing");
    tuner_.onClick = [this] { showTuner(tuner_.getToggleState()); };
    tunerOverlay_.setComponentID("tunerOverlay");
    tunerOverlay_.setAlwaysOnTop(true); // Module buttons added later go beneath it.
    addChildComponent(tunerOverlay_);
    addChildComponent(savePanel_);
    addChildComponent(mapPanel_);
    tunerOverlay_.sync();
    for (auto *handle : {&cableOut_, &cableIn_}) {
        handle->setClickingTogglesState(false);
        addChildComponent(*handle);
    }
    cableOut_.setComponentID("cableOut");
    cableIn_.setComponentID("cableIn");
    cableOut_.setTooltip("Draw a cable from this module (click its end: a module, an empty cell or OUT)");
    cableIn_.setTooltip("Draw a cable into this module (click its start: a module or IN)");
    cableOut_.onClick = [this] { startCable(true); };
    cableIn_.onClick = [this] { startCable(false); };
    library_.setComponentID("presetLibrary");
    preset_.setComponentID("presetSelector");
    save_.setComponentID("presetSave");
    saveAs_.setComponentID("presetSaveAs");
    presetState_.setComponentID("presetState");
    library_.onClick = [this] { chooseLibrary(); };
    preset_.onClick = [this] { showPresets(); };
    save_.onClick = [this] { savePreset(); };
    saveAs_.onClick = [this] { showSaveAs(); };
    selectAmp_.setComponentID("selectAmp");
    selectCab_.setComponentID("selectCab");
    removeAmp_.setComponentID("removeAmp");
    removeCab_.setComponentID("removeCab");
    selectAmp_.onClick = [this] { chooseAsset(true); };
    selectCab_.onClick = [this] { chooseAsset(false); };
    micB_.setComponentID("micB");
    micB_.onClick = [this] { chooseMicB(); };
    for (std::size_t b = 0; b < looper_.size(); ++b) {
        static constexpr std::array<const char *, 5> ids{"record", "play", "overdub", "undo", "stop"};
        looper_[b].setComponentID(juce::String("looper_") + ids[b]);
        looper_[b].onClick = [this, b] {
            const std::string id = ids[b];
            if (processor_.requestEditorParameter(selected_, id, 1))
                releases_.push_back({selected_, id, processor_.processedBlocks()});
        };
        addChildComponent(looper_[b]);
    }
    for (std::size_t b = 0; b < channels_.size(); ++b) {
        channels_[b].setComponentID("channel_" + juce::String(static_cast<int>(b)));
        channels_[b].setClickingTogglesState(false);
        channels_[b].setTooltip("Select this Channel of the module for the shown Scene");
        channels_[b].onClick = [this, b] {
            if (state_.editToken && processor_.requestEditorChannel(selected_, static_cast<std::uint32_t>(b), *state_.editToken))
                refreshFromProcessor();
        };
        addChildComponent(channels_[b]);
    }
    analyser_.setAlwaysOnTop(true); // Module buttons added later stay beneath it.
    for (std::size_t b = 0; b < toneMatch_.size(); ++b) {
        static constexpr std::array<const char *, 3> ids{"capture_ref", "capture_local", "generate"};
        toneMatch_[b].setComponentID(juce::String("tonematch_") + ids[b]);
        toneMatch_[b].onClick = [this, b] {
            const std::string id = ids[b];
            if (b == 2) {
                assetNote_ = processor_.requestToneMatch(selected_) ? juce::String{} : juce::String(processor_.lastError());
                refreshFromProcessor();
            } else if (processor_.requestEditorParameter(selected_, id, 1))
                releases_.push_back({selected_, id, processor_.processedBlocks()});
        };
        addChildComponent(toneMatch_[b]);
    }
    spectrum_.setComponentID("spectrum");
    spectrum_.setTooltip("Show or hide this analyser's spectrum");
    spectrum_.onClick = [this] {
        analyser_.show(analyser_.shown() == selected_ ? std::string{} : selected_);
        resized();
    };
    addChildComponent(analyser_);
    model_.setComponentID("moduleModel");
    model_.setTooltip("The model of this module. Choosing another replaces it in place; "
                      "the new model starts from its own default settings.");
    model_.onChange = [this] {
        const auto *node = shownNode(selected_);
        const auto index = model_.getSelectedItemIndex();
        if (!node || index < 0 || index >= static_cast<int>(modelTypes_.size()) ||
            modelTypes_[static_cast<std::size_t>(index)] == node->typeId) return;
        replaceAndSelect(selected_, modelTypes_[static_cast<std::size_t>(index)], {});
    };
    addChildComponent(model_);
    bypass_.setComponentID("moduleBypass");
    bypass_.onClick = [this] {
        processor_.requestEditorParameter(selected_, "bypass", bypass_.getToggleState() ? 1.f : 0.f);
        refreshFromProcessor();
    };
    removeModule_.setComponentID("removeModule");
    removeModule_.onClick = [this] {
        // A selected Merge stands for its parallel path.
        const bool junction = !shownNode(selected_) && inspected(selected_);
        requestGraphEdit({junction ? EditorGraphEdit::Kind::unbranch : EditorGraphEdit::Kind::remove,
                          selected_, {}, -1, {}, {}});
    };
    for (std::size_t i = 0; i < knobCount; ++i) {
        auto &knob = knobs_[i];
        knob.setSliderStyle(juce::Slider::RotaryVerticalDrag);
        knob.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 96, 20);
        knob.setColour(juce::Slider::textBoxTextColourId, ink);
        knob.setColour(juce::Slider::textBoxBackgroundColourId, pal.field);
        knob.setColour(juce::Slider::textBoxOutlineColourId, line);
        knob.onValueChange = [this, i] {
            // Sent as a request; the shown value follows the processor readback.
            if (!knobIds_[i].empty())
                processor_.requestEditorParameter(knobsTarget_, knobIds_[i],
                                                  static_cast<float>(knobs_[i].getValue()));
        };
        knob.onDragStart = [this, i] {
            if (!knobIds_[i].empty()) processor_.editorParameterGesture(knobsTarget_, knobIds_[i], true);
        };
        knob.onDragEnd = [this, i] { processor_.editorParameterGesture(knobsTarget_, knobIds_[i], false); };
        addChildComponent(knob);
        auto &automate = automate_[i];
        automate.onClick = [this, i] {
            if (knobIds_[i].empty()) return;
            processor_.requestEditorAutomation(knobsTarget_, knobIds_[i], !automate_[i].getToggleState());
            refreshFromProcessor();
        };
        addChildComponent(automate);
        auto &learn = learn_[i];
        learn.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff7a5a2f));
        learn.setColour(juce::TextButton::textColourOnId, juce::Colour(0xffffffff));
        learn.onClick = [this, i] { learnClicked(i); };
        addChildComponent(learn);
    }
    addChildComponent(bypass_);
    addChildComponent(removeModule_);
    removeAmp_.onClick = [this] { removeModule(true); };
    removeCab_.onClick = [this] { removeModule(false); };
    ampFile_.setComponentID("ampFile");
    cabFile_.setComponentID("cabFile");
    assetState_.setComponentID("assetState");
    for (auto *component : std::initializer_list<juce::Component *>{
             &gain_, &tap_, &tuner_, &midi_, &save_, &saveAs_,
             &stateLabel_, &meterIn_, &meterOut_, &setupNote_,
             &selectAmp_, &selectCab_, &removeAmp_, &removeCab_, &micB_, &spectrum_, &ampFile_, &cabFile_, &assetState_,
             &library_, &preset_, &presetState_, &inspectorTitle_, &swapPrev_, &swapNext_,
             &undo_, &redo_})
        addAndMakeVisible(component);
    for (auto *label : {&stateLabel_, &meterIn_, &meterOut_, &setupNote_, &ampFile_, &cabFile_, &assetState_, &presetState_}) {
        label->setFont(juce::FontOptions(13.0f));
    }
    presetState_.setFont(juce::FontOptions(11.0f));
    meterIn_.setFont(juce::FontOptions(11.0f));
    meterOut_.setFont(juce::FontOptions(11.0f));
    inspectorTitle_.setFont(juce::FontOptions(17.0f, juce::Font::bold));
    stateLabel_.setComponentID("gainState");
    meterIn_.setComponentID("inputMeter");
    meterOut_.setComponentID("outputMeter");
    setupNote_.setColour(juce::Label::backgroundColourId, pal.field);
    setupNote_.setVisible(false);
    setResizable(true, true);
    setResizeLimits(600, 600, 1800, 1300);
    setSize(1000 * displayScale_ / 100, 760 * displayScale_ / 100); // Global Setup > Display.
    // An existing snapshot has no timestamp. Only a block observed advancing
    // during this editor's lifetime can establish a fresh meter reading.
    lastSequence_ = processor_.readMeters().sequence;
    state_.contended = true; // Nothing read yet: show the first reading, busy or not.
    rememberedLibrary_ = AssetLibrary().presetLibrary();
    refreshFromProcessor();
    startTimerHz(30);
}
BesselEditor::~BesselEditor() {
    closing_ = true;
    stopTimer();
    sendReleases(true); // A button pressed just before closing is not left held.
    processor_.setTunerShown(false); // A closed window never leaves the output muted.
    chooser_.reset();
    savePanel_.close(false);
    saveForm_.reset();
    if (gesture_) processor_.getParameters()[0]->endChangeGesture();
    setLookAndFeel(nullptr);
}
void BesselEditor::setGlobalSetupCallback(std::function<void()> callback) {
    setupCallback_ = std::move(callback);
}
void BesselEditor::requestAssets(std::string amp, std::string cab) {
    const auto current = processor_.readEditorState();
    if (!current.assetEditingAvailable || chooserActive_ || presetDialogOpen_) {
        assetNote_ = "Processor busy or rig changed. Try again when ready.";
    } else {
        assetNote_ = processor_.requestEditorAssets(std::move(amp), std::move(cab))
            ? juce::String{} : juce::String("Asset request was not accepted. Current chain preserved.");
    }
    refreshFromProcessor();
}
void BesselEditor::chooseAsset(bool amp) {
    const auto current = processor_.readEditorState();
    if (chooserActive_ || presetDialogOpen_ || !current.assetEditingAvailable || (amp && !current.namAvailable)) return;
    // The selected NAM / Cab module gets the file and keeps its identity;
    // with none selected the top-bar button adds the rig's own one.
    const auto *selected = shownNode(selected_);
    const bool onModule = selected && (amp ? isAmp(selected->typeId) : isCab(selected->typeId));
    const auto id = onModule ? selected_ : std::string{};
    const auto path = onModule ? selected->assetPath : amp ? current.ampPath : current.cabPath;
    // The rig as shown when the menu opened: a restore or preset load while
    // it (or the file dialog) is open makes the pick go nowhere.
    const auto token = current.editToken;
    pickAsset(amp, amp ? selectAmp_ : selectCab_, path,
        [safe = juce::Component::SafePointer<BesselEditor>(this), amp, id, token](std::string file) {
            if (!safe) return;
            const auto now = safe->processor_.readEditorState();
            if (!id.empty()) {
                const bool accepted = token && safe->processor_.requestEditorModuleAsset(id, file, *token);
                safe->assetNote_ = accepted ? juce::String{} : juce::String("Processor busy or rig changed. Try again when ready.");
                safe->refreshFromProcessor();
            } else {
                safe->requestAssets(amp ? file : now.ampPath, amp ? now.cabPath : file);
            }
        });
}
// A pressed button's release, once the processor has run a block since the press (the press
// and its release must not reach the engine together, or the press is lost). One the
// processor cannot take now stays for the next refresh; closing the editor sends them all.
void BesselEditor::sendReleases(bool now) {
    std::erase_if(releases_, [&](const Release &r) {
        if (!now && processor_.processedBlocks() < r.pressedAt + 2) return false;
        // Sent, or its module is gone: done.
        return processor_.requestEditorParameter(r.module, r.button, 0) || now || !shownNode(r.module);
    });
}
AnalyserSettings BesselEditor::analyserSettings() const {
    AnalyserSettings settings;
    const auto *node = shownNode(analyser_.shown());
    if (!node) return settings;
    for (const auto &p : node->parameters) {
        if (p.id == "channel") settings.channel = static_cast<int>(p.value);
        else if (p.id == "axis") settings.linear = p.value != 0;
        else if (p.id == "floor") settings.floorDb = p.value;
        else if (p.id == "average") settings.averageMs = p.value;
        else if (p.id == "hold") settings.hold = static_cast<int>(p.value);
    }
    return settings;
}
void BesselEditor::chooseMicB() {
    const auto current = processor_.readEditorState();
    const auto *selected = shownNode(selected_);
    if (chooserActive_ || presetDialogOpen_ || !current.assetEditingAvailable || !selected || selected->typeId != "cab.ir") return;
    const auto id = selected_;
    const auto token = current.editToken;
    pickAsset(false, micB_, selected->assetPathB,
        [safe = juce::Component::SafePointer<BesselEditor>(this), id, token](std::string file) {
            if (!safe) return;
            const bool accepted = token && safe->processor_.requestEditorModuleAsset(id, file, *token, true);
            safe->assetNote_ = accepted ? juce::String{} : juce::String("Processor busy or rig changed. Try again when ready.");
            safe->refreshFromProcessor();
        }, true);
}
void BesselEditor::pickAsset(bool amp, juce::Component &near, const std::string &current,
                             std::function<void(std::string)> then, bool allowNone) {
    if (chooserActive_ || presetDialogOpen_) return;
    const auto kind = amp ? AssetLibrary::Kind::nam : AssetLibrary::Kind::ir;
    AssetLibrary library;
    const auto entries = library.entries(kind);
    const int addItem = AssetLibrary::capacity + 1, removeItem = AssetLibrary::capacity + 2,
              noneItem = AssetLibrary::capacity + 3;
    juce::PopupMenu menu;
    menu.addSectionHeader(amp ? "NAM library" : "IR library");
    if (entries.empty()) menu.addItem(-1, "Empty: add a file below", false);
    std::optional<int> currentNumber;
    for (const auto &entry : entries) {
        const bool here = juce::File(entry.path) == juce::File(juce::String(current)) && !current.empty();
        if (here) currentNumber = entry.number;
        menu.addItem(entry.number, juce::String(entry.number).paddedLeft('0', 3) + "  " + entry.name +
                                       (entry.exists() ? "" : "  (file missing)"),
                     entry.exists(), here);
    }
    menu.addSeparator();
    menu.addItem(addItem, amp ? "Add a NAM file to the library..." : "Add an IR file to the library...");
    if (currentNumber) menu.addItem(removeItem, "Remove " + juce::String(*currentNumber).paddedLeft('0', 3) + " from the library");
    if (allowNone && !current.empty()) menu.addItem(noneItem, "No microphone B");
    // The file dialog opens where the current file is.
    const auto start = current.empty() || !juce::File::isAbsolutePath(juce::String(current))
        ? juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
        : juce::File(juce::String(current)).getParentDirectory();
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&near),
        [safe = juce::Component::SafePointer<BesselEditor>(this), amp, kind, entries, currentNumber, addItem, removeItem, noneItem,
         start, then = std::move(then)](int result) mutable {
            if (!safe || safe->closing_ || result < 1) return;
            if (result == noneItem) { then(""); return; }
            if (result == removeItem) {
                // Only the list entry goes: the file and the rigs using it stay.
                AssetLibrary().remove(kind, *currentNumber);
                return;
            }
            if (result != addItem) {
                for (const auto &entry : entries)
                    if (entry.number == result) then(entry.path.toStdString());
                return;
            }
            safe->chooser_ = std::make_unique<juce::FileChooser>(amp ? "Add a NAM file to the library" : "Add an IR file to the library",
                start, amp ? "*.nam" : "*.wav");
            safe->chooserActive_ = true;
            safe->refreshFromProcessor();
            safe->chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                [safe, kind, then = std::move(then)](const juce::FileChooser &chooser) {
                    if (!safe || safe->closing_) return;
                    safe->chooserActive_ = false;
                    const auto file = chooser.getResult();
                    if (file.getFullPathName().isEmpty()) { safe->refreshFromProcessor(); return; }
                    const bool kept = AssetLibrary().store(kind, file).has_value();
                    then(file.getFullPathName().toStdString());
                    if (safe && !kept) {
                        safe->assetNote_ = "The file is used, but the library could not keep it (full, unreadable or not writable).";
                        safe->refreshFromProcessor();
                    }
                });
        });
}
void BesselEditor::chooseLibrary() {
    // What is shown decides (a busy moment must not turn the click into
    // nothing); the processor refuses a request it cannot take now.
    const auto &current = state_;
    if (chooserActive_ || presetDialogOpen_) return;
    const auto initial = current.bankRoot.empty()
        ? juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
        : juce::File(juce::String(current.bankRoot));
    chooser_ = std::make_unique<juce::FileChooser>("Choose a BESSEL preset library folder", initial);
    chooserActive_ = true;
    refreshFromProcessor();
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
        [safe = juce::Component::SafePointer<BesselEditor>(this)](const juce::FileChooser &chooser) {
            if (!safe || safe->closing_) return;
            const auto root = chooser.getResult().getFullPathName();
            safe->chooserActive_ = false;
            if (root.isNotEmpty()) safe->openLibrary(root);
            safe->refreshFromProcessor();
        });
}
bool BesselEditor::openLibrary(const juce::String &root) {
    libraryReopened_ = true; // A choice made here wins over the remembered one.
    const bool accepted = processor_.requestEditorBank(root.toStdString());
    if (accepted) chosenLibrary_ = root;
    presetNote_ = accepted ? juce::String{} : juce::String("Library request was not accepted. Try again when ready.");
    return accepted;
}
void BesselEditor::showPresets() {
    const auto &current = state_; // As shown; see chooseLibrary.
    if (chooserActive_ || presetDialogOpen_) return;
    if (!current.bank) { chooseLibrary(); return; }
    // One flat menu in three columns of 40: no submenus, whose choices a host
    // may not pass back.
    juce::PopupMenu menu;
    menu.addItem(1001, "Choose library...");
    menu.addSeparator();
    for (std::uint32_t slot = 0; slot < presetBankSlotCount; ++slot) {
        if (slot > 0 && slot % 40 == 0) menu.addColumnBreak();
        const auto &entry = current.bank->slots[slot];
        const auto title = juce::String(slot + 1).paddedLeft('0', 3) + "  " +
            (entry ? juce::String(entry->name) : juce::String("Empty / Save here..."));
        menu.addItem(static_cast<int>(slot + 1), title, true, current.activePresetSlot == slot);
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&preset_),
        [safe = juce::Component::SafePointer<BesselEditor>(this), bank = current.bank,
         root = current.bankRoot](int result) {
            if (!safe || safe->closing_ || result == 0) return;
            if (result == 1001) { safe->chooseLibrary(); return; }
            if (result < 1 || result > static_cast<int>(presetBankSlotCount)) return;
            const auto slot = static_cast<std::uint32_t>(result - 1);
            if (safe->state_.bankRoot != root) {
                safe->presetNote_ = "Library changed. Open the preset list again.";
            } else if (!bank->slots[slot]) {
                safe->chooseEmptySlot(slot);
                return;
            } else {
                // A refusal says why; the current sound stays.
                std::string why;
                safe->presetNote_ = safe->processor_.requestEditorLoadPreset(slot, bank->slots[slot]->token, &why)
                    ? juce::String{} : "Preset not loaded: " + juce::String(why);
            }
            safe->refreshFromProcessor();
        });
}
// An empty position: start a new blank preset there, or save the current
// sound to it.
void BesselEditor::chooseEmptySlot(std::uint32_t slot) {
    const auto number = juce::String(slot + 1).paddedLeft('0', 3);
    juce::PopupMenu menu;
    menu.addItem(1, "New blank preset at " + number);
    menu.addItem(2, "Save the current sound to " + number + "...");
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&preset_),
        [safe = juce::Component::SafePointer<BesselEditor>(this), slot, root = state_.bankRoot](int result) {
            if (!safe || safe->closing_ || result == 0) return;
            const auto &bank = safe->state_.bank;
            if (safe->state_.bankRoot != root || !bank || bank->slots[slot]) {
                safe->presetNote_ = "Library changed. Open the preset list again.";
                safe->refreshFromProcessor();
                return;
            }
            if (result == 2) { safe->showSaveAs(slot); return; }
            std::string why;
            if (safe->processor_.requestEditorBlankRig(&why)) {
                safe->blankSlot_ = slot;
                safe->blankRoot_ = root;
                safe->presetNote_ = {};
            } else safe->presetNote_ = "Blank preset not opened: " + juce::String(why);
            safe->refreshFromProcessor();
        });
}
void BesselEditor::savePreset() {
    const auto current = processor_.readEditorState();
    // A blank preset opened at an empty position is saved there.
    if (!current.activePresetSlot && blankSlot_) { showSaveAs(*blankSlot_); return; }
    if (!current.activePresetSlot) { showSaveAs(); return; }
    presetNote_ = processor_.requestEditorSavePreset(*current.activePresetSlot,
        current.activePresetName, current.activePresetToken, true)
        ? juce::String{} : juce::String("Save was not accepted. Wait until the current sound is ready.");
    refreshFromProcessor();
}
void BesselEditor::showSaveAs(std::optional<std::uint32_t> selected) {
    const auto current = processor_.readEditorState();
    if (chooserActive_ || presetDialogOpen_ || current.editorBusy || current.pending || !current.bank) return;
    auto snapshot = processor_.captureEditorPresetSaveSnapshot();
    if (!snapshot) {
        presetNote_ = snapshot.diagnostics.empty() ? "Current sound is not ready to save."
            : juce::String(snapshot.diagnostics.front().message);
        refreshFromProcessor();
        return;
    }
    if (!selected) {
        selected = current.activePresetSlot.value_or(0);
        for (std::uint32_t i = 0; i < 120; ++i)
            if (!current.bank->slots[i]) { selected = i; break; }
    }
    savePanel_.close(false);
    saveForm_ = std::make_unique<PresetSaveForm>(current.bank,
        current.activePresetName.empty() ? "New Preset" : juce::String(current.activePresetName), *selected);
    presetDialogOpen_ = true;
    savePanel_.show(*saveForm_, [safe = juce::Component::SafePointer<BesselEditor>(this), bank = current.bank,
                                 root = current.bankRoot, sound = *snapshot.value](bool save) {
        if (!safe || safe->closing_) return;
        safe->presetDialogOpen_ = false;
        if (save && safe->saveForm_) {
            const auto slot = safe->saveForm_->selectedSlot();
            const auto name = safe->saveForm_->presetName();
            if (slot >= 120 || safe->processor_.readEditorState().bankRoot != root) {
                safe->presetNote_ = "Library changed. Open Save As again.";
            } else if (bank->slots[slot] && !safe->saveForm_->replaceApproved()) {
                safe->presetNote_ = "Existing position was preserved. Select Replace to overwrite it.";
            } else {
                const auto expected = bank->slots[slot] ? bank->slots[slot]->token : PresetSlotToken{};
                const bool accepted = safe->processor_.requestEditorSavePresetSnapshot(sound, slot,
                    name.toStdString(), expected, safe->saveForm_->replaceApproved());
                safe->presetNote_ = accepted ? juce::String{}
                    : juce::String("Save was not accepted. Wait until the current sound is ready.");
                // Another sound over a position Songs play: those sections now play it.
                const auto shown = safe->processor_.readEditorState();
                if (accepted && bank->slots[slot] && shown.performance)
                    if (const auto used = sectionsUsing(*shown.performance, slot); !used.empty()) {
                        juce::StringArray names;
                        for (const auto &u : used) names.add(juce::String(u));
                        safe->presetNote_ = "Position " + juce::String(slot + 1).paddedLeft('0', 3) +
                            " is played by Song sections; check them: " + names.joinIntoString(", ");
                    }
            }
        }
        safe->refreshFromProcessor();
    });
    refreshFromProcessor();
}
void BesselEditor::learnClicked(std::size_t knob) {
    const auto parameter = knobIds_[knob];
    if (parameter.empty() || knobsTarget_.empty()) return;
    if (learning_ && learning_->instance == knobsTarget_ && learning_->parameter == parameter) {
        learning_.reset(); // Cancelled: the earlier map, if any, stays.
        assetNote_ = "MIDI Learn cancelled";
        refreshFromProcessor();
        return;
    }
    if (learn_[knob].getToggleState()) { // Mapped: remove it.
        const auto current = processor_.readEditorState();
        if (current.editToken && processor_.requestEditorMidiMap(knobsTarget_, parameter, 0, 0, *current.editToken))
            assetNote_ = "MIDI map removed";
        refreshFromProcessor();
        return;
    }
    learning_ = Learning{knobsTarget_, parameter, processor_.lastMidiCc() >> 32};
    assetNote_ = "Move a MIDI control for " + parameterCaption(parameter) +
                 " now. Click the button again or press Esc to cancel.";
    refreshFromProcessor();
}
void BesselEditor::checkLearn() {
    if (!learning_) return;
    const auto heard = processor_.lastMidiCc();
    if (heard == 0 || (heard >> 32) == learning_->since) return;
    const auto key = static_cast<std::uint32_t>(heard & 0xffffffffu);
    const auto channel = (key - 1) / 128 + 1, controller = (key - 1) % 128;
    if (controller >= 120 || controller == 0 || controller == 32) return; // Not a control: keep waiting.
    const auto current = processor_.readEditorState();
    // Busy (another edit in hand): try again on the next tick.
    if (!current.editToken || current.editorBusy) return;
    if (learning_->macro) {
        if (!processor_.requestEditorMacroMidi(learning_->parameter, channel, controller, *current.editToken)) {
            if (processor_.readEditorState().editorBusy) return;
            assetNote_ = "That macro cannot take a MIDI control now";
        } else
            assetNote_ = "The macro follows MIDI CC " + juce::String(controller) + " on channel " +
                         juce::String(channel) + ". It takes over once it reaches the macro's position.";
        learning_.reset();
        return;
    }
    if (!processor_.requestEditorMidiMap(learning_->instance, learning_->parameter, channel, controller,
                                         *current.editToken)) {
        if (processor_.readEditorState().editorBusy) return;
        assetNote_ = "That parameter cannot take a MIDI control now";
        learning_.reset();
        return;
    }
    assetNote_ = parameterCaption(learning_->parameter) + " follows MIDI CC " + juce::String(controller) +
                 " on channel " + juce::String(channel) + ". It takes over once it reaches the knob's value.";
    learning_.reset();
}
BesselEditor::MapPanel::MapPanel(BesselEditor &owner) : owner_(owner) {
    setComponentID("controlMap");
    setAlwaysOnTop(true);
    setWantsKeyboardFocus(true);
    close_.setComponentID("controlMapClose");
    close_.onClick = [this] { setVisible(false); };
    addAndMakeVisible(close_);
    note_.setJustificationType(juce::Justification::topLeft);
    addAndMakeVisible(note_);
    macrosTitle_.setText("Macros: one knob or MIDI control moving several parameters, each between its own Min and Max",
                         juce::dontSendNotification);
    macrosTitle_.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    content_.addAndMakeVisible(macrosTitle_);
    modifiersTitle_.setText("Modifiers: an LFO, envelope follower or step sequencer moving parameters (not stored; "
                            "a knob edit is heard once the Modifier goes)",
                            juce::dontSendNotification);
    modifiersTitle_.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    content_.addAndMakeVisible(modifiersTitle_);
    sceneMidiTitle_.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    content_.addAndMakeVisible(sceneMidiTitle_);
    addProgram_.setComponentID("sceneMidiAddPc");
    addControl_.setComponentID("sceneMidiAddCc");
    resend_.setComponentID("sceneMidiResend");
    addProgram_.onClick = [this] {
        sendSceneMidi([](auto &list) { list.push_back({SceneMidiKind::programChange, 1, 0, 0}); });
        owner_.refreshFromProcessor();
    };
    addControl_.onClick = [this] {
        sendSceneMidi([](auto &list) { list.push_back({SceneMidiKind::controlChange, 1, 0, 0}); });
        owner_.refreshFromProcessor();
    };
    resend_.onClick = [this] {
        const auto current = owner_.processor_.readEditorState();
        if (current.editToken)
            owner_.processor_.requestEditorSceneMidiResend(resend_.getToggleState(), *current.editToken);
        owner_.refreshFromProcessor();
    };
    revert_.setComponentID("sceneRevert");
    revert_.setTooltip("On: coming back to a Scene recalls it as it was entered (its values and Channel "
                       "choices). Off: edits made in a Scene stay in it.");
    revert_.onClick = [this] {
        const auto current = owner_.processor_.readEditorState();
        if (current.editToken)
            owner_.processor_.requestEditorSceneRevert(revert_.getToggleState(), *current.editToken);
        owner_.refreshFromProcessor();
    };
    for (auto *c : std::initializer_list<juce::Component *>{&addProgram_, &addControl_, &resend_, &revert_})
        content_.addAndMakeVisible(*c);
    viewport_.setViewedComponent(&content_, false);
    viewport_.setScrollBarsShown(true, false);
    addAndMakeVisible(viewport_);
}
std::unique_ptr<BesselEditor::MapPanel::Range>
BesselEditor::MapPanel::makeRange(const juce::String &idSuffix, std::function<void(std::array<float, 3>)> send) {
    auto range = std::make_unique<Range>();
    range->send = std::move(send);
    static constexpr const char *ids[]{"mapMin:", "mapMax:", "mapCurve:"};
    static constexpr const char *tips[]{"The value at the control's heel (above Max reverses the control)",
                                        "The value at the control's toe",
                                        "Curve: 1 is straight; above 1 moves slowly at first"};
    auto *r = range.get(); // Owns the fields: their callbacks never outlive it.
    for (std::size_t k = 0; k < r->fields.size(); ++k) {
        auto field = std::make_unique<juce::TextEditor>();
        field->setComponentID(juce::String(ids[k]) + idSuffix);
        field->setTooltip(tips[k]);
        field->setJustification(juce::Justification::centredRight);
        field->setSelectAllWhenFocused(true);
        field->onReturnKey = [this, r] { commitRange(*r); };
        // Moving to another of the three fields sends nothing yet (Min = Max can be on the way
        // to a reversed range); leaving them or Return sends all three.
        field->onFocusLost = [this, r] {
            for (auto &f : r->fields)
                if (f->hasKeyboardFocus(false)) return;
            commitRange(*r);
        };
        field->onEscapeKey = [this, r] {
            for (auto &f : r->fields) f->setText({}, juce::dontSendNotification);
            r->shown = {};
            sync();
        };
        content_.addAndMakeVisible(*field);
        r->fields[k] = std::move(field);
    }
    return range;
}
void BesselEditor::MapPanel::showRange(Range &range, std::array<float, 3> values, bool enabled) {
    for (std::size_t k = 0; k < range.fields.size(); ++k) {
        auto &field = *range.fields[k];
        // Being typed: kept, and enabled (disabling takes the focus and the typed text).
        if (field.hasKeyboardFocus(false) && field.getText() != range.shown[k]) continue;
        field.setEnabled(enabled);
        // Three decimals at most, without trailing zeros; an unchanged field sends the applied
        // value itself, not this rounding.
        auto text = juce::String(values[k], 3);
        if (text.containsChar('.')) text = text.trimCharactersAtEnd("0").trimCharactersAtEnd(".");
        if (text == "-0") text = "0";
        if (field.getText() != text) field.setText(text, juce::dontSendNotification);
        range.shown[k] = text;
        range.applied[k] = values[k];
    }
}
void BesselEditor::MapPanel::commitRange(Range &range) {
    bool typed = false;
    for (std::size_t k = 0; k < range.fields.size(); ++k) typed = typed || range.fields[k]->getText() != range.shown[k];
    if (!typed) return;
    std::array<float, 3> values{};
    bool numbers = true;
    for (std::size_t k = 0; k < range.fields.size(); ++k) {
        const auto typedText = range.fields[k]->getText();
        if (typedText == range.shown[k]) {
            values[k] = range.applied[k];
            continue;
        }
        range.shown[k] = typedText; // Sent: the applied range replaces it from now on.
        // The whole text must be one number ("--3", "." or "1.2.3" are not), with a point
        // whatever the locale (JUCE's parser ignores it).
        static const std::regex number{R"([-+]?(\d+\.?\d*|\.\d+)([eE][-+]?\d+)?)"};
        const auto text = typedText.trim();
        numbers = numbers && std::regex_match(text.toStdString(), number);
        values[k] = text.getFloatValue();
    }
    // Refused (not a number, outside the parameter, Min = Max, Curve outside 0-64, or another
    // edit in hand): the applied range shows again.
    if (numbers) range.send(values);
    owner_.refreshFromProcessor();
}
void BesselEditor::MapPanel::sync() {
    struct Entry {
        std::string instance, parameter;
        juce::String key, text;
        int channel, controller;
        TakeoverPolicy takeover;
        std::array<float, 3> range;
    };
    std::vector<Entry> entries;
    const auto &state = owner_.state_;
    const bool editable = state.editToken.has_value() && !state.editorBusy;
    const auto add = [&](const std::string &instance, const std::string &typeId,
                         const std::vector<EditorParameter> &parameters) {
        for (const auto &parameter : parameters)
            if (parameter.midiChannel >= 0) {
                const auto key = "CC " + juce::String(parameter.midiController) + "  ch " +
                                 juce::String(parameter.midiChannel) + "   " + editorModuleTitle(instance, typeId) +
                                 "  " + editorParameterCaption(parameter.id);
                // A footswitch of the library takes this CC: the map is not in force.
                const bool footswitch = state.performance &&
                    switchForController(*state.performance, static_cast<std::uint32_t>(parameter.midiChannel),
                                        static_cast<std::uint32_t>(parameter.midiController));
                entries.push_back({instance, parameter.id, key + (footswitch ? "  (a footswitch's CC: not in force)" : ""),
                                   key + (footswitch ? "  (a footswitch's CC: not in force)"
                                                     : parameter.midiOwns ? "  (moving it)" : ""),
                                   parameter.midiChannel, parameter.midiController, parameter.midiTakeover,
                                   {parameter.midiMinimum, parameter.midiMaximum, parameter.midiCurve}});
            }
    };
    for (const auto &node : state.nodes) add(node.instanceId, node.typeId, node.parameters);
    for (const auto &junction : state.junctions)
        add(junction.instanceId, junction.split ? "utility.split" : "utility.merge", junction.parameters);
    for (const auto &marker : state.inputs) add(marker.endpointId, "utility.input", marker.parameters);
    bool same = entries.size() == rows_.size();
    for (std::size_t i = 0; same && i < entries.size(); ++i)
        same = rows_[i].instance == entries[i].instance && rows_[i].parameter == entries[i].parameter &&
               rows_[i].key == entries[i].key;
    if (!same) {
        rows_.clear();
        for (auto &entry : entries) {
            const auto suffix = juce::String(entry.instance) + ":" + juce::String(entry.parameter);
            Row row{entry.instance, entry.parameter, entry.key, std::make_unique<juce::Label>(),
                    std::make_unique<juce::ComboBox>(), std::make_unique<juce::TextButton>("Remove"), nullptr};
            row.text->setText(entry.text, juce::dontSendNotification);
            row.text->setComponentID("mapRow:" + suffix);
            // Item IDs are TakeoverPolicy + 1 (immediate, pickup, hold).
            row.takeover->addItem("Immediate", static_cast<int>(TakeoverPolicy::immediate) + 1);
            row.takeover->addItem("Pickup", static_cast<int>(TakeoverPolicy::pickup) + 1);
            row.takeover->addItem("Hold", static_cast<int>(TakeoverPolicy::hold) + 1);
            row.takeover->setSelectedId(static_cast<int>(entry.takeover) + 1, juce::dontSendNotification);
            row.takeover->setComponentID("takeover:" + suffix);
            row.takeover->setTooltip("Pickup: takes over once the control reaches the knob's value. Immediate: "
                                     "the knob jumps to the control. Hold: takes over when the control moves.");
            row.takeover->onChange = [this, instance = entry.instance, parameter = entry.parameter,
                                      channel = entry.channel, controller = entry.controller,
                                      box = row.takeover.get()] {
                const auto current = owner_.processor_.readEditorState();
                if (current.editToken)
                    owner_.processor_.requestEditorMidiMap(instance, parameter, static_cast<std::uint32_t>(channel),
                                                           static_cast<std::uint32_t>(controller), *current.editToken,
                                                           static_cast<TakeoverPolicy>(box->getSelectedId() - 1));
                owner_.refreshFromProcessor();
            };
            content_.addAndMakeVisible(*row.takeover);
            row.range = makeRange(suffix, [this, instance = entry.instance, parameter = entry.parameter](auto v) {
                const auto current = owner_.processor_.readEditorState();
                if (current.editToken)
                    owner_.processor_.requestEditorMidiRange(instance, parameter, v[0], v[1], v[2], *current.editToken);
            });
            row.remove->setComponentID("unmap:" + suffix);
            row.remove->onClick = [this, instance = entry.instance, parameter = entry.parameter] {
                const auto current = owner_.processor_.readEditorState();
                if (current.editToken)
                    owner_.processor_.requestEditorMidiMap(instance, parameter, 0, 0, *current.editToken);
                owner_.refreshFromProcessor();
            };
            content_.addAndMakeVisible(*row.text);
            content_.addAndMakeVisible(*row.remove);
            rows_.push_back(std::move(row));
        }
        resized();
    }
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        auto &row = rows_[i];
        if (row.text->getText() != entries[i].text) row.text->setText(entries[i].text, juce::dontSendNotification);
        row.remove->setEnabled(editable);
        row.takeover->setEnabled(editable);
        // Kept in place (never rebuilt from inside its own change); shows the applied choice
        // once the edit is in.
        if (editable)
            row.takeover->setSelectedId(static_cast<int>(entries[i].takeover) + 1, juce::dontSendNotification);
        showRange(*row.range, entries[i].range, editable);
    }
    syncMacros();
    syncModifiers();
    syncSceneMidi();
    note_.setText(!owner_.processor_.acceptsMidi()
        ? "This plug-in receives no MIDI. MIDI control works in the VST3, the Standalone and the "
          "MIDI-controlled AU (BESSEL Development MIDI). Macro knobs work here too."
        : entries.empty() ? "No MIDI maps yet. Click M beside a knob, then move a control on your controller."
                          : "A map takes over once the control reaches the knob's value (pickup); it is in "
                            "force in every Scene and saved with the preset. Min and Max are its values at "
                            "the control's two ends; Curve 1 is straight.",
                  juce::dontSendNotification);
}
void BesselEditor::MapPanel::addTarget(const std::string &macro, const ParameterAddress &address) {
    const auto current = owner_.processor_.readEditorState();
    if (!current.editToken) return;
    std::vector<BindingTarget> targets;
    for (const auto &m : current.macros)
        if (m.id == macro) targets = m.targets;
    // The whole range, straight.
    for (const auto &node : current.nodes)
        if (node.instanceId == address.instanceId)
            for (const auto &parameter : node.parameters)
                if (parameter.id == address.parameterId)
                    targets.push_back({address, parameter.minimum, parameter.maximum, 1});
    owner_.processor_.requestEditorMacro(macro, std::move(targets), *current.editToken);
}
void BesselEditor::MapPanel::syncMacros() {
    const auto &state = owner_.state_;
    const bool editable = state.editToken.has_value() && !state.editorBusy;
    std::vector<std::pair<ParameterAddress, juce::String>> candidates;
    for (const auto &node : state.nodes)
        for (const auto &parameter : node.parameters) {
            const ParameterAddress address{node.instanceId, parameter.id};
            bool taken = parameter.unit == "button" || parameter.unit == "curve" || parameter.midiChannel >= 0 ||
                         parameter.hostSlot >= 0; // The host's: a macro could never move it.
            for (const auto &macro : state.macros)
                for (const auto &t : macro.targets) taken |= t.address == address;
            for (const auto &m : state.modifiers) // A Modifier's.
                for (const auto &t : m.targets) taken |= t.address == address;
            if (!taken)
                candidates.emplace_back(address, editorModuleTitle(node.instanceId, node.typeId) + "  " +
                                                     editorParameterCaption(parameter.id));
        }
    const auto title = [&](const ParameterAddress &a) {
        for (const auto &node : state.nodes)
            if (node.instanceId == a.instanceId)
                return editorModuleTitle(node.instanceId, node.typeId) + "  " + editorParameterCaption(a.parameterId);
        return juce::String(a.instanceId + " " + a.parameterId);
    };
    // Rebuilt when a macro, a target, a MIDI map or the parameters it can take change.
    juce::String key;
    for (const auto &macro : state.macros) {
        key << macro.id << "|" << macro.midiChannel << ":" << macro.midiController << ":"
            << static_cast<int>(macro.midiTakeover) << "|";
        for (const auto &t : macro.targets) key << t.address.instanceId << "." << t.address.parameterId << ",";
        key << ";";
    }
    for (const auto &[address, text] : candidates) key << address.instanceId << "." << address.parameterId << ",";
    if (key != macroKey_ || !newMacro_) {
        macroKey_ = key;
        candidates_ = std::move(candidates);
        // Knob positions kept by macro (not running, the processor has none to give back).
        std::map<std::string, double> knobs;
        for (const auto &row : macros_) knobs[row.id] = row.knob->getValue();
        macros_.clear();
        for (const auto &macro : state.macros) {
            const juce::String id(macro.id);
            MacroRow row{macro.id, std::make_unique<juce::Label>(), std::make_unique<juce::Slider>(),
                         std::make_unique<juce::TextButton>(macro.midiChannel >= 0 ? "M" + juce::String(macro.midiController)
                                                                                   : juce::String("M")),
                         std::make_unique<juce::TextButton>("Remove"), {}, std::make_unique<juce::ComboBox>()};
            const auto name = macro.id.rfind("macro", 0) == 0 ? "Macro " + id.substring(5) : id;
            row.name->setText(name + (macro.midiChannel >= 0 ? "   CC " + juce::String(macro.midiController) + "  ch " +
                                                                   juce::String(macro.midiChannel)
                                                             : juce::String()),
                              juce::dontSendNotification);
            row.name->setComponentID("macroName:" + id);
            row.knob->setComponentID("macroKnob:" + id);
            row.knob->setSliderStyle(juce::Slider::LinearHorizontal);
            row.knob->setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
            row.knob->setRange(0, 1);
            row.knob->setValue(macro.hasPosition ? macro.position : knobs.count(macro.id) ? knobs[macro.id] : 0,
                               juce::dontSendNotification);
            row.knob->setTooltip("Moves every target of the macro at once");
            row.knob->onValueChange = [this, id = macro.id, knob = row.knob.get()] {
                if (!owner_.processor_.requestEditorMacroPosition(id, static_cast<float>(knob->getValue())))
                    owner_.assetNote_ = "The macro cannot move now: one of its parameters is automated by the "
                                        "host or held by its MIDI control";
            };
            row.takeover = std::make_unique<juce::ComboBox>();
            row.takeover->setComponentID("macroTakeover:" + id);
            row.takeover->addItem("Immediate", static_cast<int>(TakeoverPolicy::immediate) + 1);
            row.takeover->addItem("Pickup", static_cast<int>(TakeoverPolicy::pickup) + 1);
            row.takeover->addItem("Hold", static_cast<int>(TakeoverPolicy::hold) + 1);
            row.takeover->setSelectedId(static_cast<int>(macro.midiTakeover) + 1, juce::dontSendNotification);
            row.takeover->setEnabled(macro.midiChannel >= 0);
            row.takeover->setTooltip("How the macro's MIDI control takes the macro over: Pickup once it reaches the "
                                     "macro's position, Immediate at once, Hold once it moves");
            row.takeover->onChange = [this, id = macro.id, channel = macro.midiChannel, controller = macro.midiController,
                                      box = row.takeover.get()] {
                const auto current = owner_.processor_.readEditorState();
                if (current.editToken && channel >= 0)
                    owner_.processor_.requestEditorMacroMidi(id, static_cast<std::uint32_t>(channel),
                                                             static_cast<std::uint32_t>(controller), *current.editToken,
                                                             static_cast<TakeoverPolicy>(box->getSelectedId() - 1));
                owner_.refreshFromProcessor();
            };
            content_.addAndMakeVisible(*row.takeover);
            row.learn->setComponentID("macroLearn:" + id);
            row.learn->setClickingTogglesState(false);
            row.learn->setToggleState(macro.midiChannel >= 0, juce::dontSendNotification);
            row.learn->setTooltip("MIDI Learn: click, then move a control (click again or Esc to cancel); "
                                  "when mapped, a click removes the map");
            row.learn->onClick = [this, id = macro.id, mapped = macro.midiChannel >= 0] {
                auto &o = owner_;
                if (o.learning_ && o.learning_->macro && o.learning_->parameter == id) {
                    o.learning_.reset();
                    o.assetNote_ = "MIDI Learn cancelled";
                } else if (mapped) {
                    const auto current = o.processor_.readEditorState();
                    if (current.editToken && o.processor_.requestEditorMacroMidi(id, 0, 0, *current.editToken))
                        o.assetNote_ = "MIDI map removed";
                } else {
                    o.learning_ = Learning{{}, id, o.processor_.lastMidiCc() >> 32, true};
                    o.assetNote_ = "Move a MIDI control for the macro now. Click M again or press Esc to cancel.";
                }
                o.refreshFromProcessor();
            };
            row.remove->setComponentID("macroRemove:" + id);
            row.remove->onClick = [this, id = macro.id] {
                const auto current = owner_.processor_.readEditorState();
                if (current.editToken) owner_.processor_.requestEditorMacro(id, {}, *current.editToken);
                owner_.refreshFromProcessor();
            };
            for (const auto &t : macro.targets) {
                const auto suffix = id + ":" + juce::String(t.address.instanceId) + ":" + juce::String(t.address.parameterId);
                MacroTarget target{t.address, std::make_unique<juce::Label>(), nullptr,
                                   std::make_unique<juce::TextButton>("Remove")};
                target.text->setText("      " + title(t.address), juce::dontSendNotification);
                target.range = makeRange(suffix, [this, id = macro.id, address = t.address](auto v) {
                    const auto current = owner_.processor_.readEditorState();
                    if (!current.editToken) return;
                    for (const auto &m : current.macros)
                        if (m.id == id) {
                            auto targets = m.targets;
                            for (auto &x : targets)
                                if (x.address == address) {
                                    x.minimum = v[0];
                                    x.maximum = v[1];
                                    x.curveExponent = v[2];
                                }
                            owner_.processor_.requestEditorMacro(id, std::move(targets), *current.editToken);
                        }
                });
                target.remove->setComponentID("macroTargetRemove:" + suffix);
                target.remove->onClick = [this, id = macro.id, address = t.address] {
                    const auto current = owner_.processor_.readEditorState();
                    if (!current.editToken) return;
                    for (const auto &m : current.macros)
                        if (m.id == id) {
                            auto targets = m.targets;
                            std::erase_if(targets, [&](const BindingTarget &x) { return x.address == address; });
                            owner_.processor_.requestEditorMacro(id, std::move(targets), *current.editToken);
                        }
                    owner_.refreshFromProcessor();
                };
                content_.addAndMakeVisible(*target.text);
                content_.addAndMakeVisible(*target.remove);
                row.targets.push_back(std::move(target));
            }
            row.add->setComponentID("macroAdd:" + id);
            row.add->setTextWhenNothingSelected("Add a parameter...");
            for (std::size_t i = 0; i < candidates_.size(); ++i)
                row.add->addItem(candidates_[i].second, static_cast<int>(i) + 1);
            row.add->onChange = [this, id = macro.id, box = row.add.get()] {
                const auto i = box->getSelectedId() - 1;
                if (i >= 0 && static_cast<std::size_t>(i) < candidates_.size()) addTarget(id, candidates_[static_cast<std::size_t>(i)].first);
                owner_.refreshFromProcessor();
            };
            for (auto *c : std::initializer_list<juce::Component *>{row.name.get(), row.knob.get(), row.learn.get(),
                                                                  row.remove.get(), row.add.get()})
                content_.addAndMakeVisible(*c);
            macros_.push_back(std::move(row));
        }
        newMacro_ = std::make_unique<juce::ComboBox>();
        newMacro_->setComponentID("macroNew");
        newMacro_->setTextWhenNothingSelected("New macro: pick its first parameter...");
        for (std::size_t i = 0; i < candidates_.size(); ++i)
            newMacro_->addItem(candidates_[i].second, static_cast<int>(i) + 1);
        newMacro_->onChange = [this] {
            const auto i = newMacro_->getSelectedId() - 1;
            if (i < 0 || static_cast<std::size_t>(i) >= candidates_.size()) return;
            // The first free "macroN".
            std::string id;
            for (int n = 1; id.empty(); ++n) {
                const auto candidate = "macro" + std::to_string(n);
                if (std::none_of(owner_.state_.macros.begin(), owner_.state_.macros.end(),
                                 [&](const EditorMacro &m) { return m.id == candidate; }))
                    id = candidate;
            }
            addTarget(id, candidates_[static_cast<std::size_t>(i)].first);
            owner_.refreshFromProcessor();
        };
        content_.addAndMakeVisible(*newMacro_);
        resized();
    }
    for (std::size_t m = 0; m < macros_.size() && m < state.macros.size(); ++m) {
        auto &row = macros_[m];
        const auto &macro = state.macros[m];
        if (macro.hasPosition && !row.knob->isMouseButtonDown())
            row.knob->setValue(macro.position, juce::dontSendNotification);
        row.learn->setButtonText(owner_.learning_ && owner_.learning_->macro && owner_.learning_->parameter == row.id
                                     ? juce::String("...")
                                     : macro.midiChannel >= 0 ? "M" + juce::String(macro.midiController) : juce::String("M"));
        row.learn->setVisible(owner_.processor_.acceptsMidi());
        row.learn->setEnabled(editable);
        row.remove->setEnabled(editable);
        row.add->setEnabled(editable && !candidates_.empty());
        for (std::size_t t = 0; t < row.targets.size() && t < macro.targets.size(); ++t) {
            const auto &target = macro.targets[t];
            row.targets[t].remove->setEnabled(editable);
            showRange(*row.targets[t].range, {target.minimum, target.maximum, target.curveExponent}, editable);
        }
    }
    newMacro_->setEnabled(editable && !candidates_.empty());
}
namespace {
// The Modifier settings typed as numbers, by Setting::which.
constexpr const char *modifierSettingNames[]{"Rate Hz", "Phase", "Attack ms", "Release ms", "Sens dB", "Damp ms", "Steps"};
constexpr const char *modifierSettingTips[]{
    "Cycles (LFO) or steps (sequencer) per second, 0-100; used when Division is Free",
    "The LFO's start phase in degrees, 0-359",
    "How fast the envelope rises, 0-5000 ms",
    "How fast the envelope falls, 0-5000 ms",
    "Raises (or lowers) the input level the envelope hears, -48 to +48 dB",
    "Smooths the Modifier's jumps, 0-5000 ms",
    "The sequencer's steps, 1-16 values 0-1 separated by commas"};
juce::String settingText(const ModifierDefinition &m, int which) {
    const auto number = [](float v) {
        auto text = juce::String(v, 3);
        if (text.containsChar('.')) text = text.trimCharactersAtEnd("0").trimCharactersAtEnd(".");
        return text == "-0" ? juce::String("0") : text;
    };
    switch (which) {
    case 0: return number(m.rateHz);
    case 1: return number(m.phaseDegrees);
    case 2: return number(m.attackMs);
    case 3: return number(m.releaseMs);
    case 4: return number(m.sensitivityDb);
    case 5: return number(m.dampingMs);
    default: {
        juce::StringArray steps;
        for (const float step : m.steps) steps.add(number(step));
        return steps.joinIntoString(", ");
    }
    }
}
bool settingShown(ModifierKind kind, int which) {
    switch (kind) {
    case ModifierKind::lfo: return which == 0 || which == 1 || which == 5;
    case ModifierKind::envelope: return which >= 2 && which <= 5;
    case ModifierKind::sequencer: return which == 0 || which == 5 || which == 6;
    }
    return false;
}
} // namespace
void BesselEditor::MapPanel::sendModifier(const std::string &id, const std::function<void(ModifierDefinition &)> &change) {
    const auto current = owner_.processor_.readEditorState();
    if (!current.editToken) return;
    for (auto m : current.modifiers)
        if (m.id == id) {
            change(m);
            owner_.processor_.requestEditorModifier(std::move(m), *current.editToken);
        }
}
void BesselEditor::MapPanel::commitSetting(ModifierRow &row, Setting &setting) {
    const auto typed = setting.field->getText();
    if (typed == setting.shown) return;
    setting.shown = typed; // Sent: the applied value replaces it from now on.
    static const std::regex number{R"([-+]?(\d+\.?\d*|\.\d+)([eE][-+]?\d+)?)"};
    std::vector<float> values;
    bool numbers = true;
    for (const auto &part : juce::StringArray::fromTokens(typed, ",", "")) {
        const auto text = part.trim();
        numbers = numbers && std::regex_match(text.toStdString(), number);
        values.push_back(text.getFloatValue());
    }
    if (numbers && !values.empty() && (setting.which == 6 || values.size() == 1))
        sendModifier(row.id, [&](ModifierDefinition &m) {
            switch (setting.which) {
            case 0: m.rateHz = values[0]; break;
            case 1: m.phaseDegrees = values[0]; break;
            case 2: m.attackMs = values[0]; break;
            case 3: m.releaseMs = values[0]; break;
            case 4: m.sensitivityDb = values[0]; break;
            case 5: m.dampingMs = values[0]; break;
            default: m.steps = values;
            }
        });
    // Refused (not a number, out of range, or another edit in hand): the applied value again.
    owner_.refreshFromProcessor();
}
void BesselEditor::MapPanel::syncModifiers() {
    const auto &state = owner_.state_;
    const bool editable = state.editToken.has_value() && !state.editorBusy;
    std::vector<std::pair<ParameterAddress, juce::String>> candidates;
    for (const auto &node : state.nodes)
        for (const auto &parameter : node.parameters) {
            const ParameterAddress address{node.instanceId, parameter.id};
            bool taken = !parameter.smoothed || parameter.unit == "button" || parameter.unit == "curve" ||
                         parameter.midiChannel >= 0 || parameter.hostSlot >= 0;
            for (const auto &macro : state.macros)
                for (const auto &t : macro.targets) taken |= t.address == address;
            for (const auto &m : state.modifiers)
                for (const auto &t : m.targets) taken |= t.address == address;
            if (!taken)
                candidates.emplace_back(address, editorModuleTitle(node.instanceId, node.typeId) + "  " +
                                                     editorParameterCaption(parameter.id));
        }
    const auto title = [&](const ParameterAddress &a) {
        for (const auto &node : state.nodes)
            if (node.instanceId == a.instanceId)
                return editorModuleTitle(node.instanceId, node.typeId) + "  " + editorParameterCaption(a.parameterId);
        return juce::String(a.instanceId + " " + a.parameterId);
    };
    juce::String key;
    for (const auto &m : state.modifiers) {
        key << m.id << "|" << static_cast<int>(m.kind) << "|";
        for (const auto &t : m.targets) key << t.address.instanceId << "." << t.address.parameterId << ",";
        key << ";";
    }
    for (const auto &[address, text] : candidates) key << address.instanceId << "." << address.parameterId << ",";
    if (key != modifierKey_ || !newModifier_) {
        modifierKey_ = key;
        modifierCandidates_ = std::move(candidates);
        modifiers_.clear();
        const auto divisions = effectParameterChoices("delay.digital", "division");
        for (const auto &m : state.modifiers) {
            const juce::String id(m.id);
            ModifierRow row{m.id, std::make_unique<juce::Label>(), std::make_unique<juce::ComboBox>(),
                            std::make_unique<juce::ComboBox>(), std::make_unique<juce::ComboBox>(), {},
                            std::make_unique<juce::TextButton>("Remove"), {}, std::make_unique<juce::ComboBox>()};
            const auto digits = id.retainCharacters("0123456789");
            row.name->setText((m.kind == ModifierKind::lfo ? "LFO " : m.kind == ModifierKind::envelope ? "Envelope "
                                                                                                         : "Sequencer ") +
                                  digits,
                              juce::dontSendNotification);
            row.kind->setComponentID("modifierKind:" + id);
            row.kind->addItemList({"LFO", "Envelope", "Sequencer"}, 1);
            row.kind->setSelectedId(static_cast<int>(m.kind) + 1, juce::dontSendNotification);
            row.kind->onChange = [this, id = m.id, box = row.kind.get()] {
                const auto kind = static_cast<ModifierKind>(box->getSelectedId() - 1);
                sendModifier(id, [kind](ModifierDefinition &d) {
                    d.kind = kind;
                    if (kind == ModifierKind::sequencer && d.steps.empty()) d.steps = {0, .5f, 1, .5f};
                });
                owner_.refreshFromProcessor();
            };
            row.shape->setComponentID("modifierShape:" + id);
            row.shape->addItemList({"Sine", "Triangle", "Square", "Saw up", "Sample and hold"}, 1);
            row.shape->onChange = [this, id = m.id, box = row.shape.get()] {
                const auto shape = static_cast<std::uint32_t>(box->getSelectedId() - 1);
                sendModifier(id, [shape](ModifierDefinition &d) { d.shape = shape; });
                owner_.refreshFromProcessor();
            };
            row.division->setComponentID("modifierDivision:" + id);
            row.division->setTooltip("Free: the rate in Hz; else one cycle or step lasts this note at the host's tempo");
            row.division->addItem("Free", 1);
            for (std::size_t i = 0; i < divisions.size(); ++i)
                row.division->addItem(juce::String(std::string(divisions[i])), static_cast<int>(i) + 2);
            row.division->onChange = [this, id = m.id, box = row.division.get()] {
                const auto division = static_cast<std::uint32_t>(box->getSelectedId() - 1);
                sendModifier(id, [division](ModifierDefinition &d) { d.division = division; });
                owner_.refreshFromProcessor();
            };
            for (int which = 0; which < 7; ++which) {
                if (!settingShown(m.kind, which)) continue;
                Setting setting{std::make_unique<juce::TextEditor>(), {}, which};
                setting.field->setComponentID(juce::String("modifierSetting") + juce::String(which) + ":" + id);
                setting.field->setTooltip(juce::String(modifierSettingNames[which]) + ": " + modifierSettingTips[which]);
                setting.field->setTextToShowWhenEmpty(modifierSettingNames[which], pal.muted);
                setting.field->setJustification(juce::Justification::centredRight);
                setting.field->setSelectAllWhenFocused(true);
                content_.addAndMakeVisible(*setting.field);
                row.settings.push_back(std::move(setting));
            }
            row.remove->setComponentID("modifierRemove:" + id);
            row.remove->onClick = [this, id = m.id] {
                sendModifier(id, [](ModifierDefinition &d) { d.targets.clear(); });
                owner_.refreshFromProcessor();
            };
            for (const auto &t : m.targets) {
                const auto suffix = id + ":" + juce::String(t.address.instanceId) + ":" + juce::String(t.address.parameterId);
                MacroTarget target{t.address, std::make_unique<juce::Label>(), nullptr,
                                   std::make_unique<juce::TextButton>("Remove")};
                target.text->setText("      " + title(t.address), juce::dontSendNotification);
                target.range = makeRange(suffix, [this, id = m.id, address = t.address](auto v) {
                    sendModifier(id, [&](ModifierDefinition &d) {
                        for (auto &x : d.targets)
                            if (x.address == address) {
                                x.minimum = v[0];
                                x.maximum = v[1];
                                x.curveExponent = v[2];
                            }
                    });
                });
                target.remove->setComponentID("modifierTargetRemove:" + suffix);
                target.remove->onClick = [this, id = m.id, address = t.address] {
                    sendModifier(id, [&](ModifierDefinition &d) {
                        std::erase_if(d.targets, [&](const BindingTarget &x) { return x.address == address; });
                    });
                    owner_.refreshFromProcessor();
                };
                content_.addAndMakeVisible(*target.text);
                content_.addAndMakeVisible(*target.remove);
                row.targets.push_back(std::move(target));
            }
            row.add->setComponentID("modifierAdd:" + id);
            row.add->setTextWhenNothingSelected("Add a parameter...");
            for (std::size_t i = 0; i < modifierCandidates_.size(); ++i)
                row.add->addItem(modifierCandidates_[i].second, static_cast<int>(i) + 1);
            row.add->onChange = [this, id = m.id, box = row.add.get()] {
                const auto i = box->getSelectedId() - 1;
                if (i >= 0 && static_cast<std::size_t>(i) < modifierCandidates_.size()) {
                    const auto address = modifierCandidates_[static_cast<std::size_t>(i)].first;
                    for (const auto &node : owner_.state_.nodes)
                        for (const auto &parameter : node.parameters)
                            if (ParameterAddress{node.instanceId, parameter.id} == address)
                                sendModifier(id, [&](ModifierDefinition &d) {
                                    d.targets.push_back({address, parameter.minimum, parameter.maximum, 1});
                                });
                }
                owner_.refreshFromProcessor();
            };
            for (auto *c : std::initializer_list<juce::Component *>{row.name.get(), row.kind.get(), row.shape.get(),
                                                                  row.division.get(), row.remove.get(), row.add.get()})
                content_.addAndMakeVisible(*c);
            row.shape->setVisible(m.kind == ModifierKind::lfo);
            row.division->setVisible(m.kind != ModifierKind::envelope);
            modifiers_.push_back(std::move(row));
        }
        // Each setting field sends on Return or on leaving it (rows are rebuilt only on a key change).
        for (auto &row : modifiers_)
            for (auto &setting : row.settings) {
                auto *r = &row;
                auto *s = &setting;
                setting.field->onReturnKey = [this, r, s] { commitSetting(*r, *s); };
                setting.field->onFocusLost = [this, r, s] { commitSetting(*r, *s); };
                setting.field->onEscapeKey = [this, s] {
                    s->shown = {};
                    s->field->setText({}, juce::dontSendNotification);
                    sync();
                };
            }
        newModifier_ = std::make_unique<juce::ComboBox>();
        newModifier_->setComponentID("modifierNew");
        newModifier_->setTextWhenNothingSelected("New Modifier (LFO): pick its first parameter...");
        for (std::size_t i = 0; i < modifierCandidates_.size(); ++i)
            newModifier_->addItem(modifierCandidates_[i].second, static_cast<int>(i) + 1);
        newModifier_->onChange = [this] {
            const auto i = newModifier_->getSelectedId() - 1;
            if (i < 0 || static_cast<std::size_t>(i) >= modifierCandidates_.size()) return;
            const auto address = modifierCandidates_[static_cast<std::size_t>(i)].first;
            const auto current = owner_.processor_.readEditorState();
            if (!current.editToken) return;
            ModifierDefinition m;
            for (int n = 1; m.id.empty(); ++n) {
                const auto candidate = "modifier" + std::to_string(n);
                if (std::none_of(current.modifiers.begin(), current.modifiers.end(),
                                 [&](const ModifierDefinition &d) { return d.id == candidate; }))
                    m.id = candidate;
            }
            for (const auto &node : current.nodes)
                for (const auto &parameter : node.parameters)
                    if (ParameterAddress{node.instanceId, parameter.id} == address)
                        m.targets.push_back({address, parameter.minimum, parameter.maximum, 1});
            owner_.processor_.requestEditorModifier(std::move(m), *current.editToken);
            owner_.refreshFromProcessor();
        };
        content_.addAndMakeVisible(*newModifier_);
        resized();
    }
    // Settings, shape and division shown as applied (a field being typed in is kept).
    for (std::size_t i = 0; i < modifiers_.size() && i < state.modifiers.size(); ++i) {
        auto &row = modifiers_[i];
        const auto &m = state.modifiers[i];
        row.kind->setEnabled(editable);
        row.shape->setEnabled(editable);
        row.division->setEnabled(editable);
        row.remove->setEnabled(editable);
        row.add->setEnabled(editable && !modifierCandidates_.empty());
        if (editable) {
            row.shape->setSelectedId(static_cast<int>(m.shape) + 1, juce::dontSendNotification);
            row.division->setSelectedId(static_cast<int>(m.division) + 1, juce::dontSendNotification);
        }
        for (auto &setting : row.settings) {
            auto &field = *setting.field;
            if (field.hasKeyboardFocus(false) && field.getText() != setting.shown) continue;
            field.setEnabled(editable);
            const auto text = settingText(m, setting.which);
            if (field.getText() != text) field.setText(text, juce::dontSendNotification);
            setting.shown = text;
        }
        for (std::size_t t = 0; t < row.targets.size() && t < m.targets.size(); ++t) {
            row.targets[t].remove->setEnabled(editable);
            showRange(*row.targets[t].range, {m.targets[t].minimum, m.targets[t].maximum, m.targets[t].curveExponent},
                      editable);
        }
    }
    newModifier_->setEnabled(editable && !modifierCandidates_.empty());
}
void BesselEditor::MapPanel::sendSceneMidi(const std::function<void(std::vector<SceneMidiMessage> &)> &change) {
    // The Scene the rows belong to, even if another one is in force by now.
    const auto current = owner_.processor_.readEditorState();
    const auto scene = sceneMidiScene_;
    if (!current.editToken || scene < 0 || static_cast<std::size_t>(scene) >= current.sceneMidi.size()) return;
    auto messages = current.sceneMidi[static_cast<std::size_t>(scene)];
    change(messages);
    owner_.processor_.requestEditorSceneMidi(static_cast<std::uint32_t>(scene), std::move(messages), *current.editToken);
}
void BesselEditor::MapPanel::syncSceneMidi() {
    const auto &state = owner_.state_;
    const bool editable = state.editToken.has_value() && !state.editorBusy;
    const bool scenes = state.scenesEnabled && state.scene >= 0 &&
                        static_cast<std::size_t>(state.scene) < state.sceneMidi.size();
    const auto &messages = scenes ? state.sceneMidi[static_cast<std::size_t>(state.scene)]
                                  : std::vector<SceneMidiMessage>{};
    sceneMidiTitle_.setText(!scenes ? "Scene MIDI: turn Scenes on to send MIDI messages when a Scene is entered"
                                    : "Scene MIDI: sent in this order when Scene " + juce::String(state.scene + 1) +
                                          " is entered (Program Changes counted from 0)",
                            juce::dontSendNotification);
    juce::String key;
    key << (scenes ? state.scene : -1) << ":";
    for (const auto &m : messages) key << static_cast<int>(m.kind) << ",";
    if (key != sceneMidiKey_) {
        sceneMidiKey_ = key;
        sceneMidiScene_ = scenes ? state.scene : -1;
        sceneMidi_.clear();
        for (std::size_t i = 0; i < messages.size(); ++i) {
            MidiRow row{std::make_unique<juce::ComboBox>(), {}, {}, std::make_unique<juce::TextButton>("Remove")};
            const auto index = juce::String(static_cast<int>(i));
            row.kind->setComponentID("sceneMidiKind:" + index);
            row.kind->addItemList({"Program Change", "Control Change"}, 1);
            row.kind->setSelectedId(static_cast<int>(messages[i].kind) + 1, juce::dontSendNotification);
            row.kind->onChange = [this, i, box = row.kind.get()] {
                const auto kind = static_cast<SceneMidiKind>(box->getSelectedId() - 1);
                sendSceneMidi([&](auto &list) { if (i < list.size()) list[i].kind = kind; });
                owner_.refreshFromProcessor();
            };
            static constexpr const char *names[]{"Channel", "Number", "Value"};
            static constexpr const char *tips[]{"MIDI channel, 1-16 (the receiving device's)",
                                                "Program 0-127, or the controller number 0-127",
                                                "The controller's value, 0-127"};
            for (std::size_t k = 0; k < row.fields.size(); ++k) {
                auto field = std::make_unique<juce::TextEditor>();
                field->setComponentID(juce::String("sceneMidi") + names[k] + ":" + index);
                field->setTooltip(tips[k]);
                field->setTextToShowWhenEmpty(names[k], pal.muted);
                field->setJustification(juce::Justification::centredRight);
                field->setSelectAllWhenFocused(true);
                content_.addAndMakeVisible(*field);
                row.fields[k] = std::move(field);
            }
            row.remove->setComponentID("sceneMidiRemove:" + index);
            row.remove->onClick = [this, i] {
                sendSceneMidi([&](auto &list) { if (i < list.size()) list.erase(list.begin() + static_cast<std::ptrdiff_t>(i)); });
                owner_.refreshFromProcessor();
            };
            content_.addAndMakeVisible(*row.kind);
            content_.addAndMakeVisible(*row.remove);
            sceneMidi_.push_back(std::move(row));
        }
        for (std::size_t i = 0; i < sceneMidi_.size(); ++i)
            for (std::size_t k = 0; k < 3; ++k) {
                auto *row = &sceneMidi_[i];
                const auto commit = [this, row, i, k] {
                    const auto typed = row->fields[k]->getText();
                    if (typed == row->shown[k]) return;
                    row->shown[k] = typed;
                    const auto text = typed.trim();
                    if (text.isNotEmpty() && text.containsOnly("0123456789") && text.length() <= 3) {
                        const auto v = static_cast<std::uint32_t>(text.getIntValue());
                        sendSceneMidi([&](auto &list) {
                            if (i >= list.size()) return;
                            (k == 0 ? list[i].channel : k == 1 ? list[i].number : list[i].value) = v;
                        });
                    }
                    owner_.refreshFromProcessor(); // Refused: the applied value again.
                };
                row->fields[k]->onReturnKey = commit;
                row->fields[k]->onFocusLost = commit;
            }
        resized();
    }
    for (std::size_t i = 0; i < sceneMidi_.size() && i < messages.size(); ++i) {
        auto &row = sceneMidi_[i];
        const auto &m = messages[i];
        row.kind->setEnabled(editable);
        row.remove->setEnabled(editable);
        if (editable) row.kind->setSelectedId(static_cast<int>(m.kind) + 1, juce::dontSendNotification);
        const std::array<std::uint32_t, 3> values{m.channel, m.number, m.value};
        for (std::size_t k = 0; k < 3; ++k) {
            auto &field = *row.fields[k];
            field.setVisible(k < 2 || m.kind == SceneMidiKind::controlChange);
            if (field.hasKeyboardFocus(false) && field.getText() != row.shown[k]) continue;
            field.setEnabled(editable);
            const auto text = juce::String(values[k]);
            if (field.getText() != text) field.setText(text, juce::dontSendNotification);
            row.shown[k] = text;
        }
    }
    const bool room = scenes && editable && messages.size() < maxSceneMidiMessages;
    addProgram_.setEnabled(room);
    addControl_.setEnabled(room);
    resend_.setEnabled(editable);
    resend_.setToggleState(state.sceneMidiResend, juce::dontSendNotification);
    revert_.setEnabled(editable && scenes);
    revert_.setToggleState(state.sceneRevert, juce::dontSendNotification);
}
juce::Rectangle<int> BesselEditor::MapPanel::panel() const {
    return getLocalBounds().withSizeKeepingCentre(juce::jmin(getWidth() - 20, 780), juce::jmin(getHeight() - 20, 560));
}
void BesselEditor::MapPanel::paint(juce::Graphics &g) {
    g.fillAll(juce::Colours::black.withAlpha(.45f));
    const auto area = panel().toFloat();
    g.setColour(pal.panel);
    g.fillRoundedRectangle(area, 8);
    g.setColour(line);
    g.drawRoundedRectangle(area, 8, 1);
    g.setColour(ink);
    g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
    g.drawText("Control Map", area.reduced(20, 14).removeFromTop(26), juce::Justification::centredLeft);
}
void BesselEditor::MapPanel::resized() {
    auto area = panel().reduced(20, 14);
    area.removeFromTop(34);
    close_.setBounds(area.removeFromBottom(32).removeFromRight(100));
    note_.setBounds(area.removeFromTop(44));
    viewport_.setBounds(area);
    const int width = area.getWidth() - viewport_.getScrollBarThickness();
    juce::Rectangle<int> lines{0, 0, width, 100000};
    const auto ranged = [&](juce::Rectangle<int> &line, Range &range) {
        for (auto k = range.fields.size(); k-- > 0;) range.fields[k]->setBounds(line.removeFromRight(64).reduced(3, 2));
    };
    for (auto &row : rows_) {
        auto line = lines.removeFromTop(28);
        row.remove->setBounds(line.removeFromRight(90).reduced(0, 2));
        row.takeover->setBounds(line.removeFromRight(110).reduced(4, 2));
        ranged(line, *row.range);
        row.text->setBounds(line);
    }
    lines.removeFromTop(10);
    macrosTitle_.setBounds(lines.removeFromTop(24));
    for (auto &row : macros_) {
        auto line = lines.removeFromTop(30);
        row.remove->setBounds(line.removeFromRight(90).reduced(0, 3));
        row.learn->setBounds(line.removeFromRight(56).reduced(4, 3));
        row.takeover->setBounds(line.removeFromRight(110).reduced(4, 3));
        row.knob->setBounds(line.removeFromRight(juce::jmax(120, width / 3)).reduced(4, 3));
        row.name->setBounds(line);
        for (auto &target : row.targets) {
            auto t = lines.removeFromTop(28);
            target.remove->setBounds(t.removeFromRight(90).reduced(0, 2));
            t.removeFromRight(110);
            ranged(t, *target.range);
            target.text->setBounds(t);
        }
        row.add->setBounds(lines.removeFromTop(28).withTrimmedLeft(30).withWidth(juce::jmin(width - 30, 320)).reduced(0, 2));
        lines.removeFromTop(6);
    }
    if (newMacro_) newMacro_->setBounds(lines.removeFromTop(30).withWidth(juce::jmin(width, 360)).reduced(0, 3));
    lines.removeFromTop(10);
    modifiersTitle_.setBounds(lines.removeFromTop(24));
    for (auto &row : modifiers_) {
        auto line = lines.removeFromTop(30);
        row.remove->setBounds(line.removeFromRight(90).reduced(0, 3));
        row.name->setBounds(line.removeFromLeft(110));
        row.kind->setBounds(line.removeFromLeft(110).reduced(2, 3));
        if (row.shape->isVisible()) row.shape->setBounds(line.removeFromLeft(130).reduced(2, 3));
        if (row.division->isVisible()) row.division->setBounds(line.removeFromLeft(110).reduced(2, 3));
        auto settings = lines.removeFromTop(28).withTrimmedLeft(30);
        for (auto &setting : row.settings)
            setting.field->setBounds(settings.removeFromLeft(setting.which == 6 ? 200 : 90).reduced(2, 2));
        for (auto &target : row.targets) {
            auto t = lines.removeFromTop(28);
            target.remove->setBounds(t.removeFromRight(90).reduced(0, 2));
            t.removeFromRight(110);
            ranged(t, *target.range);
            target.text->setBounds(t);
        }
        row.add->setBounds(lines.removeFromTop(28).withTrimmedLeft(30).withWidth(juce::jmin(width - 30, 320)).reduced(0, 2));
        lines.removeFromTop(6);
    }
    if (newModifier_) newModifier_->setBounds(lines.removeFromTop(30).withWidth(juce::jmin(width, 380)).reduced(0, 3));
    lines.removeFromTop(10);
    sceneMidiTitle_.setBounds(lines.removeFromTop(24));
    for (auto &row : sceneMidi_) {
        auto line = lines.removeFromTop(28);
        row.remove->setBounds(line.removeFromRight(90).reduced(0, 2));
        row.kind->setBounds(line.removeFromLeft(160).reduced(2, 2));
        for (auto &field : row.fields) field->setBounds(line.removeFromLeft(80).reduced(2, 2));
    }
    {
        auto line = lines.removeFromTop(30);
        addProgram_.setBounds(line.removeFromLeft(90).reduced(2, 3));
        addControl_.setBounds(line.removeFromLeft(90).reduced(2, 3));
        resend_.setBounds(line.reduced(6, 3));
    }
    revert_.setBounds(lines.removeFromTop(30).reduced(2, 3));
    content_.setSize(width, lines.getY() + 4);
}
bool BesselEditor::MapPanel::keyPressed(const juce::KeyPress &key) {
    if (key != juce::KeyPress::escapeKey) return false;
    setVisible(false);
    return true;
}
BesselEditor::SavePanel::SavePanel() {
    setComponentID("presetDialog");
    setAlwaysOnTop(true);
    setWantsKeyboardFocus(true);
    save_.setComponentID("presetConfirm");
    cancel_.setComponentID("presetCancel");
    save_.onClick = [this] { close(true); };
    cancel_.onClick = [this] { close(false); };
    addAndMakeVisible(save_);
    addAndMakeVisible(cancel_);
}
void BesselEditor::SavePanel::show(PresetSaveForm &form, std::function<void(bool)> done) {
    form_ = &form;
    done_ = std::move(done);
    addAndMakeVisible(form);
    setVisible(true);
    toFront(false);
    resized();
    form.focusName();
    form.onSubmit = [this] { close(true); };
    form.onCancel = [this] { close(false); };
}
void BesselEditor::SavePanel::close(bool save) {
    if (!isVisible() && !done_) return;
    setVisible(false);
    if (form_) {
        form_->onSubmit = form_->onCancel = nullptr;
        removeChildComponent(form_);
        form_ = nullptr;
    }
    // The form stays alive (the editor owns it) until done has read it.
    if (auto done = std::exchange(done_, nullptr)) done(save);
}
juce::Rectangle<int> BesselEditor::SavePanel::panel() const {
    return getLocalBounds().withSizeKeepingCentre(480, 230);
}
void BesselEditor::SavePanel::paint(juce::Graphics &g) {
    g.fillAll(juce::Colours::black.withAlpha(.45f));
    const auto area = panel().toFloat();
    g.setColour(pal.panel);
    g.fillRoundedRectangle(area, 8);
    g.setColour(line);
    g.drawRoundedRectangle(area, 8, 1);
    g.setColour(ink);
    g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
    g.drawText("Save Preset As", area.reduced(20, 14).removeFromTop(26), juce::Justification::centredLeft);
}
void BesselEditor::SavePanel::resized() {
    auto area = panel().reduced(20, 14);
    area.removeFromTop(34);
    auto buttons = area.removeFromBottom(32);
    cancel_.setBounds(buttons.removeFromRight(100));
    buttons.removeFromRight(10);
    save_.setBounds(buttons.removeFromRight(100));
    if (form_) form_->setBounds(area);
}
bool BesselEditor::SavePanel::keyPressed(const juce::KeyPress &key) {
    if (key == juce::KeyPress::escapeKey) { close(false); return true; }
    if (key == juce::KeyPress::returnKey) { close(true); return true; }
    return true; // The editor's own shortcuts wait while the panel is open.
}
void BesselEditor::sendGain() {
    // A queued UI notification may arrive after the rig has changed.
    const auto current = processor_.readEditorState();
    if (!gain_.isEnabled() || !current.supportedGain) {
        refreshFromProcessor();
        return;
    }
    const auto linear = toLinear(gain_.getValue());
    if (isLevel(selected_) && selected_ != inputLevelId) {
        processor_.requestEditorParameter(selected_, "gain", linear);
        refreshFromProcessor();
        return;
    }
    auto *parameter = processor_.getParameters()[0];
    if (!gesture_) parameter->beginChangeGesture();
    parameter->setValueNotifyingHost((linear + 16) / 32);
    if (!gesture_) parameter->endChangeGesture();
    refreshFromProcessor();
}
const EditorNode *BesselEditor::shownNode(std::string_view id) const {
    for (const auto &node : state_.nodes)
        if (node.instanceId == id) return &node;
    return nullptr;
}
const EditorNode *BesselEditor::inspected(std::string_view id) const {
    if (const auto *node = shownNode(id)) return node;
    // A Merge is inspected like a module (its two levels) without being one.
    for (const auto &node : junctionNodes_)
        if (node.instanceId == id) return &node;
    return nullptr;
}
BesselEditor::ModuleButton &BesselEditor::moduleButton(const std::string &id) {
    for (auto &button : modules_)
        if (button->instanceId == id) return *button;
    auto &button = *modules_.emplace_back(std::make_unique<ModuleButton>(*this, id));
    button.onClick = [this, id] { selectModule(id); };
    addChildComponent(button);
    return button;
}
void BesselEditor::syncModuleButtons() {
    // Gain / NAM / Cab buttons always exist (hidden while absent); every other
    // module of the shown rig gets a button for exactly as long as it exists.
    std::erase_if(modules_, [this](const std::unique_ptr<ModuleButton> &button) {
        const auto &id = button->instanceId;
        return id != "g" && id != "amp" && id != "cab" && !shownNode(id) && id != dragId_;
    });
    for (const auto *id : {"g", "amp", "cab"}) moduleButton(id);
    for (const auto &node : state_.nodes) moduleButton(node.instanceId);
}
void BesselEditor::selectOutputLevel() {
    // The output level is added to the rig the first time it is asked for.
    const auto current = processor_.readEditorState();
    if (std::none_of(current.nodes.begin(), current.nodes.end(),
                     [](const EditorNode &node) { return node.instanceId == outputLevelId; })) {
        if (!current.editToken || !processor_.requestEditorOutputLevel(*current.editToken)) return;
        pendingSelect_ = outputLevelId;
        refreshFromProcessor();
        return;
    }
    selectModule(outputLevelId);
}
void BesselEditor::selectModule(const std::string &id) {
    // While a cable is being drawn, a click on another module ends it there.
    if (cable_ && cable_->id != id) { finishCable(id); return; }
    if (cable_) { cable_.reset(); repaint(); }
    const auto current = processor_.readEditorState();
    const bool exists = std::any_of(current.nodes.begin(), current.nodes.end(),
        [&](const EditorNode &node) { return node.instanceId == id; }) ||
        std::any_of(current.junctions.begin(), current.junctions.end(),
        [&](const EditorJunction &junction) { return junction.instanceId == id && !junction.parameters.empty(); });
    if (!current.supportedGain || current.editorBusy || current.pending || chooserActive_ ||
        presetDialogOpen_ || !exists) return;
    selected_ = id;
    refreshFromProcessor();
}
bool BesselEditor::sendGraphEdit(EditorGraphEdit edit, std::optional<NativeEditToken> token) {
    bool accepted = false;
    if (chooserActive_ || presetDialogOpen_ || !token)
        assetNote_ = "Processor busy or rig changed. Try again when ready.";
    else {
        accepted = processor_.requestEditorGraphEdit(std::move(edit), *token);
        assetNote_ = accepted ? juce::String{}
                              : juce::String("Edit was not accepted. Current rig preserved.");
    }
    refreshFromProcessor();
    return accepted;
}
bool BesselEditor::requestGraphEdit(EditorGraphEdit edit) {
    return sendGraphEdit(std::move(edit), processor_.readEditorState().editToken);
}
void BesselEditor::removeModule(bool amp) {
    // Acts on the selected module of that kind, else on the picker-managed
    // "amp" / "cab". Those two keep their file-based contract; any other
    // module is removed through the generic graph command.
    if (!shownNode(selected_) && inspected(selected_)) { // A selected Merge: remove its parallel path.
        requestGraphEdit({EditorGraphEdit::Kind::unbranch, selected_, {}, -1, {}, {}});
        return;
    }
    const auto *selected = shownNode(selected_);
    const bool own = selected && (amp ? isAmp(selected->typeId) : isCab(selected->typeId));
    const std::string target = own ? selected_ : amp ? "amp" : "cab";
    if (target == "amp") requestAssets({}, state_.cabPath);
    else if (target == "cab") requestAssets(state_.ampPath, {});
    else requestGraphEdit({EditorGraphEdit::Kind::remove, target, {}, -1, {}, {}});
}
void BesselEditor::swapSelected(int direction) {
    const auto current = processor_.readEditorState();
    // Among the grid modules: the level trims in the markers stay put.
    std::vector<std::string> ids;
    for (const auto &node : current.nodes)
        if (!isLevel(node.instanceId)) ids.push_back(node.instanceId);
    for (std::size_t i = 0; i < ids.size(); ++i) {
        if (ids[i] != selected_) continue;
        const auto other = static_cast<std::ptrdiff_t>(i) + direction;
        if (other < 0 || other >= static_cast<std::ptrdiff_t>(ids.size())) return;
        sendGraphEdit({EditorGraphEdit::Kind::swap, selected_, ids[static_cast<std::size_t>(other)], -1, {}, {}},
                      current.editToken);
        return;
    }
}
void BesselEditor::configureKnobs(const EditorNode *selected, bool show, int shift) {
    // The knobs address the module they show (an IN marker selects its level
    // trim, and shows its input endpoint's knobs beside the level).
    knobsTarget_ = selected && show ? selected->instanceId : std::string{};
    if (shift != knobShift_) {
        knobShift_ = shift;
        resized();
    }
    std::vector<const EditorParameter *> all;
    const EditorParameter *bypass = nullptr;
    if (selected && show)
        for (const auto &parameter : selected->parameters) {
            if (parameter.id == "bypass") bypass = &parameter;
            // A choice is a stepped knob that names its positions; a count (Chorus voices) is a
            // stepped knob of numbers. On/off switches other than bypass get no knob, nor does a
            // stored curve (a tone match's: it is made, not turned).
            else if (parameter.unit != "curve" &&
                     (!parameter.discrete || !parameter.choices.empty() || parameter.maximum - parameter.minimum > 1))
                all.push_back(&parameter);
        }
    // Pages of knobCount knobs (a Parametric EQ band each); a newly selected module starts at
    // its first page.
    const std::size_t pages = std::max<std::size_t>(1, (all.size() + knobCount - 1) / knobCount);
    if (knobsTarget_ != knobPageFor_) {
        knobPageFor_ = knobsTarget_;
        knobPage_ = 0;
    }
    knobPage_ = std::min(knobPage_, pages - 1);
    std::vector<const EditorParameter *> continuous;
    for (std::size_t i = knobPage_ * knobCount; i < std::min(all.size(), (knobPage_ + 1) * knobCount); ++i)
        continuous.push_back(all[i]);
    juce::String pageName = juce::String(static_cast<int>(knobPage_) + 1) + " / " + juce::String(static_cast<int>(pages));
    if (!continuous.empty()) {
        const auto &first = continuous.front()->id;
        const bool band = first.size() > 3 && (first[0] == 'b' || first[0] == 't' || first[0] == 'v') && first[2] == '_' &&
                          std::all_of(continuous.begin(), continuous.end(),
                                      [&](const EditorParameter *p) { return p->id.compare(0, 3, first, 0, 3) == 0; });
        if (band) pageName = (first[0] == 'b' ? "Band " : first[0] == 't' ? "Tap " : "Voice ") + juce::String::charToString(first[1]);
    }
    pageLabel_.setText(pageName, juce::dontSendNotification);
    for (auto *c : std::initializer_list<juce::Component *>{&pagePrev_, &pageLabel_, &pageNext_})
        c->setVisible(pages > 1);
    pagePrev_.setEnabled(knobPage_ > 0);
    pageNext_.setEnabled(knobPage_ + 1 < pages);
    std::string signature = selected && show ? selected->instanceId + "/" + selected->typeId + "#" +
                                                   std::to_string(knobPage_) : std::string{};
    const bool reconfigure = signature != knobsFor_;
    knobsFor_ = std::move(signature);
    const bool enabled = state_.supportedGain && !state_.editorBusy && !chooserActive_ && !presetDialogOpen_;
    for (std::size_t i = 0; i < knobCount; ++i) {
        auto &knob = knobs_[i];
        if (i >= continuous.size()) {
            knobIds_[i].clear();
            knob.setComponentID({}); // An unused knob must not answer to a parameter.
            knob.setVisible(false);
            automate_[i].setComponentID({});
            automate_[i].setVisible(false);
            learn_[i].setComponentID({});
            learn_[i].setVisible(false);
            continue;
        }
        const auto &parameter = *continuous[i];
        if (reconfigure || knobIds_[i] != parameter.id) {
            knobIds_[i].clear(); // No request while the control is being rebuilt.
            const auto span = parameter.maximum - parameter.minimum;
            const int decimals = span >= 1000 ? 0 : span >= 20 ? 1 : 2;
            juce::StringArray choices;
            for (const auto &choice : parameter.choices) choices.add(choice);
            knob.textFromValueFunction = [unit = juce::String(parameter.unit == "ratio" ? "" : parameter.unit),
                                          decimals, choices, minimum = parameter.minimum](double value) {
                const auto choice = static_cast<int>(std::lround(value - minimum));
                if (choice >= 0 && choice < choices.size()) return choices[choice];
                // (juce::String with 0 places prints every digit, so whole numbers are rounded.)
                const auto number = decimals == 0 ? juce::String(juce::roundToInt(value)) : juce::String(value, decimals);
                return number + (unit.isEmpty() ? juce::String{} : " " + unit);
            };
            knob.valueFromTextFunction = [choices, minimum = parameter.minimum](const juce::String &text) {
                const auto choice = choices.indexOf(text.trim(), true);
                return choice >= 0 ? static_cast<double>(minimum) + choice : text.getDoubleValue();
            };
            knob.setRange(parameter.minimum, parameter.maximum, parameter.discrete ? 1 : 0);
            // A log parameter: the knob's middle is the geometric mean of its ends.
            // (setRange keeps the earlier skew, so a linear one is set back to 1.)
            if (parameter.logarithmic && parameter.minimum > 0)
                knob.setSkewFactorFromMidPoint(std::sqrt(static_cast<double>(parameter.minimum) * parameter.maximum));
            else
                knob.setSkewFactor(1);
            knob.setDoubleClickReturnValue(true, parameter.defaultValue);
            knob.setValue(parameter.value, juce::dontSendNotification);
            knob.updateText();
            knob.setComponentID("param:" + juce::String(parameter.id));
            knob.setName(parameterCaption(parameter.id));
            knob.setTooltip(parameterCaption(parameter.id) + ": " + juce::String(parameter.minimum) +
                            " to " + juce::String(parameter.maximum) + " " + juce::String(parameter.unit));
            knobIds_[i] = parameter.id;
        } else if (!knob.isMouseButtonDown())
            knob.setValue(parameter.value, juce::dontSendNotification);
        knob.setVisible(true);
        knob.setEnabled(enabled);
        auto &automate = automate_[i];
        const bool automated = parameter.hostSlot >= 0;
        automate.setComponentID("auto:" + juce::String(parameter.id));
        automate.setButtonText(automated ? "A" + juce::String(parameter.hostSlot + 1) : "A");
        automate.setToggleState(automated, juce::dontSendNotification);
        automate.setTooltip(automated
            ? "Host automation slot " + juce::String(parameter.hostSlot + 1).paddedLeft('0', 3) + ". Click to release"
            : "Assign a host automation slot");
        automate.setVisible(true);
        automate.setEnabled(enabled);
        auto &learn = learn_[i];
        const bool mapped = parameter.midiChannel >= 0;
        const bool waiting = learning_ && learning_->instance == knobsTarget_ && learning_->parameter == parameter.id;
        learn.setComponentID("learn:" + juce::String(parameter.id));
        learn.setButtonText(waiting ? "..." : mapped ? "M" + juce::String(parameter.midiController) : "M");
        learn.setToggleState(mapped || waiting, juce::dontSendNotification);
        learn.setTooltip(waiting ? "Waiting for a MIDI control: move it now. Click again or press Esc to cancel"
            : mapped ? "MIDI CC " + juce::String(parameter.midiController) + " on channel " +
                           juce::String(parameter.midiChannel) + (parameter.midiOwns ? " (moving it now)" : "") +
                           ". It takes over once it reaches the knob's value. Click to remove"
                     : "MIDI Learn: click, then move a control on your MIDI controller");
        learn.setVisible(processor_.acceptsMidi());
        learn.setEnabled(enabled && parameter.hostSlot < 0);
    }
    bypass_.setVisible(bypass != nullptr);
    bypass_.setEnabled(enabled);
    if (bypass) bypass_.setToggleState(bypass->value != 0, juce::dontSendNotification);
}
std::optional<juce::Point<float>> BesselEditor::pointOf(const std::string &id, bool source, int depth) const {
    // Endpoints, adaptors and level trims sit inside the IN and OUT markers.
    if (const auto marker = markerOf(state_, id); marker && (shownNode(id) || !isLevel(id)))
        return markerPoint(marker->input, marker->pair);
    if (const auto *node = shownNode(id))
        return node->slot >= 0 ? std::optional(cellCentre(node->slot)) : std::nullopt;
    if (id == state_.inputId) return inputPoint;
    for (const auto &junction : state_.junctions) {
        if (junction.instanceId != id) continue;
        if (depth > 8) return std::nullopt;
        // A junction sits in the gap beside the module its main ("a") path
        // touches; with nothing on that path, beside its other neighbour.
        const Connection *main = nullptr, *other = nullptr;
        for (const auto &wire : state_.connections) {
            if (wire.kind != PortKind::audio) continue;
            if (junction.split) {
                if (wire.sourceId == id && wire.sourcePort == "a") main = &wire;
                if (wire.destinationId == id) other = &wire;
            } else {
                if (wire.destinationId == id && wire.destinationPort == "a") main = &wire;
                if (wire.sourceId == id) other = &wire;
            }
        }
        const auto beside = [&](const Connection *wire, bool ahead) -> std::optional<juce::Point<float>> {
            if (!wire) return std::nullopt;
            const auto &neighbour = ahead ? wire->destinationId : wire->sourceId;
            for (const auto &j : state_.junctions)
                if (j.instanceId == neighbour) return std::nullopt; // Not anchored on another junction.
            const auto point = pointOf(neighbour, !ahead, depth + 1);
            if (!point) return std::nullopt;
            return juce::Point<float>(point->x + (ahead ? -gridStepX / 2 : gridStepX / 2), point->y);
        };
        if (const auto point = beside(main, junction.split)) return point;
        if (const auto point = beside(other, !junction.split)) return point;
        // Between two junctions on both sides: fall back to the far neighbour.
        if (main) {
            const auto point = pointOf(junction.split ? main->destinationId : main->sourceId, !junction.split, depth + 1);
            if (point) return juce::Point<float>(point->x + (junction.split ? -gridStepX / 4 : gridStepX / 4), point->y);
        }
        return std::nullopt;
    }
    // The output endpoint and its bus adaptor share the output marker.
    return source && id != state_.outputId ? std::optional<juce::Point<float>>{} : outputPoint;
}
std::vector<juce::Point<float>> BesselEditor::wirePoints(const Connection &wire) const {
    if (wire.kind != PortKind::audio) return {};
    const auto from = pointOf(wire.sourceId, true), to = pointOf(wire.destinationId, false);
    if (!from || !to || *from == *to) return {};
    const auto junction = [&](const std::string &id) {
        return std::any_of(state_.junctions.begin(), state_.junctions.end(),
                           [&](const EditorJunction &j) { return j.instanceId == id; });
    };
    const bool fromJunction = junction(wire.sourceId), toJunction = junction(wire.destinationId);
    // Drawn cables follow the cable rules: along the source's row (from IN,
    // the destination's), stepping rows in the gap just before the
    // destination (into OUT, in the gap after the last column).
    if (!fromJunction && !toJunction && cablesDrawn()) {
        if (from->y == to->y) return {*from, *to};
        const auto gap = atInputMarker(*from) ? gridLeft - gridStepX / 2
                       : atOutputMarker(*to) ? gridLeft + (static_cast<float>(gridColumns) - .5f) * gridStepX
                                            : to->x - gridStepX / 2;
        return {*from, {gap, from->y}, {gap, to->y}, *to};
    }
    std::vector<juce::Point<float>> points;
    if (fromJunction && toJunction && wire.sourcePort == "b") {
        // An empty second path runs along the next row, where modules can be
        // dropped onto it.
        const auto row = from->y + gridStepY <= gridTop + 3 * gridStepY + 1 ? from->y + gridStepY
                                                                            : from->y - gridStepY;
        points = {*from, {from->x, row}, {to->x, row}, *to};
    } else if (fromJunction || toJunction) {
        // Out of a fork: down (or up) in its gap, then along the row. Into a
        // join: along the row, then up (or down) in its gap.
        if (from->y == to->y) points = {*from, *to};
        else if (fromJunction) points = {*from, {from->x, to->y}, *to};
        else points = {*from, {to->x, from->y}, *to};
    }
    if (!points.empty()) {
        std::vector<juce::Point<float>> distinct;
        for (const auto &point : points)
            if (distinct.empty() || distinct.back() != point) distinct.push_back(point);
        return distinct.size() < 2 ? std::vector<juce::Point<float>>{} : distinct;
    }
    // Straight along a row while no module sits in between.
    if (from->y == to->y && to->x > from->x) {
        bool blocked = false;
        for (const auto &node : state_.nodes) {
            if (node.slot < 0) continue;
            const auto c = cellCentre(node.slot);
            blocked = blocked || (c.y == from->y && c.x > from->x + 1 && c.x < to->x - 1);
        }
        if (!blocked) return {*from, *to};
    }
    // Otherwise the wire leaves to the right, travels in the gaps between
    // cells and enters from the left, so it never runs through a module.
    const auto leave = atInputMarker(*from) ? gridLeft - gridStepX / 2 : from->x + gridStepX / 2;
    const auto enter = atOutputMarker(*to) ? gridLeft + (static_cast<float>(gridColumns) - .5f) * gridStepX : to->x - gridStepX / 2;
    if (std::abs(leave - enter) < 1 && from->y != to->y)
        return {*from, {leave, from->y}, {leave, to->y}, *to};
    // Wires sharing a gap are drawn a few pixels apart.
    const auto index = static_cast<int>(&wire - state_.connections.data());
    const auto apart = index >= 0 && index < static_cast<int>(state_.connections.size())
        ? static_cast<float>(index % 5 - 2) * 3 : 0.f;
    const auto gap = from->y + (to->y < from->y ? -gridStepY / 2 : gridStepY / 2) + apart;
    return {*from, {leave, from->y}, {leave, gap}, {enter, gap}, {enter, to->y}, *to};
}
const Connection *BesselEditor::wireThrough(std::int32_t slot) const {
    const auto cell = cellCentre(slot);
    for (const auto &wire : state_.connections) {
        const auto points = wirePoints(wire);
        for (std::size_t i = 1; i < points.size(); ++i) {
            const auto a = points[i - 1], b = points[i];
            const bool onHorizontal = a.y == b.y && std::abs(cell.y - a.y) < 1 &&
                cell.x > std::min(a.x, b.x) && cell.x < std::max(a.x, b.x);
            const bool onVertical = a.x == b.x && std::abs(cell.x - a.x) < 1 &&
                cell.y >= std::min(a.y, b.y) && cell.y <= std::max(a.y, b.y);
            if (onHorizontal || onVertical) return &wire;
        }
    }
    return nullptr;
}
bool BesselEditor::requestAddModule(std::int32_t slot, const std::string &typeId,
                                    const std::string &assetPath) {
    refreshFromProcessor();
    if (slot < 0 || slot >= gridSlots) return false;
    for (const auto &node : state_.nodes)
        if (node.slot == slot) return false;
    // Prefer the connection drawn through this cell; otherwise add at the end
    // of the chain, on the connection that reaches the output marker.
    const Connection *through = wireThrough(slot), *last = nullptr;
    for (const auto &wire : state_.connections) {
        const auto points = wirePoints(wire);
        if (!points.empty() && points.back() == outputPoint) last = &wire;
    }
    if (through)
        return sendGraphEdit({EditorGraphEdit::Kind::insert, through->sourceId, through->destinationId, slot,
                              typeId, assetPath}, state_.editToken);
    // Off the wires the module is placed with no cable, to be drawn; a rig
    // whose layout takes no drawn cables puts it before the output instead.
    return sendGraphEdit({EditorGraphEdit::Kind::add, last ? last->sourceId : std::string{},
                          last ? last->destinationId : std::string{}, slot, typeId, assetPath},
                         state_.editToken);
}
void BesselEditor::withModuleFile(const EditorModuleType &type, std::function<void(std::string)> then) {
    if (type.file.empty()) { then({}); return; }
    if (type.file == "nam" || type.file == "wav") { pickAsset(type.file == "nam", *this, {}, std::move(then)); return; }
    if (chooserActive_ || presetDialogOpen_) return;
    chooser_ = std::make_unique<juce::FileChooser>("Choose a file for " + juce::String(type.title),
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*." + juce::String(type.file));
    chooserActive_ = true;
    refreshFromProcessor();
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe = juce::Component::SafePointer<BesselEditor>(this), then = std::move(then)](const juce::FileChooser &chooser) {
            if (!safe || safe->closing_) return;
            safe->chooserActive_ = false;
            const auto file = chooser.getResult().getFullPathName();
            if (file.isNotEmpty()) then(file.toStdString());
            else safe->refreshFromProcessor();
        });
}
namespace {
bool isModelFamily(const std::string &category) { return category == "Drive"; }
void addModuleTypes(juce::PopupMenu &menu, const std::vector<EditorModuleType> &types, bool nam,
                    const std::string &except = {}) {
    // A family whose members are models of one kind of module (Drive) is one
    // entry: the model is chosen in the inspector, not here.
    const auto exceptFamily = [&] {
        for (const auto &type : types)
            if (type.typeId == except && isModelFamily(type.category)) return type.category;
        return std::string{};
    }();
    std::vector<std::string> listed;
    for (std::size_t i = 0; i < types.size(); ++i) {
        if (types[i].typeId == except) continue;
        if (isModelFamily(types[i].category)) {
            if (types[i].category == exceptFamily ||
                std::find(listed.begin(), listed.end(), types[i].category) != listed.end()) continue;
            listed.push_back(types[i].category);
            menu.addItem(static_cast<int>(i + 1), juce::String(types[i].category));
            continue;
        }
        menu.addItem(static_cast<int>(i + 1), juce::String(types[i].category) + "  /  " +
                     juce::String(types[i].title) + (types[i].file.empty() ? "" : "..."),
                     types[i].typeId != "amp" || nam);
    }
}
}
void BesselEditor::showAddMenu(std::int32_t slot) {
    const auto types = BesselProcessor::editorModuleTypes();
    juce::PopupMenu menu;
    menu.addSectionHeader("Add module");
    addModuleTypes(menu, types, state_.namAvailable);
    const auto centre = cellCentre(slot);
    const juce::Rectangle<int> area(juce::roundToInt(centre.x * getWidth() / 1000.0f) - 14,
                                    juce::roundToInt(centre.y * getHeight() / 760.0f) - 14, 28, 28);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(
                           localAreaToGlobal(area)),
        [safe = juce::Component::SafePointer<BesselEditor>(this), slot, types](int result) {
            if (!safe || safe->closing_ || result < 1 || result > static_cast<int>(types.size())) return;
            const auto &type = types[static_cast<std::size_t>(result - 1)];
            safe->withModuleFile(type, [safe, slot, typeId = type.typeId](std::string file) {
                if (safe) safe->requestAddModule(slot, typeId, file);
            });
        });
}
bool BesselEditor::toggleBypass(const std::string &id) {
    refreshFromProcessor();
    const auto *node = shownNode(id);
    if (!node || !state_.supportedGain || state_.editorBusy || chooserActive_ || presetDialogOpen_) return false;
    for (const auto &parameter : node->parameters)
        if (parameter.id == "bypass") {
            const bool accepted = processor_.requestEditorParameter(id, "bypass", parameter.value != 0 ? 0.f : 1.f);
            refreshFromProcessor();
            return accepted;
        }
    return false;
}
bool BesselEditor::requestReplaceModule(const std::string &id, const std::string &typeId,
                                        const std::string &assetPath) {
    return requestGraphEdit({EditorGraphEdit::Kind::replace, id, {}, -1, typeId, assetPath});
}
bool BesselEditor::requestScene(std::uint32_t index) {
    const auto current = processor_.readEditorState();
    const bool accepted = current.editToken && processor_.requestEditorScene(index, *current.editToken);
    refreshFromProcessor();
    return accepted;
}
bool BesselEditor::requestUndo(bool redo) {
    bool accepted = false;
    const auto token = processor_.readEditorState().editToken;
    if (chooserActive_ || presetDialogOpen_ || !token)
        assetNote_ = "Processor busy or rig changed. Try again when ready.";
    else {
        accepted = processor_.requestEditorUndo(redo, *token);
        assetNote_ = accepted ? juce::String{}
                              : juce::String(redo ? "Nothing to redo." : "Nothing to undo.");
    }
    refreshFromProcessor();
    return accepted;
}
bool BesselEditor::keyPressed(const juce::KeyPress &key) {
    if (cable_ && key.isKeyCode(juce::KeyPress::escapeKey)) { cable_.reset(); syncCableHandles(); repaint(); return true; }
    if (learning_ && key.isKeyCode(juce::KeyPress::escapeKey)) {
        learning_.reset(); // The earlier map, if any, stays.
        assetNote_ = "MIDI Learn cancelled";
        refreshFromProcessor();
        return true;
    }
    // Only when the editor itself has the key: a host that takes Cmd+Z for
    // its own undo never delivers it here.
    const auto mods = key.getModifiers();
    if (mods.isCommandDown() && !mods.isAltDown() && (key.getKeyCode() == 'z' || key.getKeyCode() == 'Z')) {
        requestUndo(mods.isShiftDown());
        return true;
    }
    return false;
}
namespace {
juce::PopupMenu popupOf(const std::vector<BesselEditor::MenuEntry> &entries) {
    using Kind = BesselEditor::MenuEntry::Kind;
    juce::PopupMenu menu;
    for (const auto &entry : entries) {
        if (entry.kind == Kind::header) menu.addSectionHeader(entry.label);
        else if (entry.kind == Kind::separator) menu.addSeparator();
        else {
            juce::PopupMenu::Item item(entry.label);
            item.itemID = entry.id;
            item.isEnabled = entry.enabled;
            item.isTicked = entry.ticked;
            item.shortcutKeyDescription = entry.shortcut;
            menu.addItem(std::move(item));
        }
    }
    return menu;
}
BesselEditor::MenuEntry header(juce::String label) { return {BesselEditor::MenuEntry::Kind::header, 0, std::move(label), {}, false, false}; }
BesselEditor::MenuEntry separator() { return {BesselEditor::MenuEntry::Kind::separator, 0, {}, {}, false, false}; }
BesselEditor::MenuEntry item(int id, juce::String label, bool enabled = true, bool ticked = false, juce::String shortcut = {}) {
    return {BesselEditor::MenuEntry::Kind::item, id, std::move(label), std::move(shortcut), enabled, ticked};
}
} // namespace
std::vector<BesselEditor::MenuEntry> BesselEditor::moduleMenuEntries(const std::string &id) const {
    const auto *node = shownNode(id);
    if (!node) return {};
    // The rig takes no edits now: every item is shown disabled.
    const bool ready = state_.editToken && !chooserActive_ && !presetDialogOpen_;
    const EditorParameter *bypass = nullptr;
    for (const auto &parameter : node->parameters)
        if (parameter.id == "bypass") bypass = &parameter;
    // Channels and Scene Ignore: effect modules (not Gain, the levels or the junctions).
    const bool performance = id != "g" && !isLevel(id) && node->typeId.rfind("utility.", 0) != 0;
    std::vector<MenuEntry> entries{header(moduleTitle(*node)),
        // Modules without a bypass of their own show the item disabled.
        item(1000, "Bypass", ready && bypass != nullptr, bypass && bypass->value != 0),
        // Opens a second, flat menu: a nested submenu did not deliver its choice
        // in Logic (reported by the user; the flat add menu does work there).
        item(1004, "Replace with...", ready && id != "g"), separator()};
    // Parallel paths are drawn with the + handles; an older Split / Merge
    // path can still be removed.
    if (!state_.junctions.empty()) entries.push_back(item(1003, "Remove parallel path", ready));
    entries.push_back(separator());
    entries.push_back(item(1005, "Channels A-D", ready && performance, node->channels != 0));
    entries.push_back(item(1006, "Ignore Scenes", ready && performance, node->sceneIgnore));
    entries.push_back(separator());
    entries.push_back(item(1001, "Remove", ready && id != "g"));
    return entries;
}
void BesselEditor::showModuleMenu(const std::string &id) {
    cable_.reset();
    selectModule(id);
    if (!shownNode(id) || !state_.editToken || chooserActive_ || presetDialogOpen_) return;
    popupOf(moduleMenuEntries(id)).showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&moduleButton(id)),
        [safe = juce::Component::SafePointer<BesselEditor>(this), id](int result) {
            if (safe && !safe->closing_ && result > 0) safe->runModuleCommand(id, result);
        });
}
void BesselEditor::runModuleCommand(const std::string &id, int result) {
    // Checked again: the rig may have changed while the menu was open.
    const auto entries = moduleMenuEntries(id);
    if (std::none_of(entries.begin(), entries.end(), [&](const MenuEntry &e) {
            return e.kind == MenuEntry::Kind::item && e.id == result && e.enabled;
        })) {
        assetNote_ = "Processor busy or rig changed. Try again when ready."; // A refusal is never silent.
        refreshFromProcessor();
        return;
    }
    if (result == 1000) { toggleBypass(id); return; }
    if (result == 1004) { showReplaceMenu(id); return; }
    if (result == 1005 || result == 1006) {
        const auto *shown = shownNode(id);
        const bool accepted = result == 1005
            ? processor_.requestEditorChannels(id, shown->channels == 0, *state_.editToken)
            : processor_.requestEditorSceneIgnore(id, !shown->sceneIgnore, *state_.editToken);
        assetNote_ = accepted ? juce::String{} : juce::String("Edit was not accepted. Current rig preserved.");
        refreshFromProcessor();
        return;
    }
    if (result == 1003) { requestGraphEdit({EditorGraphEdit::Kind::unbranch, id, {}, -1, {}, {}}); return; }
    if (result == 1001) {
        // "amp" / "cab" keep their file-picker contract.
        if (id == "amp") requestAssets({}, state_.cabPath);
        else if (id == "cab") requestAssets(state_.ampPath, {});
        else requestGraphEdit({EditorGraphEdit::Kind::remove, id, {}, -1, {}, {}});
    }
}
std::vector<BesselEditor::MenuEntry> BesselEditor::menuEntries(std::size_t menu, const std::string &blockId) const {
    const bool panelsFree = !chooserActive_ && !presetDialogOpen_;
    if (menu == 0)
        return {item(menuPresets, "Presets...", preset_.isEnabled()),
                item(menuSave, "Save", save_.isEnabled()),
                item(menuSaveAs, "Save As...", saveAs_.isEnabled()), separator(),
                item(menuChooseLibrary, "Choose library...", library_.isEnabled())};
    if (menu == 1) {
        std::vector<MenuEntry> entries{item(menuUndo, "Undo", undo_.isEnabled(), false, "Cmd+Z"),
                                       item(menuRedo, "Redo", redo_.isEnabled(), false, "Shift+Cmd+Z"), separator()};
        auto module = moduleMenuEntries(blockId);
        if (module.empty()) entries.push_back(header("No module selected"));
        entries.insert(entries.end(), module.begin(), module.end());
        // Moving acts on the selected module, as the inspector's Move buttons.
        const bool selected = !module.empty() && blockId == selected_;
        entries.push_back(separator());
        entries.push_back(item(menuMoveLeft, "Move left", selected && swapPrev_.isVisible() && swapPrev_.isEnabled()));
        entries.push_back(item(menuMoveRight, "Move right", selected && swapNext_.isVisible() && swapNext_.isEnabled()));
        return entries;
    }
    if (menu == 2)
        return {item(menuTuner, "Tuner", tuner_.isEnabled(), tuner_.getToggleState()), separator(),
                item(menuControlMap, "Control Map: MIDI, macros, Modifiers, Scene MIDI...", midi_.isEnabled(), mapPanel_.isVisible()),
                item(menuLive, "Live: footswitches, Setlists, Songs, backup...", live_.isEnabled(), livePanel_.isVisible())};
    if (menu == 3) {
        const auto global = GlobalSetup().read();
        return {item(menuGlobalSetup, "Global Setup...", panelsFree), separator(), header("Appearance"),
                item(menuNight, "Night", true, global.appearance == Appearance::night),
                item(menuDay, "Day", true, global.appearance == Appearance::day),
                item(menuSystem, "Follow system", true, global.appearance == Appearance::system),
                item(menuCustom, "Custom...", panelsFree, global.appearance == Appearance::custom), separator(),
                header("Window size"),
                item(menuSize100, "100%", true, global.displayScale == 100),
                item(menuSize125, "125%", true, global.displayScale == 125),
                item(menuSize150, "150%", true, global.displayScale == 150)};
    }
    return {};
}
void BesselEditor::showMenu(std::size_t menu) {
    cable_.reset();
    const auto blockId = selected_;
    popupOf(menuEntries(menu, blockId)).showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&menus_[menu]),
        [safe = juce::Component::SafePointer<BesselEditor>(this), blockId](int result) {
            if (safe && !safe->closing_ && result > 0) safe->runMenuCommand(result, blockId);
        });
}
bool BesselEditor::runMenuCommand(int id, const std::string &blockId) {
    // Checked again when run: the rig may have changed while the menu was open.
    bool found = false;
    for (std::size_t m = 0; m < menuNames.size() && !found; ++m)
        for (const auto &entry : menuEntries(m, blockId))
            if (entry.kind == MenuEntry::Kind::item && entry.id == id && entry.enabled) found = true;
    if (!found) {
        assetNote_ = "Processor busy or rig changed. Try again when ready."; // A refusal is never silent.
        refreshFromProcessor();
        return false;
    }
    if (id >= 1000) { runModuleCommand(blockId, id); return true; }
    switch (id) {
    case menuPresets: showPresets(); break;
    case menuSave: savePreset(); break;
    case menuSaveAs: showSaveAs(); break;
    case menuChooseLibrary: chooseLibrary(); break;
    case menuUndo: requestUndo(false); break;
    case menuRedo: requestUndo(true); break;
    case menuMoveLeft: swapSelected(-1); break;
    case menuMoveRight: swapSelected(1); break;
    case menuTuner: tuner_.setToggleState(!tuner_.getToggleState(), juce::dontSendNotification); showTuner(tuner_.getToggleState()); break;
    case menuControlMap: toggleMapPanel(); break;
    case menuLive: toggleLivePanel(); break;
    case menuGlobalSetup: openGlobalSetup(); break;
    case menuNight: storeGlobal([](GlobalSettings &g) { g.appearance = Appearance::night; }); break;
    case menuDay: storeGlobal([](GlobalSettings &g) { g.appearance = Appearance::day; }); break;
    case menuSystem: storeGlobal([](GlobalSettings &g) { g.appearance = Appearance::system; }); break;
    case menuCustom: // Its colours are chosen in Global Setup.
        storeGlobal([](GlobalSettings &g) { g.appearance = Appearance::custom; });
        // The editor's own panel, also in the Standalone (whose Global Setup callback opens its device page).
        if (!globalPanel_.isVisible()) showGlobalPanel();
        break;
    case menuSize100: case menuSize125: case menuSize150:
        storeGlobal([id](GlobalSettings &g) { g.displayScale = id == menuSize100 ? 100 : id == menuSize125 ? 125 : 150; });
        break;
    default: return false;
    }
    return true;
}
void BesselEditor::toggleMapPanel() {
    cable_.reset();
    mapPanel_.setVisible(!mapPanel_.isVisible());
    if (mapPanel_.isVisible()) {
        mapPanel_.sync();
        mapPanel_.toFront(true);
    }
}
void BesselEditor::toggleLivePanel() {
    cable_.reset();
    livePanel_.setVisible(!livePanel_.isVisible());
    if (livePanel_.isVisible()) {
        livePanel_.sync(state_);
        livePanel_.toFront(true);
    }
}
void BesselEditor::openGlobalSetup() {
    if (setupCallback_) setupCallback_();
    else if (!globalPanel_.isVisible()) showGlobalPanel();
}
void BesselEditor::storeGlobal(const std::function<void(GlobalSettings &)> &change) {
    // The same path as Global Setup's own controls.
    GlobalSetup setup;
    auto global = setup.read();
    change(global);
    setup.write(global);
    applyDisplay(global);
    if (globalPanel_.isVisible()) globalPanel_.sync();
}
void BesselEditor::showReplaceMenu(const std::string &id) {
    const auto *node = shownNode(id);
    if (!node || !state_.editToken || chooserActive_ || presetDialogOpen_) return;
    const auto types = BesselProcessor::editorModuleTypes();
    juce::PopupMenu menu;
    menu.addSectionHeader("Replace " + moduleTitle(*node) + " with");
    addModuleTypes(menu, types, state_.namAvailable, node->typeId);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&moduleButton(id)),
        [safe = juce::Component::SafePointer<BesselEditor>(this), id, types](int result) {
            if (!safe || safe->closing_ || result < 1 || result > static_cast<int>(types.size())) return;
            const auto &type = types[static_cast<std::size_t>(result - 1)];
            safe->withModuleFile(type, [safe, id, typeId = type.typeId](std::string file) {
                if (safe) safe->replaceAndSelect(id, typeId, file);
            });
        });
}
bool BesselEditor::replaceAndSelect(const std::string &id, const std::string &typeId, const std::string &file) {
    // The replacement is a new module with a new identity in the same cell:
    // keep that cell selected.
    const auto *node = shownNode(id);
    const auto slot = node ? node->slot : -1;
    const bool accepted = requestReplaceModule(id, typeId, file);
    if (accepted) { pendingSlot_ = slot; refreshFromProcessor(); }
    return accepted;
}
bool BesselEditor::isShunt(std::string_view id) const {
    const auto *node = shownNode(id);
    return node && node->typeId == "utility.shunt";
}
namespace {
bool drawnCables(const EditorState &state_) {
    std::map<std::string, int> in, out;
    for (const auto &c : state_.connections)
        if (c.kind == PortKind::audio) { ++out[c.sourceId]; ++in[c.destinationId]; }
    const auto junction = [&](const std::string &id) {
        return std::any_of(state_.junctions.begin(), state_.junctions.end(),
                           [&](const EditorJunction &j) { return j.instanceId == id; });
    };
    for (const auto &node : state_.nodes)
        if (node.typeId == "utility.shunt" ||
            (node.slot >= 0 && in[node.instanceId] == 0 && out[node.instanceId] == 0) || // Placed with no cable.
            (!junction(node.instanceId) && (in[node.instanceId] > 1 || out[node.instanceId] > 1)))
            return true;
    return false;
}
} // namespace
bool BesselEditor::startCable(bool outgoing) {
    if (!state_.supportedGain || !state_.editToken) return false;
    if (cable_ && cable_->id == selected_ && cable_->outgoing == outgoing) cable_.reset(); // Again: cancel.
    else cable_ = CableStart{selected_, outgoing, *state_.editToken};
    syncCableHandles();
    repaint();
    return cable_.has_value();
}
bool BesselEditor::finishCable(const std::string &target, std::int32_t emptySlot) {
    if (!cable_) return false;
    const auto start = *cable_;
    cable_.reset();
    syncCableHandles();
    repaint();
    if (target.empty() && !start.outgoing) {
        presetNote_ = {};
        assetNote_ = "A cable into a module starts at a module or IN";
        return false;
    }
    const auto from = start.outgoing ? start.id : target, to = start.outgoing ? target : start.id;
    // A module with several outputs or inputs (a crossover's Low / High, a mixer's A-D): the
    // cable's ports are chosen from a short menu; every other module has one of each.
    const auto portsOf = [&](const std::string &id, bool output) {
        std::vector<std::string_view> ports;
        if (const auto *node = shownNode(id); node && !hasPlainPorts(node->typeId)) {
            const auto all = effectPorts(node->typeId);
            const auto side = output ? all.outputs : all.inputs;
            if (side.size() > 1) // Only a side with a choice asks.
                for (const auto port : side) ports.push_back(port);
        }
        return ports;
    };
    const auto outs = portsOf(from, true), ins = portsOf(to, false);
    const auto slot = target.empty() ? emptySlot : -1;
    if (outs.empty() && ins.empty())
        // The processor removes the cable when it is drawn (the same gesture
        // again), else draws it. A marker stands for the trim or adaptor there.
        return sendGraphEdit({EditorGraphEdit::Kind::connect, from, to, slot, {}, {}}, start.token);
    const auto name = [](std::string_view port) {
        auto text = juce::String(std::string(port));
        return text.substring(0, 1).toUpperCase() + text.substring(1);
    };
    juce::PopupMenu menu;
    menu.addSectionHeader("Cable");
    std::vector<std::pair<std::string, std::string>> choices;
    for (const auto out : outs.empty() ? std::vector<std::string_view>{""} : outs)
        for (const auto in : ins.empty() ? std::vector<std::string_view>{""} : ins) {
            choices.push_back({std::string(out), std::string(in)});
            menu.addItem(static_cast<int>(choices.size()),
                         (out.empty() ? juce::String("Out") : name(out)) + " -> " + (in.empty() ? juce::String("In") : name(in)));
        }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(),
        [safe = juce::Component::SafePointer<BesselEditor>(this), from, to, slot, choices, token = start.token](int picked) {
            if (!safe || picked < 1) return;
            EditorGraphEdit edit{EditorGraphEdit::Kind::connect, from, to, slot, {}, {}};
            edit.firstPort = choices[static_cast<std::size_t>(picked - 1)].first;
            edit.secondPort = choices[static_cast<std::size_t>(picked - 1)].second;
            safe->sendGraphEdit(std::move(edit), token);
        });
    return true;
}
void BesselEditor::syncCableHandles() {
    const auto *node = shownNode(selected_);
    // Not on an older Split / Merge layout, which takes no drawn cables.
    const bool editable = state_.supportedGain && !state_.editorBusy && !state_.pending && node &&
                          state_.editToken && state_.junctions.empty() && !chooserActive_ && !presetDialogOpen_;
    const bool onGrid = node && node->slot >= 0;
    const auto marker = onGrid ? std::nullopt : markerOf(state_, selected_);
    const bool out = editable && (onGrid || (marker && marker->input));
    const bool in = editable && (onGrid || (marker && !marker->input));
    cableOut_.setVisible(out);
    cableIn_.setVisible(in);
    cableOut_.setToggleState(cable_ && cable_->outgoing, juce::dontSendNotification);
    cableIn_.setToggleState(cable_ && !cable_->outgoing, juce::dontSendNotification);
    if (!out && !in) return;
    const auto centre = marker ? markerPoint(marker->input, marker->pair) : cellCentre(node->slot);
    const auto sx = getWidth() / 1000.0f, sy = getHeight() / 760.0f;
    const float reach = isShunt(selected_) ? 16.f : marker ? 30.f : 33.f;
    const auto place = [&](juce::Component &handle, float x) {
        const juce::Rectangle<int> bounds(juce::roundToInt((x - 9) * sx), juce::roundToInt((centre.y - 9) * sy),
                                          juce::roundToInt(18 * sx), juce::roundToInt(18 * sy));
        if (handle.getBounds() == bounds) return; // Unchanged: no reordering on every refresh.
        handle.setBounds(bounds);
        handle.toFront(false); // Above the module buttons around it.
    };
    place(cableOut_, centre.x + reach);
    place(cableIn_, centre.x - reach);
}
void BesselEditor::mouseUp(const juce::MouseEvent &event) {
    // A plain click on an empty cell opens the add menu for that cell.
    if (event.eventComponent != this || !event.mouseWasClicked() || !state_.editToken ||
        chooserActive_ || presetDialogOpen_) return;
    const auto sx = getWidth() / 1000.0f, sy = getHeight() / 760.0f;
    const juce::Point<float> design(event.getPosition().x / sx, event.getPosition().y / sy);
    // The IN and OUT markers hold their level; while a cable is being drawn
    // they are its other end. A marker with no endpoint yet starts a cable
    // (the processor adds the endpoint with it).
    for (std::int32_t pair = 0; pair < interfacePairs; ++pair)
        for (const bool input : {true, false}) {
            if (markerPoint(input, pair).getDistanceFrom(design) > 22) continue;
            const Marker marker{input, pair, (input ? state_.inputs : state_.outputs)[static_cast<std::size_t>(pair)]};
            if (pair > 0 && !marker.shown.available && marker.shown.endpointId.empty()) {
                presetNote_ = {};
                assetNote_ = marker.title() + " carries no audio in this plug-in (Standalone will offer it)";
                repaint();
                return;
            }
            if (cable_) { finishCable(marker.endpoint()); return; }
            if (pair == 0) {
                if (input) selectModule(inputLevelId);
                else selectOutputLevel();
            } else if (!marker.shown.levelId.empty()) {
                selectModule(marker.shown.levelId);
            } else if (state_.supportedGain && state_.editToken) {
                cable_ = CableStart{marker.endpoint(), input, *state_.editToken};
                assetNote_ = input ? "Click a module or cell for the cable from " + marker.title()
                                   : "Click the module whose output goes to " + marker.title();
                syncCableHandles();
                repaint();
            }
            return;
        }
    if (cable_) {
        // Anywhere in a module's cell is that module, as for a drop.
        const auto slot = cellAt(event.getPosition());
        const auto at = std::find_if(state_.nodes.begin(), state_.nodes.end(),
                                     [&](const EditorNode &n) { return slot >= 0 && n.slot == slot; });
        if (at != state_.nodes.end()) finishCable(at->instanceId);
        else if (slot >= 0) finishCable({}, slot);
        else { cable_.reset(); syncCableHandles(); repaint(); } // A click elsewhere ends it.
        return;
    }
    // A click on a fork or join offers to remove that parallel path.
    for (const auto &junction : state_.junctions)
        if (const auto point = pointOf(junction.instanceId, junction.split);
            point && point->getDistanceFrom(design) <= 9) {
            // A plain click on a join opens its two levels; the menu is on the
            // context click, and on a fork (which has no settings).
            if (!junction.parameters.empty() && !event.mods.isPopupMenu()) {
                selectModule(junction.instanceId);
                return;
            }
            juce::PopupMenu menu;
            menu.addSectionHeader(junction.split ? "Split" : "Merge");
            menu.addItem(1, "Remove parallel path");
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(
                    localAreaToGlobal(juce::Rectangle<int>(event.getPosition().x - 6, event.getPosition().y - 6, 12, 12))),
                [safe = juce::Component::SafePointer<BesselEditor>(this), id = junction.instanceId](int result) {
                    if (safe && !safe->closing_ && result == 1)
                        safe->requestGraphEdit({EditorGraphEdit::Kind::unbranch, id, {}, -1, {}, {}});
                });
            return;
        }
    const auto slot = cellAt(event.getPosition());
    if (slot < 0) return;
    for (const auto &node : state_.nodes)
        if (node.slot == slot) return;
    showAddMenu(slot);
}
juce::Point<float> BesselEditor::cellCentre(std::int32_t slot) {
    return {gridLeft + static_cast<float>(gridColumn(slot)) * gridStepX,
            gridTop + static_cast<float>(gridRow(slot)) * gridStepY};
}
std::int32_t BesselEditor::cellAt(juce::Point<int> position) const {
    const auto sx = getWidth() / 1000.0f, sy = getHeight() / 760.0f;
    const auto x = position.x / sx, y = position.y / sy;
    for (std::int32_t slot = 0; slot < gridSlots; ++slot) {
        const auto centre = cellCentre(slot);
        if (std::abs(x - centre.x) <= gridStepX / 2 && std::abs(y - centre.y) <= gridStepY / 2)
            return slot;
    }
    return -1;
}
BesselEditor::ModuleButton *BesselEditor::moduleAt(juce::Point<int> position,
                                                    const ModuleButton *except) {
    for (auto &button : modules_)
        if (button.get() != except && button->isVisible() && button->getBounds().contains(position))
            return button.get();
    return nullptr;
}
void BesselEditor::beginDrag(ModuleButton &button) {
    if (cable_) { cable_.reset(); syncCableHandles(); repaint(); } // A drag is not a cable's end.
    dragId_ = button.instanceId;
    dragToken_ = state_.editToken;
    dragging_ = false;
}
void BesselEditor::dragTo(ModuleButton &button, juce::Point<int> position) {
    if (dragId_ != button.instanceId || !dragToken_) return;
    dragging_ = true;
    dragAt_ = position;
    repaint();
}
void BesselEditor::endDrag(ModuleButton &button, juce::Point<int> position) {
    const bool dropped = dragging_ && dragId_ == button.instanceId;
    const auto id = dragId_;
    const auto token = dragToken_;
    dragging_ = false;
    dragId_.clear();
    dragToken_.reset();
    if (!dropped) return;
    repaint();
    if (button.getBounds().contains(position)) return; // Released on itself: no edit.
    // The target decides the meaning: another module swaps signal roles and
    // cells; an empty cell only moves the layout. Nothing else shifts.
    // A drop anywhere in a module's cell, not only on its circle, is a drop
    // on that module; in the dragged module's own cell it is no edit.
    auto *target = moduleAt(position, &button);
    const auto slot = cellAt(position);
    if (!target && slot >= 0)
        for (const auto &node : state_.nodes)
            if (node.slot == slot) {
                if (node.instanceId == id) return;
                target = &moduleButton(node.instanceId);
            }
    if (target)
        sendGraphEdit({EditorGraphEdit::Kind::swap, id, target->instanceId, -1, {}, {}}, token);
    else if (slot >= 0) {
        // Dropped on a wire that is not its own: the module moves onto that
        // connection (another path, or elsewhere on its own). Otherwise the
        // cell only repositions it within its run.
        const auto *wire = wireThrough(slot);
        if (wire && wire->sourceId != id && wire->destinationId != id)
            sendGraphEdit({EditorGraphEdit::Kind::move, id, wire->destinationId, slot, {}, {}, wire->sourceId}, token);
        else
            sendGraphEdit({EditorGraphEdit::Kind::place, id, {}, slot, {}, {}}, token);
    }
}
void BesselEditor::refreshFromProcessor() {
    sendReleases(false);
    checkLearn();
    auto read = processor_.readEditorState();
    // A busy moment keeps what is shown (a stale token is refused by the
    // processor); a processor busy for longer than the limit is shown as such.
    const auto readAt = juce::Time::getMillisecondCounterHiRes();
    if (!read.contended) lastFullReadMs_ = readAt;
    const bool held = read.contended && !state_.contended && readAt - lastFullReadMs_ <= contendedHoldMs;
    if (!held) state_ = std::move(read);
    cablesDrawn_ = drawnCables(state_);
    // A cable being drawn ends when its rig changed (another token) or its
    // start is gone: it belonged to the rig it was started on.
    if (cable_ && !held && (!state_.editToken || *state_.editToken != cable_->token ||
                            !(shownNode(cable_->id) || markerOf(state_, cable_->id)))) {
        cable_.reset();
        repaint();
    }
    // The preset library folder chosen last: remembered once it opens,
    // reopened once in a window whose processor has none.
    if (!held && !state_.contended) {
        if (state_.bank) libraryReopened_ = true;
        // Remembered once a folder chosen in this window has opened.
        if (state_.bank && chosenLibrary_.isNotEmpty() &&
            juce::File(juce::String(state_.bankRoot)) == juce::File(chosenLibrary_)) {
            if (chosenLibrary_ != rememberedLibrary_ && AssetLibrary().setPresetLibrary(chosenLibrary_))
                rememberedLibrary_ = chosenLibrary_;
            chosenLibrary_.clear();
        } else if (!state_.bank && !libraryReopened_ && !state_.editorBusy && !state_.pending &&
                   !chooserActive_ && !presetDialogOpen_) {
            // Refused while the processor is busy: tried again next time.
            libraryReopened_ = rememberedLibrary_.isEmpty() || !juce::File(rememberedLibrary_).isDirectory() ||
                processor_.requestEditorBank(rememberedLibrary_.toStdString());
        }
    }
    const bool canUsePresets = !state_.editorBusy && !state_.pending && !chooserActive_ && !presetDialogOpen_;
    library_.setEnabled(canUsePresets);
    preset_.setEnabled(canUsePresets);
    const bool saveReady = canUsePresets && state_.bank && state_.supportedGain &&
        (!state_.prepared || (state_.appliedGain && std::abs(state_.requestedGain - *state_.appliedGain) <= .0001f));
    save_.setEnabled(saveReady);
    saveAs_.setEnabled(saveReady);
    save_.setTooltip(state_.bank ? "Save to the current position, or choose Save As" : "Choose a library folder first");
    saveAs_.setTooltip(state_.bank ? "Save a named preset to one of 120 positions" : "Choose a library folder first");
    // Saved, or another library.
    if (state_.activePresetSlot || !state_.bank || state_.bankRoot != blankRoot_) blankSlot_.reset();
    preset_.setButtonText(state_.activePresetSlot
        ? juce::String(*state_.activePresetSlot + 1).paddedLeft('0', 3) + " / " + juce::String(state_.activePresetName)
        : blankSlot_ ? juce::String(*blankSlot_ + 1).paddedLeft('0', 3) + " / New preset (unsaved)"
        : state_.bank ? "Unsaved rig / Presets..." : "Choose preset library...");
    preset_.setTooltip("Library: " + juce::String(state_.bankRoot) + "\nPreset: " +
                      juce::String(state_.activePresetName) + "\nRig: " + juce::String(state_.rigName));
    presetState_.setText(presetNote_.isNotEmpty() ? presetNote_ : juce::String(state_.presetStatus), juce::dontSendNotification);
    presetState_.setTooltip(presetState_.getText());
    const auto canChoose = state_.assetEditingAvailable && !chooserActive_ && !presetDialogOpen_;
    selectAmp_.setEnabled(canChoose && state_.namAvailable);
    selectCab_.setEnabled(canChoose);
    selectAmp_.setTooltip(state_.namAvailable ? "Pick a NAM capture from the library, or add a file to it" : "NAM backend is not enabled in this build");
    selectCab_.setTooltip("Pick a Cab IR from the library, or add a WAV file to it (mono or stereo, at the processing sample rate)");
    const auto fileLabel = [](juce::Label &label, const std::string &path) {
        label.setText(path.empty() ? "None" : juce::File(juce::String(path)).getFileName(), juce::dontSendNotification);
        label.setTooltip(juce::String(path));
    };
    fileLabel(ampFile_, state_.ampPath);
    fileLabel(cabFile_, state_.cabPath);
    const bool changing = state_.pending || state_.assetLoading;
    const bool showChain = state_.supportedGain || changing;
    syncModuleButtons();
    junctionNodes_.clear();
    for (const auto &junction : state_.junctions)
        if (!junction.parameters.empty())
            junctionNodes_.push_back({junction.instanceId, "utility.merge", {}, -1, junction.parameters});
    // A held state predates the edit being waited for: wait for a full reading.
    if (pendingSlot_ >= 0 && state_.editToken && !held) {
        for (const auto &node : state_.nodes)
            if (node.slot == pendingSlot_) selected_ = node.instanceId;
        pendingSlot_ = -1;
    }
    if (!pendingSelect_.empty() && shownNode(pendingSelect_) && state_.editToken && !held) {
        selected_ = std::exchange(pendingSelect_, {});
    }
    if (!changing && (!inspected(selected_) || !showChain)) selected_ = "g";
    const auto *selected = inspected(selected_);
    const bool canSelect = state_.supportedGain && !state_.editorBusy && !chooserActive_ && !presetDialogOpen_;
    for (auto &button : modules_) {
        const auto *node = shownNode(button->instanceId);
        const bool level = isLevel(button->instanceId);
        button->setVisible(showChain && node && (node->slot >= 0 || level));
        button->setEnabled(canSelect);
        button->setToggleState(button->instanceId == selected_, juce::dontSendNotification);
        bool bypassed = false;
        if (node)
            for (const auto &parameter : node->parameters)
                bypassed = bypassed || (parameter.id == "bypass" && parameter.value != 0);
        if (button->bypassed != bypassed) { button->bypassed = bypassed; button->repaint(); }
        if (node && level) {
            const auto marker = markerOf(state_, button->instanceId);
            button->setButtonText(marker ? marker->title() : juce::String("IN"));
            button->setName(moduleTitle(*node));
            button->setTooltip(moduleTitle(*node) + ". Click to set it.");
        } else if (node) {
            button->setButtonText(moduleCaption(node->typeId));
            button->setName(moduleTitle(*node) + " module");
            button->setTooltip(moduleTitle(*node) + (bypassed ? " (bypassed)" : "") +
                               ". Click to edit, double-click to bypass, right-click for more. "
                               "Drag to an empty cell to move it there in the chain, or onto another module to swap.");
        }
    }
    const bool selectedAmp = showChain && selected && isAmp(selected->typeId);
    const bool selectedCab = showChain && selected && isCab(selected->typeId);
    const bool levelSelected = isLevel(selected_);
    gain_.setVisible(showChain && levelSelected);
    ampFile_.setVisible(selectedAmp);
    cabFile_.setVisible(selectedCab);
    if (selectedAmp) fileLabel(ampFile_, selected->assetPath);
    if (selectedCab) fileLabel(cabFile_, selected->assetPath);
    // Choose replaces the file of the picker-managed "amp" / "cab" modules.
    selectAmp_.setVisible(state_.ampPath.empty() || selectedAmp);
    selectCab_.setVisible(state_.cabPath.empty() || selectedCab);
    removeAmp_.setVisible(selectedAmp);
    removeCab_.setVisible(selectedCab);
    // An analyser module: its spectrum on demand; the view goes when its module does.
    const bool matcher = showChain && selected && selected->typeId == "eq.tonematch";
    for (auto &button : toneMatch_) button.setVisible(matcher);
    const bool looper = showChain && selected && selected->typeId == "tool.looper";
    for (auto &button : looper_) button.setVisible(looper);
    for (std::size_t b = 0; b < channels_.size(); ++b) {
        const bool shown = showChain && selected && b < selected->channels;
        channels_[b].setVisible(shown);
        channels_[b].setToggleState(shown && selected->channel == static_cast<std::int32_t>(b), juce::dontSendNotification);
        channels_[b].setEnabled(state_.editToken.has_value() && !chooserActive_ && !presetDialogOpen_);
    }
    const bool analyser = showChain && selected && selected->typeId == "analysis.rta";
    spectrum_.setVisible(analyser);
    if (!analyser_.shown().empty() && !shownNode(analyser_.shown())) analyser_.show({});
    // A Cab's second microphone: its file (Dual pickup on the knobs' second page uses it).
    const bool cabWithMics = selectedCab && selected->typeId == "cab.ir";
    micB_.setVisible(cabWithMics);
    micB_.setEnabled(state_.editToken.has_value() && state_.assetEditingAvailable && !chooserActive_ && !presetDialogOpen_);
    if (cabWithMics) {
        micB_.setButtonText(selected->assetPathB.empty() ? "Mic B..." : "Mic B: " + juce::File(juce::String(selected->assetPathB)).getFileNameWithoutExtension());
        micB_.setTooltip(selected->assetPathB.empty() ? "Choose the second microphone's IR (set Mode to Dual on the knobs' second page to hear it)"
                                                      : "Mic B: " + juce::String(selected->assetPathB));
    }
    removeAmp_.setEnabled(canChoose && (selectedAmp || !state_.ampPath.empty()));
    removeCab_.setEnabled(canChoose && (selectedCab || !state_.cabPath.empty()));
    // Position among the grid modules (the level trims are not swap partners).
    std::ptrdiff_t index = -1, gridModules = 0;
    for (const auto &node : state_.nodes) {
        if (isLevel(node.instanceId)) continue;
        if (node.instanceId == selected_) index = gridModules;
        ++gridModules;
    }
    const bool junctionSelected = selected && !shownNode(selected_);
    const bool canEdit = canSelect && state_.editToken && (index >= 0 || junctionSelected);
    const bool canStep = canSelect && state_.editToken.has_value();
    for (std::size_t i = 0; i < scenes_.size(); ++i) {
        scenes_[i].setEnabled(canStep);
        scenes_[i].setToggleState(state_.scene == static_cast<std::int32_t>(i), juce::dontSendNotification);
    }
    undo_.setEnabled(canStep && state_.canUndo);
    redo_.setEnabled(canStep && state_.canRedo);
    swapPrev_.setVisible(showChain && gridModules > 1);
    swapNext_.setVisible(showChain && gridModules > 1);
    swapPrev_.setEnabled(canEdit && index > 0);
    swapNext_.setEnabled(canEdit && index >= 0 && index + 1 < gridModules);
    inspectorTitle_.setText(!showChain || !selected ? "Rig controls unavailable"
                                                    : moduleTitle(*selected) +
                                                          (selected->channels && selected->channel >= 0
                                                               ? juce::String("  |  Channel ") + juce::String::charToString(static_cast<juce::juce_wchar>('A' + selected->channel))
                                                               : juce::String{}) +
                                                          (selected->sceneIgnore ? "  |  Ignores Scenes" : ""),
                            juce::dontSendNotification);
    // A tone match: how much of each side it has captured, and which it is capturing.
    if (showChain && selected && selected->typeId == "eq.tonematch")
        if (const auto reading = processor_.readToneMatch(selected->instanceId))
            inspectorTitle_.setText(inspectorTitle_.getText() + "  |  Ref " + juce::String(reading->referenceSeconds, 1) + " s" +
                                        (reading->capturingReference ? " (capturing)" : "") + ", Local " +
                                        juce::String(reading->localSeconds, 1) + " s" + (reading->capturingLocal ? " (capturing)" : ""),
                                    juce::dontSendNotification);
    // A looper: its transport and loop length beside the title.
    if (showChain && selected && selected->typeId == "tool.looper")
        if (const auto reading = processor_.readLooper(selected->instanceId)) {
            static constexpr std::array<const char *, 5> states{"Empty", "Recording", "Playing", "Overdub", "Stopped"};
            const double rate = processor_.getSampleRate() > 0 ? processor_.getSampleRate() : 48000;
            inspectorTitle_.setText(inspectorTitle_.getText() + "  |  " + states[std::clamp(reading->state, 0, 4)] +
                                        (reading->length ? "  " + juce::String(reading->length / rate, 1) + " s" : juce::String{}),
                                    juce::dontSendNotification);
        }
    // An IN marker: its level, and beside it the endpoint's channel and threshold (01).
    const EditorNode *knobNode = levelSelected ? nullptr : selected;
    int knobShift = 0;
    if (levelSelected)
        if (const auto marker = markerOf(state_, selected_); marker && marker->input)
            if (!marker->shown.parameters.empty()) {
                markerKnobs_ = {marker->shown.endpointId, "utility.input", {}, -1, marker->shown.parameters};
                knobNode = &markerKnobs_;
                knobShift = 2;
            }
    configureKnobs(knobNode, showChain, knobShift);
    const bool generic = showChain && selected && !levelSelected && !selectedAmp && !selectedCab;
    // Models of the selected module's family, when it has one.
    std::vector<std::string> models;
    juce::StringArray modelNames;
    if (generic)
        for (const auto &type : BesselProcessor::editorModuleTypes())
            if (type.typeId == selected->typeId && isModelFamily(type.category))
                for (const auto &other : BesselProcessor::editorModuleTypes())
                    if (other.category == type.category) { models.push_back(other.typeId); modelNames.add(other.title); }
    model_.setVisible(!models.empty());
    model_.setEnabled(canEdit);
    if (!models.empty()) {
        if (models != modelTypes_) {
            modelTypes_ = models;
            model_.clear(juce::dontSendNotification);
            model_.addItemList(modelNames, 1);
        }
        const auto current = std::find(models.begin(), models.end(), selected->typeId);
        model_.setSelectedItemIndex(static_cast<int>(current - models.begin()), juce::dontSendNotification);
    } else modelTypes_.clear();
    removeModule_.setVisible(generic);
    removeModule_.setEnabled(canEdit);
    // The Gain readout line belongs to the host-mapped Gain knob (not to a module with knobs).
    stateLabel_.setVisible(!generic && !selectedAmp && !selectedCab);
    juce::String assetStatus;
    if (state_.assetLoading) assetStatus = "Preparing assets... Current chain preserved.";
    else if (state_.editorBusy) assetStatus = juce::String(state_.presetStatus);
    else if (state_.pending) assetStatus = "Waiting for audio from the host to apply this chain (start playback or select the track).";
    else if (!state_.error.empty()) assetStatus = "Error: " + juce::String(state_.error);
    else if (assetNote_.isNotEmpty()) assetStatus = assetNote_;
    else if (!state_.assetEditingAvailable) assetStatus = "This rig cannot be edited here yet.";
    else assetStatus = state_.prepared ? "Assets applied" : "Ready for 48 kHz / audio off";
    // A failed request must not pass unnoticed.
    const bool failed = !state_.assetLoading && !state_.editorBusy && !state_.pending &&
        (!state_.error.empty() || assetNote_.isNotEmpty());
    assetState_.setColour(juce::Label::textColourId, failed ? pal.danger : ink);
    assetState_.setFont(juce::FontOptions(failed ? 15.f : 13.f, failed ? juce::Font::bold : juce::Font::plain));
    assetState_.setText(assetStatus, juce::dontSendNotification);
    assetState_.setTooltip(state_.assetLoading || state_.pending
        ? "Requested NAM: " + juce::String(state_.requestedAmpPath) + "\nRequested IR: " + juce::String(state_.requestedCabPath)
        : assetStatus);
    gain_.setEnabled(state_.supportedGain);
    float shownLevel = state_.requestedGain;
    if (isLevel(selected_) && selected_ != inputLevelId)
        if (const auto *node = shownNode(selected_))
            for (const auto &parameter : node->parameters)
                if (parameter.id == "gain") shownLevel = parameter.value;
    if (!gesture_ && !gain_.isMouseButtonDown()) gain_.setValue(toDb(shownLevel), juce::dontSendNotification);
    juce::String status = "Requested " + number(state_.requestedGain);
    if (!state_.error.empty()) status += "  |  Error: " + juce::String(state_.error);
    else if (state_.assetLoading) status = "Preparing assets - Gain editing paused";
    else if (state_.pending) status = "Applying rig - Gain editing paused";
    else if (!state_.supportedGain) status = "This rig is not supported by the first editor. Gain editing unavailable.";
    else if (!state_.prepared || !state_.appliedGain) status += "  |  Waiting for audio";
    else {
        status += "  |  Applied " + number(*state_.appliedGain);
        if (std::abs(state_.requestedGain - *state_.appliedGain) > .0001f) status += "  |  Pending";
    }
    stateLabel_.setText(status, juce::dontSendNotification);
    const bool tunerShown = tuner_.getToggleState();
    // Mutes only while it can be seen: a hidden window never leaves the track silent.
    // (An editor in no window at all, as in tests, counts as seen.)
    processor_.setTunerShown(tunerShown && isVisible() && (getPeer() == nullptr || isShowing()));
    tunerOverlay_.setVisible(tunerShown);
    if (mapPanel_.isVisible()) mapPanel_.sync();
    if (livePanel_.isVisible()) livePanel_.sync(state_);
    smallTuner_.setVisible(smallTunerOn_);
    // The small tuner reads at most ten times a second (the analysis takes a few ms).
    if (const auto now = juce::Time::getMillisecondCounterHiRes(); smallTunerOn_ && now - smallTunerAt_ >= 100) {
        smallTunerAt_ = now;
        const auto reading = tunerShown ? tunerReading_ : processor_.readTuner();
        smallTuner_.setText(reading ? juce::String(reading->note) + juce::String(reading->octave) + "  " +
                                          (reading->cents >= 0 ? "+" : "") + juce::String(juce::roundToInt(reading->cents)) + " cents"
                                    : juce::String("-"),
                            juce::dontSendNotification);
    }
    // A footswitch asked for the tuner: shown or hidden as its button would.
    const bool toggled = tunerToggles_ && *tunerToggles_ != state_.tunerToggles;
    tunerToggles_ = state_.tunerToggles;
    if (toggled) {
        showTuner(!tuner_.getToggleState()); // Refreshes again, with the count seen.
        return;
    }
    tunerReading_ = tunerShown ? processor_.readTuner() : std::nullopt;
    auto next = processor_.readMeters();
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (next.sequence == 0) { lastSequence_ = 0; observedCallback_ = false; }
    if (next.sequence != lastSequence_ && next.sequence != 0) {
        lastSequence_ = next.sequence;
        lastCallbackMs_ = now;
        observedCallback_ = true;
    }
    callbackFresh_ = state_.prepared && observedCallback_ && next.sequence != 0 && now - lastCallbackMs_ <= 300;
    meters_ = callbackFresh_ ? next : MeterFrame{};
    meterIn_.setText(callbackFresh_ ? "Peak " + db(meters_.inputPeak) + "\nRMS " + db(meters_.inputRms)
                                  : "No audio callback", juce::dontSendNotification);
    meterOut_.setText(callbackFresh_ ? "Peak " + db(meters_.outputPeak) + "\nRMS " + db(meters_.outputRms)
                                   : "No audio callback", juce::dontSendNotification);
    resized();
    repaint();
}
void BesselEditor::resized() {
    const auto sx = getWidth() / 1000.0f, sy = getHeight() / 760.0f;
    const auto bounds = [=](juce::Component &c, int x, int y, int w, int h) {
        c.setBounds(juce::roundToInt(x * sx), juce::roundToInt(y * sy),
                    juce::roundToInt(w * sx), juce::roundToInt(h * sy));
    };
    tunerOverlay_.setBounds(getLocalBounds());
    savePanel_.setBounds(getLocalBounds());
    mapPanel_.setBounds(getLocalBounds());
    livePanel_.setBounds(getLocalBounds());
    globalPanel_.setBounds(getLocalBounds());
    // Header (0-64): brand, preset, Scenes, meters. Toolbar (64-96): the
    // menus and the quick buttons. Status line at the foot (738-760).
    bounds(preset_, 190, 24, 220, 32);
    bounds(save_, 416, 24, 60, 32);
    bounds(saveAs_, 480, 24, 76, 32);
    bounds(meterIn_, 724, 20, 116, 38);
    bounds(meterOut_, 860, 20, 116, 38);
    for (std::size_t m = 0; m < menus_.size(); ++m)
        bounds(menus_[m], 18 + static_cast<int>(m) * 64, 68, m + 1 == menus_.size() ? 68 : 60, 24);
    bounds(undo_, 294, 68, 52, 24);
    bounds(redo_, 350, 68, 52, 24);
    bounds(tap_, 416, 68, 46, 24);
    bounds(library_, 532, 68, 76, 24);
    bounds(midi_, 612, 68, 50, 24);
    bounds(live_, 666, 68, 50, 24);
    bounds(tuner_, 720, 68, 58, 24);
    bounds(smallTuner_, 826, 70, 150, 20);
    bounds(presetState_, 24, 740, 700, 18);
    bounds(gain_, 38, 575, 144, 142);
    bounds(inspectorTitle_, 24, 536, 700, 32);
    bounds(stateLabel_, 212, 660, 758, 28);
    // On the title line: NAM, Cab and IR Player modules have knobs of their own.
    bounds(ampFile_, 430, 536, 318, 32);
    bounds(cabFile_, 430, 536, 318, 32);
    // On the selected NAM / Cab module in the inspector; otherwise in the top
    // bar, to add the rig's own one.
    const auto *shownSelected = shownNode(selected_);
    if (shownSelected && isAmp(shownSelected->typeId)) bounds(selectAmp_, 757, 590, 131, 28);
    else bounds(selectAmp_, 700, 99, 132, 24);
    if (shownSelected && isCab(shownSelected->typeId)) bounds(selectCab_, 757, 590, 131, 28);
    else bounds(selectCab_, 844, 99, 132, 24);
    bounds(removeAmp_, 899, 590, 77, 28);
    bounds(removeCab_, 899, 590, 77, 28);
    bounds(micB_, 870, 626, 106, 28);
    bounds(spectrum_, 870, 626, 106, 28);
    for (std::size_t b = 0; b < looper_.size(); ++b) bounds(looper_[b], 430 + static_cast<int>(b) * 64, 538, 60, 26);
    for (std::size_t b = 0; b < toneMatch_.size(); ++b) bounds(toneMatch_[b], 430 + static_cast<int>(b) * 104, 538, 100, 26);
    bounds(analyser_, 24, 126, 952, 396); // Over the grid, below its caption.
    for (std::size_t i = 0; i < knobCount; ++i) {
        const auto column = static_cast<int>(i) + knobShift_;
        bounds(knobs_[i], 30 + column * 118, 580, 108, 108);
        bounds(automate_[i], 30 + column * 118 + 84, 580, 26, 16);
        bounds(learn_[i], 30 + column * 118 + 84, 598, 26, 16);
    }
    // Under the file buttons (Choose / Remove) of a NAM, Cab or IR Player module, in their place otherwise.
    bounds(bypass_, 757, ampFile_.isVisible() || cabFile_.isVisible() ? 626 : 590, 110, 28);
    bounds(removeModule_, 899, 590, 77, 28);
    // Below the bypass when the file buttons push it down.
    const int pageY = ampFile_.isVisible() || cabFile_.isVisible() ? 662 : 630;
    bounds(pagePrev_, 757, pageY, 30, 26);
    bounds(pageLabel_, 790, pageY, 76, 26);
    bounds(pageNext_, 869, pageY, 30, 26);
    bounds(model_, 420, 538, 240, 28);
    for (std::size_t i = 0; i < scenes_.size(); ++i)
        bounds(scenes_[i], 572 + static_cast<int>(i) * 34, 24, 30, 32);
    bounds(swapPrev_, 757, 540, 106, 26);
    bounds(swapNext_, 870, 540, 106, 26);
    const int side = juce::jmax(34, juce::roundToInt(48 * juce::jmin(sx, sy)));
    for (auto &button : modules_) {
        const auto *node = shownNode(button->instanceId);
        const auto marker = isLevel(button->instanceId) ? markerOf(state_, button->instanceId) : std::nullopt;
        const auto centre = marker ? markerPoint(marker->input, marker->pair)
                          : cellCentre(node && node->slot >= 0 ? node->slot : 0);
        button->setBounds(juce::roundToInt(centre.x * sx) - side / 2,
                          juce::roundToInt(centre.y * sy) - side / 2, side, side);
    }
    bounds(assetState_, 212, 693, 540, 36);
    for (std::size_t b = 0; b < channels_.size(); ++b) bounds(channels_[b], 757 + static_cast<int>(b) * 55, 698, 51, 26);
    syncCableHandles();
}
void BesselEditor::paint(juce::Graphics &g) {
    g.fillAll(paper);
    g.addTransform(juce::AffineTransform::scale(getWidth() / 1000.0f, getHeight() / 760.0f));
    auto text = [&](juce::String s, float x, float y, float w, float h, float size, bool bold = false) {
        g.setColour(ink);
        g.setFont(juce::FontOptions(juce::jmax(size, 10.0f * 1000 / getWidth()), bold ? juce::Font::bold : juce::Font::plain));
        g.drawText(s, juce::Rectangle<float>(x, y, w, h), juce::Justification::centredLeft, true);
    };
    const auto caption = [&](juce::String s, float x, float y, float w) {
        g.setColour(pal.muted);
        g.setFont(juce::FontOptions(juce::jmax(10.0f, 10.0f * 1000 / getWidth()), juce::Font::bold));
        g.drawText(s, juce::Rectangle<float>(x, y, w, 16), juce::Justification::centredLeft, true);
    };
    g.setColour(pal.panel);
    g.fillRect(0, 0, 1000, 96);
    g.fillRect(0, 525, 1000, 235);
    g.setColour(line);
    for (int y : {64, 96, 525, 738}) g.drawHorizontalLine(y, 0, 1000);
    for (float x : {286.f, 409.f, 524.f}) g.drawVerticalLine(juce::roundToInt(x), 72, 88);
    text("B E S S E L", 24, 10, 150, 30, 22, true);
    g.setColour(accent);
    g.fillEllipse(126, 31, 5, 5);
    caption("HANKEL DSP", 24, 38, 160);
    g.setColour(pal.muted);
    g.setFont(juce::FontOptions(juce::jmax(8.0f, 8.0f * 1000 / getWidth())));
    g.drawText("AMP MODELING & MULTI-EFFECTS", juce::Rectangle<float>(24, 50, 160, 12), juce::Justification::centredLeft, true);
    caption("PRESET", 190, 6, 100);
    caption("SCENE", 572, 6, 100);
    text("--", 468, 68, 22, 24, 13, true); // The tempo: Tap comes later.
    caption("BPM", 490, 72, 32);
    const auto meter = [&](float x, juce::String name, float value) {
        caption(name, x, 4, 40);
        g.setColour(line); g.fillRoundedRectangle(x + 36, 10, 80, 5, 2);
        g.setColour(accent); g.fillRoundedRectangle(x + 36, 10, 80 * juce::jlimit(0.0f, 1.0f, value), 5, 2);
    };
    meter(724, "IN", meters_.inputPeak); meter(860, "OUT", meters_.outputPeak);
    // A rig waiting for the host's next audio block is drawn too, dimmed.
    const bool waiting = !state_.supportedGain && (state_.pending || state_.assetLoading) &&
                         !state_.connections.empty();
    caption("SIGNAL GRID", 24, 102, 110);
    text(state_.supportedGain ? cable_ ? "Click a module, empty cell, IN or OUT to end the cable  |  Esc: cancel"
                              : "Click: add  |  +: draw a cable  |  double-click: bypass / fill a shunt  |  drag: move"
         : waiting ? "Waiting for audio from the host to finish loading"
                   : "Rig controls unavailable while loading or unsupported",
         136, 100, 560, 20, 10);
    // Four rows are spatial cells, never simulated physical input/output buses.
    // A cell's position never implies a connection: wires come from the rig.
    for (std::int32_t slot = 0; slot < gridSlots; ++slot) {
        const auto c = cellCentre(slot);
        g.setColour(line.withAlpha(.6f));
        g.drawEllipse(c.x - 14, c.y - 14, 28, 28, 1);
        g.drawLine(c.x - 4, c.y, c.x + 4, c.y, 1);
        g.drawLine(c.x, c.y - 4, c.x, c.y + 4, 1);
    }
    if (state_.supportedGain || waiting) {
        if (waiting) g.setOpacity(.55f);
        g.setColour(waiting ? accent.withAlpha(.55f) : accent);
        for (const auto &wire : state_.connections) {
            const auto points = wirePoints(wire);
            if (points.empty()) continue;
            juce::Path path;
            path.startNewSubPath(points.front());
            for (std::size_t i = 1; i < points.size(); ++i) path.lineTo(points[i]);
            g.strokePath(path, juce::PathStrokeType(2, juce::PathStrokeType::curved));
            // Arrowhead where the wire meets its destination: direction is explicit.
            const auto end = points.back(), before = points[points.size() - 2];
            const auto length = end.getDistanceFrom(before);
            const bool intoJunction = std::any_of(state_.junctions.begin(), state_.junctions.end(),
                [&](const EditorJunction &j) { return j.instanceId == wire.destinationId; });
            if (length > 1 && !intoJunction) {
                const auto unit = (end - before) / length;
                const auto tip = end - unit * (atOutputMarker(end) ? 21.f : isShunt(wire.destinationId) ? 7.f : 25.f);
                const juce::Point<float> normal{-unit.y, unit.x};
                juce::Path head;
                head.addTriangle(tip, tip - unit * 8.f + normal * 4.5f, tip - unit * 8.f - normal * 4.5f);
                g.fillPath(head);
            }
        }
        // With drawn cables, a module or shunt missing its input or output
        // cable is marked where the signal stops.
        if (cablesDrawn())
            for (const auto &node : state_.nodes) {
                if (node.slot < 0) continue;
                const auto c = cellCentre(node.slot);
                const auto has = [&](bool in) {
                    return std::any_of(state_.connections.begin(), state_.connections.end(), [&](const Connection &w) {
                        return (in ? w.destinationId : w.sourceId) == node.instanceId;
                    });
                };
                const float r = node.typeId == "utility.shunt" ? 9.f : 27.f;
                g.setColour(pal.danger);
                for (const bool in : {true, false})
                    if (!has(in)) {
                        const auto x = c.x + (in ? -r : r);
                        g.drawLine(x - 4, c.y - 4, x + 4, c.y + 4, 2);
                        g.drawLine(x - 4, c.y + 4, x + 4, c.y - 4, 2);
                    }
                g.setColour(accent);
            }
        // While a cable is drawn, the cells it may end in are ringed.
        if (cable_) {
            const auto *from = shownNode(cable_->id);
            const auto marker = from && from->slot >= 0 ? std::nullopt : markerOf(state_, cable_->id);
            const auto column = marker ? (marker->input ? -1 : gridColumns)
                              : from && from->slot >= 0 ? gridColumn(from->slot) : -1;
            g.setColour(accent.withAlpha(.3f));
            const auto occupied = [&](std::int32_t slot) {
                return std::any_of(state_.nodes.begin(), state_.nodes.end(), [&](const EditorNode &n) { return n.slot == slot; });
            };
            // Outgoing: any later cell (an empty one takes a shunt); incoming:
            // only modules in earlier cells. The rules decide the rest.
            // A module shows the port the cable takes: its input on the
            // left, or its output on the right.
            for (std::int32_t slot = 0; slot < gridSlots; ++slot)
                if (cable_->outgoing ? gridColumn(slot) > column : gridColumn(slot) < column && occupied(slot)) {
                    const auto c = cellCentre(slot);
                    if (!occupied(slot)) { g.drawEllipse(c.x - 17, c.y - 17, 34, 34, 1.5f); continue; }
                    const auto x = c.x + (cable_->outgoing ? -31.f : 31.f);
                    g.setColour(accent.withAlpha(.85f));
                    g.fillEllipse(x - 6, c.y - 6, 12, 12);
                    g.setColour(pal.onAccent);
                    g.drawLine(x - 3.5f, c.y, x + 3.5f, c.y, 1.5f);
                    g.drawLine(x, c.y - 3.5f, x, c.y + 3.5f, 1.5f);
                    g.setColour(accent.withAlpha(.3f));
                }
            g.setColour(accent);
        }
        // Forks and joins: a dot where the paths part and meet.
        for (const auto &junction : state_.junctions)
            if (const auto point = pointOf(junction.instanceId, junction.split)) {
                g.setColour(waiting ? accent.withAlpha(.55f) : accent);
                g.fillEllipse(point->x - 5, point->y - 5, 10, 10);
            }
        // IN1-4 and OUT1-4: filled while in use (IN1 / OUT1 always), an
        // outline while free, faint where this plug-in carries no audio.
        for (std::int32_t pair = 0; pair < interfacePairs; ++pair)
            for (const bool input : {true, false}) {
                const Marker marker{input, pair, (input ? state_.inputs : state_.outputs)[static_cast<std::size_t>(pair)]};
                const auto point = markerPoint(input, pair);
                const bool used = pair == 0 || !marker.shown.endpointId.empty();
                const auto colour = marker.shown.available ? accent : accent.withAlpha(.35f);
                float level = 1;
                const auto levelId = interfaceLevelId(input, pair);
                if (pair == 0 && input) level = state_.requestedGain;
                else if (const auto *node = shownNode(levelId))
                    for (const auto &parameter : node->parameters)
                        if (parameter.id == "gain") level = parameter.value;
                if (used) {
                    g.setColour(ink); g.setFont(juce::FontOptions(10));
                    g.drawText(levelText(toDb(level)), juce::Rectangle<float>(point.x - 40, point.y + 22, 80, 12),
                               juce::Justification::centred);
                    g.setColour(colour); g.fillEllipse(point.x - 20, point.y - 20, 40, 40);
                    g.setColour(marker.shown.available ? pal.onAccent : pal.muted);
                } else {
                    g.setColour(colour); g.drawEllipse(point.x - 19, point.y - 19, 38, 38, 1.5f);
                    g.setColour(marker.shown.available ? accent : pal.muted);
                }
                g.setFont(juce::FontOptions(10, juce::Font::bold));
                g.drawText(marker.title(), juce::Rectangle<float>(point.x - 20, point.y - 20, 40, 40),
                           juce::Justification::centred);
            }
        g.setColour(ink);
        g.setFont(juce::FontOptions(juce::jmax(11.0f, 10.0f * 1000 / getWidth())));
        for (const auto &node : state_.nodes) {
            if (node.slot < 0 || node.typeId == "utility.shunt") continue;
            const auto c = cellCentre(node.slot);
            const auto title = moduleTitle(node);
            // The name sits on a paper strip so a wire in the gap stays behind it.
            // One column wide; a longer name is shortened.
            const auto room = gridStepX - 4;
            const auto width = juce::jmin(room, juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), title) + 8);
            g.setColour(paper);
            g.fillRect(juce::Rectangle<float>(c.x - width / 2, c.y + 25, width, 16));
            g.setColour(ink);
            g.drawText(title, juce::Rectangle<float>(c.x - room / 2, c.y + 24, room, 18),
                       juce::Justification::centred, true);
        }
    } else text("The loaded rig cannot be edited here yet.", 30, 301, 700, 30, 16);
    if (gain_.isVisible()) text("Level", 82, 568, 80, 22, 13);
    if (model_.isVisible()) text("MODEL", 368, 542, 50, 20, 10, true);
    g.setColour(ink);
    g.setFont(juce::FontOptions(juce::jmax(12.0f, 10.0f * 1000 / getWidth())));
    for (std::size_t i = 0; i < knobCount; ++i)
        if (knobs_[i].isVisible())
            g.drawText(knobs_[i].getName(),
                       juce::Rectangle<float>(30.f + static_cast<float>(static_cast<int>(i) + knobShift_) * 118, 564, 108, 16),
                       juce::Justification::centred, true);
    if (ampFile_.isVisible()) text("File", 380, 538, 48, 28, 13);
    if (cabFile_.isVisible()) text("File", 380, 538, 48, 28, 13);
    {
        static constexpr std::array<const char *, 4> names{"Night", "Day", "Follow system", "Custom"};
        g.setColour(pal.muted);
        g.setFont(juce::FontOptions(juce::jmax(10.0f, 10.0f * 1000 / getWidth())));
        g.drawText("Appearance: " + juce::String(names[static_cast<std::size_t>(shownAppearance_)]),
                   juce::Rectangle<float>(760, 740, 216, 18), juce::Justification::centredRight, true);
    }
}
void BesselEditor::paintOverChildren(juce::Graphics &g) {
    if (!dragging_) return;
    // Preview only: the rig changes when the processor reports the edit applied.
    const auto *target = moduleAt(dragAt_, nullptr);
    if (target && target->instanceId != dragId_) {
        g.setColour(ink);
        g.drawEllipse(target->getBounds().toFloat().expanded(3), 2);
    } else if (const auto slot = cellAt(dragAt_); slot >= 0 && !target) {
        const auto c = cellCentre(slot);
        const auto sx = getWidth() / 1000.0f, sy = getHeight() / 760.0f;
        g.setColour(accent);
        g.drawEllipse(c.x * sx - 18, c.y * sy - 18, 36, 36, 2);
    }
    g.setColour(accent.withAlpha(.55f));
    g.fillEllipse(static_cast<float>(dragAt_.x) - 20, static_cast<float>(dragAt_.y) - 20, 40, 40);
}

// Tuner layer ----------------------------------------------------------------
BesselEditor::TunerOverlay::TunerOverlay(BesselEditor &owner) : owner_(owner) {
    mute_.setComponentID("tunerMute");
    thru_.setComponentID("tunerThru");
    lower_.setComponentID("tunerReferenceDown");
    higher_.setComponentID("tunerReferenceUp");
    mute_.setTooltip("Silence the output while the tuner is shown");
    thru_.setTooltip("Keep the output playing while the tuner is shown");
    lower_.setTooltip("Lower the reference pitch of A4 by 1 Hz");
    higher_.setTooltip("Raise the reference pitch of A4 by 1 Hz");
    for (auto *button : {&mute_, &thru_}) {
        button->setClickingTogglesState(true);
        button->setRadioGroupId(1);
    }
    mute_.onClick = [this] { owner_.processor_.setTunerMutes(true); owner_.saveTuner(); sync(); };
    thru_.onClick = [this] { owner_.processor_.setTunerMutes(false); owner_.saveTuner(); sync(); };
    const auto step = [this](double by) {
        owner_.processor_.setTunerReference(std::round(owner_.processor_.tunerReference()) + by);
        owner_.saveTuner();
        sync();
        repaint();
    };
    lower_.onClick = [step] { step(-1); };
    higher_.onClick = [step] { step(1); };
    for (auto *button : {&mute_, &thru_, &lower_, &higher_}) addAndMakeVisible(button);
}
void BesselEditor::showGlobalPanel() {
    cable_.reset();
    globalPanel_.sync();
    globalPanel_.setVisible(true);
    globalPanel_.toFront(true);
}
void BesselEditor::timerCallback() {
    followSystemAppearance();
    if (paletteSeen_ != appearanceGeneration()) applyTheme();
    refreshFromProcessor();
}
void BesselEditor::applyTheme() {
    paletteSeen_ = appearanceGeneration();
    applyPalette(look_, pal);
    // Explicit slider colours are copied into a text box when it is made: set them first, as
    // the look-and-feel change below makes the text boxes again.
    std::vector<juce::Slider *> sliders{&gain_};
    for (auto &knob : knobs_) sliders.push_back(&knob);
    for (auto *slider : sliders) {
        slider->setColour(juce::Slider::textBoxTextColourId, ink);
        slider->setColour(juce::Slider::textBoxBackgroundColourId, pal.field);
        slider->setColour(juce::Slider::textBoxOutlineColourId, line);
    }
    setupNote_.setColour(juce::Label::backgroundColourId, pal.field);
    sendLookAndFeelChange();
    // A text field keeps the colour its text was typed in, and its placeholder's: recolour both.
    std::function<void(juce::Component &)> recolour = [&](juce::Component &c) {
        if (auto *field = dynamic_cast<juce::TextEditor *>(&c)) {
            field->applyColourToAllText(field->findColour(juce::TextEditor::textColourId), true);
            if (field->getTextToShowWhenEmpty().isNotEmpty())
                field->setTextToShowWhenEmpty(field->getTextToShowWhenEmpty(), pal.muted);
        }
        for (auto *child : c.getChildren()) recolour(*child);
    };
    recolour(*this);
    for (auto *child : gain_.getChildren())
        if (auto *label = dynamic_cast<juce::Label *>(child)) {
            label->setColour(juce::Label::textColourId, ink);
            label->setColour(juce::Label::textWhenEditingColourId, ink);
            label->setColour(juce::TextEditor::textColourId, ink);
            label->setColour(juce::TextEditor::backgroundColourId, pal.field);
        }
    repaint();
}
void BesselEditor::applyDisplay(const GlobalSettings &g) {
    useAppearance(g);
    if (shownAppearance_ != g.appearance) { shownAppearance_ = g.appearance; repaint(); }
    if (paletteSeen_ != appearanceGeneration()) applyTheme();
    smallTunerOn_ = g.smallTuner;
    // Only a new size resizes: another Global Setup change leaves a window the user resized.
    if (g.displayScale != displayScale_) {
        displayScale_ = g.displayScale;
        setSize(1000 * displayScale_ / 100, 760 * displayScale_ / 100);
    }
    tunerOverlay_.sync();
    refreshFromProcessor();
}
void BesselEditor::saveTuner() {
    GlobalSetup setup;
    auto global = setup.read();
    global.tunerReference = processor_.tunerReference();
    global.tunerMutes = processor_.tunerMutes();
    setup.write(global);
}
void BesselEditor::TunerOverlay::sync() {
    const bool mutes = owner_.processor_.tunerMutes();
    mute_.setToggleState(mutes, juce::dontSendNotification);
    thru_.setToggleState(!mutes, juce::dontSendNotification);
    const auto reference = owner_.processor_.tunerReference();
    lower_.setEnabled(reference > BesselProcessor::tunerReferenceMin);
    higher_.setEnabled(reference < BesselProcessor::tunerReferenceMax);
}
juce::Rectangle<float> BesselEditor::TunerOverlay::panel() const {
    const auto sx = getWidth() / 1000.0f, sy = getHeight() / 760.0f;
    return {250 * sx, 154 * sy, 500 * sx, 320 * sy}; // In the grid band.
}
void BesselEditor::TunerOverlay::resized() {
    const auto sx = getWidth() / 1000.0f, sy = getHeight() / 760.0f;
    const auto area = panel();
    const auto at = [&](juce::Component &c, float x, float w) {
        c.setBounds(juce::Rectangle<float>(area.getX() + x * sx, area.getBottom() - 46 * sy, w * sx, 30 * sy).toNearestInt());
    };
    at(lower_, 24, 30);
    at(higher_, 174, 30);
    at(mute_, 340, 64);
    at(thru_, 410, 64);
}
void BesselEditor::TunerOverlay::mouseDown(const juce::MouseEvent &event) {
    // Inside the panel a click does nothing; anywhere else it closes the tuner.
    if (!panel().contains(event.position)) owner_.showTuner(false);
}
void BesselEditor::TunerOverlay::paint(juce::Graphics &g) {
    const auto sx = getWidth() / 1000.0f, sy = getHeight() / 760.0f;
    const auto green = pal.ok;
    g.fillAll(juce::Colours::black.withAlpha(.12f)); // The editor beneath is not live.
    const auto area = panel();
    g.setColour(pal.panel);
    g.fillRoundedRectangle(area, 10);
    g.setColour(line);
    g.drawRoundedRectangle(area, 10, 1);
    const auto &reading = owner_.tunerReading_;
    const auto centre = area.getCentreX();
    const bool heard = reading.has_value();
    const double cents = heard ? reading->cents : 0;
    const bool inTune = heard && std::abs(cents) <= tunerInTuneCents;
    g.setColour(heard ? (inTune ? green : ink) : line);
    g.setFont(juce::FontOptions(64 * sy, juce::Font::bold));
    g.drawText(heard ? juce::String(reading->note) + juce::String(reading->octave) : juce::String("--"),
               area.withHeight(110 * sy).translated(0, 10 * sy), juce::Justification::centred);
    g.setFont(juce::FontOptions(juce::jmax(11.f, 14 * sy)));
    g.setColour(ink);
    g.drawText(!heard ? juce::String(owner_.state_.prepared ? "Play a single string" : "Tuner needs the host to run audio")
                      : juce::String(cents >= 0 ? "+" : "") + juce::String(cents, 1) + " cents   " +
                            juce::String(reading->hz, 2) + " Hz",
               area.withY(area.getY() + 122 * sy).withHeight(24 * sy), juce::Justification::centred);
    // Scale: 50 cents either side, a tick every 10. The middle lights up green
    // when the note is in tune.
    const float scaleY = area.getY() + 196 * sy, half = 200 * sx;
    if (inTune) {
        g.setColour(green.withAlpha(.22f));
        g.fillRoundedRectangle(centre - half * .12f, scaleY - 26 * sy, half * .24f, 54 * sy, 6);
    }
    g.setColour(line);
    g.fillRect(centre - half, scaleY, 2 * half, 2 * sy);
    for (int tick = -5; tick <= 5; ++tick) {
        g.setColour(tick == 0 && inTune ? green : line);
        g.fillRect(centre + half * static_cast<float>(tick) / 5 - 1, scaleY - (tick == 0 ? 14 : 7) * sy, 2.f, (tick == 0 ? 28 : 14) * sy);
    }
    if (heard) {
        const float x = centre + half * static_cast<float>(juce::jlimit(-50.0, 50.0, cents) / 50);
        g.setColour(inTune ? green : pal.danger);
        g.fillRoundedRectangle(x - 4 * sx, scaleY - 22 * sy, 8 * sx, 46 * sy, 3);
    }
    g.setColour(ink);
    g.setFont(juce::FontOptions(juce::jmax(10.f, 11 * sy)));
    g.drawText("flat", juce::Rectangle<float>(centre - half, scaleY + 22 * sy, 60 * sx, 16 * sy), juce::Justification::centredLeft);
    g.drawText("sharp", juce::Rectangle<float>(centre + half - 60 * sx, scaleY + 22 * sy, 60 * sx, 16 * sy), juce::Justification::centredRight);
    // Reference pitch between its two buttons, and the output choice.
    g.setFont(juce::FontOptions(juce::jmax(11.f, 13 * sy)));
    const auto row = area.getBottom() - 46 * sy;
    g.drawText("A4 = " + juce::String(juce::roundToInt(owner_.processor_.tunerReference())) + " Hz",
               juce::Rectangle<float>(area.getX() + 58 * sx, row, 112 * sx, 30 * sy), juce::Justification::centred);
    g.drawText("Output", juce::Rectangle<float>(area.getX() + 270 * sx, row, 66 * sx, 30 * sy), juce::Justification::centredRight);
}
void BesselEditor::showTuner(bool shown) {
    tuner_.setToggleState(shown, juce::dontSendNotification);
    tunerOverlay_.sync();
    refreshFromProcessor();
}
}

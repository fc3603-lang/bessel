#include "BesselEditor.hpp"
#include <cmath>
#include <vector>

namespace bessel::desktop {
namespace {
const juce::Colour paper(0xffeeeae3), ink(0xff34332f), line(0xffc9c3b9), accent(0xff4e7770);
juce::String number(float value) { return juce::String(value, 3) + " x"; }
juce::String db(float value) {
    return value > 0 ? juce::String(juce::Decibels::gainToDecibels(value), 1) + " dBFS"
                     : juce::String("-inf dBFS");
}
}
BesselEditor::ModuleButton::ModuleButton(const juce::String &title) : juce::Button(title) {
    setName(title + " module");
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(true);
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
    g.setColour(isEnabled() ? down ? accent.darker(.15f) : over ? accent.brighter(.12f) : accent
                            : accent.withAlpha(.45f));
    g.fillEllipse(area.reduced(6));
    if (getToggleState() || hasKeyboardFocus(true) || over) {
        g.setColour(getToggleState() ? ink : accent);
        g.drawEllipse(area.reduced(2), hasKeyboardFocus(true) ? 3.f : 2.f);
    }
    g.setColour(juce::Colours::white);
    g.setFont(juce::FontOptions(juce::jlimit(9.f, 12.f, getWidth() * .18f), juce::Font::bold));
    g.drawText(getButtonText(), area.reduced(5), juce::Justification::centred);
}
BesselEditor::BesselEditor(BesselProcessor &processor)
    : AudioProcessorEditor(processor), processor_(processor) {
    look_.setColour(juce::Slider::rotarySliderFillColourId, accent);
    look_.setColour(juce::Slider::rotarySliderOutlineColourId, line);
    look_.setColour(juce::Slider::thumbColourId, ink);
    look_.setColour(juce::Slider::textBoxTextColourId, ink);
    look_.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colour(0xfffaf8f3));
    look_.setColour(juce::Slider::textBoxOutlineColourId, line);
    look_.setColour(juce::TextButton::buttonColourId, juce::Colour(0xfff7f4ef));
    look_.setColour(juce::TextButton::textColourOffId, ink);
    setLookAndFeel(&look_);
    // JUCE V2::createSliderTextBox copies explicit slider colours into its Label
    // and TextEditor. Set them on the slider before creating its text box.
    gain_.setColour(juce::Slider::textBoxTextColourId, ink);
    gain_.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colour(0xfffaf8f3));
    gain_.setColour(juce::Slider::textBoxOutlineColourId, line);
    gain_.setComponentID("gain");
    gain_.setName("Utility Gain");
    gain_.setRange(-16, 16, .001);
    gain_.setSliderStyle(juce::Slider::RotaryVerticalDrag);
    gain_.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 110, 26);
    gain_.setTextValueSuffix(" x");
    for (auto *child : gain_.getChildren())
        if (auto *label = dynamic_cast<juce::Label *>(child)) {
            label->setColour(juce::Label::textColourId, ink);
            label->setColour(juce::Label::textWhenEditingColourId, ink);
            label->setColour(juce::TextEditor::textColourId, ink);
            label->setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xfffaf8f3));
        }
    gain_.setDoubleClickReturnValue(true, 1);
    gain_.setTooltip("Utility Gain: -16 to 16 x. Drag, use arrow keys or enter a value.");
    gain_.onDragStart = [this] {
        if (gain_.isEnabled() && !gesture_) {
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
    moduleGain_.setComponentID("moduleGain");
    moduleAmp_.setComponentID("moduleAmp");
    moduleCab_.setComponentID("moduleCab");
    inspectorTitle_.setComponentID("moduleInspectorTitle");
    moduleGain_.onClick = [this] { selectModule(Module::gain); };
    moduleAmp_.onClick = [this] { selectModule(Module::amp); };
    moduleCab_.onClick = [this] { selectModule(Module::cab); };
    moduleGain_.setTooltip("Select Utility Gain details");
    moduleAmp_.setTooltip("Select NAM amp details");
    moduleCab_.setTooltip("Select Cab impulse response details");
    setup_.setComponentID("globalSetup");
    setup_.onClick = [this] {
        if (setupCallback_) setupCallback_();
        else {
            setupNote_.setText("Audio devices, sample rate and buffer are managed by your host.",
                               juce::dontSendNotification);
            setupNote_.setVisible(!setupNote_.isVisible());
        }
    };
    for (auto *button : {&tap_, &tuner_, &midi_}) {
        button->setEnabled(false);
        button->setTooltip("Available in a future editor update");
    }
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
    removeAmp_.onClick = [this] { requestAssets({}, state_.cabPath); };
    removeCab_.onClick = [this] { requestAssets(state_.ampPath, {}); };
    ampFile_.setComponentID("ampFile");
    cabFile_.setComponentID("cabFile");
    assetState_.setComponentID("assetState");
    for (auto *component : std::initializer_list<juce::Component *>{
             &gain_, &setup_, &tap_, &tuner_, &midi_, &save_, &saveAs_,
             &stateLabel_, &meterIn_, &meterOut_, &setupNote_,
             &selectAmp_, &selectCab_, &removeAmp_, &removeCab_, &ampFile_, &cabFile_, &assetState_,
             &library_, &preset_, &presetState_, &moduleGain_, &moduleAmp_, &moduleCab_, &inspectorTitle_})
        addAndMakeVisible(component);
    for (auto *label : {&stateLabel_, &meterIn_, &meterOut_, &setupNote_, &ampFile_, &cabFile_, &assetState_, &presetState_}) {
        label->setColour(juce::Label::textColourId, ink);
        label->setFont(juce::FontOptions(13.0f));
    }
    presetState_.setFont(juce::FontOptions(11.0f));
    inspectorTitle_.setFont(juce::FontOptions(17.0f, juce::Font::bold));
    inspectorTitle_.setColour(juce::Label::textColourId, ink);
    stateLabel_.setComponentID("gainState");
    meterIn_.setComponentID("inputMeter");
    meterOut_.setComponentID("outputMeter");
    setupNote_.setColour(juce::Label::backgroundColourId, juce::Colour(0xfffaf8f3));
    setupNote_.setVisible(false);
    setResizable(true, true);
    setResizeLimits(600, 600, 1800, 1300);
    setSize(1000, 760);
    // An existing snapshot has no timestamp. Only a block observed advancing
    // during this editor's lifetime can establish a fresh meter reading.
    lastSequence_ = processor_.readMeters().sequence;
    refreshFromProcessor();
    startTimerHz(30);
}
BesselEditor::~BesselEditor() {
    closing_ = true;
    stopTimer();
    chooser_.reset();
    presetDialog_.reset();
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
    const auto &path = amp ? current.ampPath : current.cabPath;
    const auto initial = path.empty() ? juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                                      : juce::File(juce::String(path));
    chooser_ = std::make_unique<juce::FileChooser>(amp ? "Choose NAM amp model" : "Choose Cab impulse response",
                                                 initial, amp ? "*.nam" : "*.wav");
    chooserActive_ = true;
    refreshFromProcessor();
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe = juce::Component::SafePointer<BesselEditor>(this), amp](const juce::FileChooser &chooser) {
            if (!safe || safe->closing_) return;
            const auto file = chooser.getResult();
            safe->chooserActive_ = false;
            safe->refreshFromProcessor();
            if (file.getFullPathName().isNotEmpty()) {
                auto current = safe->processor_.readEditorState();
                safe->requestAssets(amp ? file.getFullPathName().toStdString() : current.ampPath,
                                    amp ? current.cabPath : file.getFullPathName().toStdString());
            }
        });
}
void BesselEditor::chooseLibrary() {
    const auto current = processor_.readEditorState();
    if (chooserActive_ || presetDialogOpen_ || current.editorBusy || current.pending) return;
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
            if (root.isNotEmpty()) {
                safe->presetNote_ = safe->processor_.requestEditorBank(root.toStdString())
                    ? juce::String{} : juce::String("Library request was not accepted. Try again when ready.");
            }
            safe->refreshFromProcessor();
        });
}
void BesselEditor::showPresets() {
    const auto current = processor_.readEditorState();
    if (chooserActive_ || presetDialogOpen_ || current.editorBusy || current.pending) return;
    if (!current.bank) { chooseLibrary(); return; }
    juce::PopupMenu menu;
    menu.addItem(1001, "Choose library...");
    menu.addSeparator();
    for (std::uint32_t page = 0; page < 3; ++page) {
        juce::PopupMenu positions;
        for (std::uint32_t slot = page * 40; slot < (page + 1) * 40; ++slot) {
            const auto &entry = current.bank->slots[slot];
            const auto title = juce::String(slot + 1).paddedLeft('0', 3) + "  " +
                (entry ? juce::String(entry->name) : juce::String("Empty / Save here..."));
            positions.addItem(static_cast<int>(slot + 1), title, true, current.activePresetSlot == slot);
        }
        menu.addSubMenu(juce::String(page * 40 + 1).paddedLeft('0', 3) + " - " +
                       juce::String((page + 1) * 40).paddedLeft('0', 3), positions);
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&preset_),
        [safe = juce::Component::SafePointer<BesselEditor>(this), bank = current.bank,
         root = current.bankRoot](int result) {
            if (!safe || safe->closing_ || result == 0) return;
            if (result == 1001) { safe->chooseLibrary(); return; }
            if (result < 1 || result > 120) return;
            const auto slot = static_cast<std::uint32_t>(result - 1);
            if (safe->processor_.readEditorState().bankRoot != root) {
                safe->presetNote_ = "Library changed. Open the preset list again.";
            } else if (!bank->slots[slot]) {
                safe->showSaveAs(slot);
            } else {
                safe->presetNote_ = safe->processor_.requestEditorLoadPreset(slot, bank->slots[slot]->token)
                    ? juce::String{} : juce::String("Preset load was not accepted. Current sound preserved.");
            }
            safe->refreshFromProcessor();
        });
}
void BesselEditor::savePreset() {
    const auto current = processor_.readEditorState();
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
    // Console/offscreen test sessions can have no native displays. JUCE's
    // AlertWindow assumes a monitor exists while laying out its constructor.
    if (juce::Desktop::getInstance().getDisplays().displays.isEmpty()) {
        presetNote_ = "Open a graphical editor window to use Save As.";
        refreshFromProcessor();
        return;
    }
    presetDialog_.reset();
    saveForm_.reset();
    saveForm_ = std::make_unique<PresetSaveForm>(current.bank,
        current.activePresetName.empty() ? "New Preset" : juce::String(current.activePresetName), *selected);
    presetDialog_ = std::make_unique<juce::AlertWindow>("Save Preset As", "Choose a name and position.",
        juce::MessageBoxIconType::NoIcon, this);
    presetDialog_->setLookAndFeel(&look_);
    presetDialog_->addCustomComponent(saveForm_.get());
    presetDialog_->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    presetDialog_->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    presetDialog_->getButton(0)->setComponentID("presetConfirm");
    presetDialogOpen_ = true;
    presetDialog_->enterModalState(true, juce::ModalCallbackFunction::create(
        [safe = juce::Component::SafePointer<BesselEditor>(this), bank = current.bank,
         root = current.bankRoot, sound = *snapshot.value](int result) {
            if (!safe || safe->closing_) return;
            safe->presetDialogOpen_ = false;
            if (safe->presetDialog_) safe->presetDialog_->setVisible(false);
            if (result == 1 && safe->saveForm_) {
                const auto slot = safe->saveForm_->selectedSlot();
                const auto name = safe->saveForm_->presetName();
                if (slot >= 120 || safe->processor_.readEditorState().bankRoot != root) {
                    safe->presetNote_ = "Library changed. Open Save As again.";
                } else if (bank->slots[slot] && !safe->saveForm_->replaceApproved()) {
                    safe->presetNote_ = "Existing position was preserved. Select Replace to overwrite it.";
                } else {
                    const auto expected = bank->slots[slot] ? bank->slots[slot]->token : PresetSlotToken{};
                    safe->presetNote_ = safe->processor_.requestEditorSavePresetSnapshot(sound, slot,
                        name.toStdString(), expected, safe->saveForm_->replaceApproved()) ? juce::String{}
                        : juce::String("Save was not accepted. Wait until the current sound is ready.");
                }
            }
            safe->refreshFromProcessor();
        }), false);
    refreshFromProcessor();
}
void BesselEditor::sendGain() {
    // A queued UI notification may arrive after the rig has changed.
    const auto current = processor_.readEditorState();
    if (!gain_.isEnabled() || !current.supportedGain) {
        refreshFromProcessor();
        return;
    }
    auto *parameter = processor_.getParameters()[0];
    if (!gesture_) parameter->beginChangeGesture();
    parameter->setValueNotifyingHost(static_cast<float>((gain_.getValue() + 16) / 32));
    if (!gesture_) parameter->endChangeGesture();
    refreshFromProcessor();
}
void BesselEditor::selectModule(Module module) {
    const auto current = processor_.readEditorState();
    if (!current.supportedGain || current.editorBusy || current.pending || chooserActive_ || presetDialogOpen_ ||
        (module == Module::amp && current.ampPath.empty()) ||
        (module == Module::cab && current.cabPath.empty())) return;
    selectedModule_ = module;
    refreshFromProcessor();
}
void BesselEditor::refreshFromProcessor() {
    state_ = processor_.readEditorState();
    const bool canUsePresets = !state_.editorBusy && !state_.pending && !chooserActive_ && !presetDialogOpen_;
    library_.setEnabled(canUsePresets);
    preset_.setEnabled(canUsePresets);
    const bool saveReady = canUsePresets && state_.bank && state_.supportedGain &&
        (!state_.prepared || (state_.appliedGain && std::abs(state_.requestedGain - *state_.appliedGain) <= .0001f));
    save_.setEnabled(saveReady);
    saveAs_.setEnabled(saveReady);
    save_.setTooltip(state_.bank ? "Save to the current position, or choose Save As" : "Choose a library folder first");
    saveAs_.setTooltip(state_.bank ? "Save a named preset to one of 120 positions" : "Choose a library folder first");
    preset_.setButtonText(state_.activePresetSlot
        ? juce::String(*state_.activePresetSlot + 1).paddedLeft('0', 3) + " / " + juce::String(state_.activePresetName)
        : state_.bank ? "Unsaved rig / Presets..." : "Choose preset library...");
    preset_.setTooltip("Library: " + juce::String(state_.bankRoot) + "\nPreset: " +
                      juce::String(state_.activePresetName) + "\nRig: " + juce::String(state_.rigName));
    presetState_.setText(presetNote_.isNotEmpty() ? presetNote_ : juce::String(state_.presetStatus), juce::dontSendNotification);
    presetState_.setTooltip(presetState_.getText());
    const auto canChoose = state_.assetEditingAvailable && !chooserActive_ && !presetDialogOpen_;
    selectAmp_.setEnabled(canChoose && state_.namAvailable);
    selectCab_.setEnabled(canChoose);
    removeAmp_.setEnabled(canChoose && !state_.ampPath.empty());
    removeCab_.setEnabled(canChoose && !state_.cabPath.empty());
    selectAmp_.setTooltip(state_.namAvailable ? "Load a supported NAM amp model" : "NAM backend is not enabled in this build");
    selectCab_.setTooltip("Load a mono or stereo Cab WAV matching the processing sample rate");
    const auto fileLabel = [](juce::Label &label, const std::string &path) {
        label.setText(path.empty() ? "None" : juce::File(juce::String(path)).getFileName(), juce::dontSendNotification);
        label.setTooltip(juce::String(path));
    };
    fileLabel(ampFile_, state_.ampPath);
    fileLabel(cabFile_, state_.cabPath);
    const bool changing = state_.pending || state_.assetLoading;
    const bool showChain = state_.supportedGain || changing;
    if (!changing && ((selectedModule_ == Module::amp && state_.ampPath.empty()) ||
                      (selectedModule_ == Module::cab && state_.cabPath.empty()) || !showChain))
        selectedModule_ = Module::gain;
    const bool canSelect = state_.supportedGain && !state_.editorBusy && !chooserActive_ && !presetDialogOpen_;
    moduleGain_.setVisible(showChain);
    moduleAmp_.setVisible(showChain && !state_.ampPath.empty());
    moduleCab_.setVisible(showChain && !state_.cabPath.empty());
    moduleGain_.setEnabled(canSelect);
    moduleAmp_.setEnabled(canSelect);
    moduleCab_.setEnabled(canSelect);
    moduleGain_.setToggleState(selectedModule_ == Module::gain, juce::dontSendNotification);
    moduleAmp_.setToggleState(selectedModule_ == Module::amp, juce::dontSendNotification);
    moduleCab_.setToggleState(selectedModule_ == Module::cab, juce::dontSendNotification);
    gain_.setVisible(showChain && selectedModule_ == Module::gain);
    ampFile_.setVisible(showChain && selectedModule_ == Module::amp);
    cabFile_.setVisible(showChain && selectedModule_ == Module::cab);
    selectAmp_.setVisible(state_.ampPath.empty() || ampFile_.isVisible());
    selectCab_.setVisible(state_.cabPath.empty() || cabFile_.isVisible());
    removeAmp_.setVisible(ampFile_.isVisible() && !state_.ampPath.empty());
    removeCab_.setVisible(cabFile_.isVisible() && !state_.cabPath.empty());
    inspectorTitle_.setText(!showChain ? "Rig controls unavailable" :
        selectedModule_ == Module::gain ? "Utility Gain" :
        selectedModule_ == Module::amp ? "NAM Amp" : "Cab IR", juce::dontSendNotification);
    juce::String assetStatus;
    if (state_.assetLoading) assetStatus = "Preparing assets... Current chain preserved.";
    else if (state_.editorBusy) assetStatus = juce::String(state_.presetStatus);
    else if (state_.pending) assetStatus = "Waiting for an audio block to apply the new chain.";
    else if (!state_.error.empty()) assetStatus = "Error: " + juce::String(state_.error);
    else if (assetNote_.isNotEmpty()) assetStatus = assetNote_;
    else if (!state_.assetEditingAvailable) assetStatus = "This rig cannot be edited here yet.";
    else assetStatus = state_.prepared ? "Assets applied" : "Ready for 48 kHz / audio off";
    assetState_.setText(assetStatus, juce::dontSendNotification);
    assetState_.setTooltip(state_.assetLoading || state_.pending
        ? "Requested NAM: " + juce::String(state_.requestedAmpPath) + "\nRequested IR: " + juce::String(state_.requestedCabPath)
        : assetStatus);
    gain_.setEnabled(state_.supportedGain);
    if (!gesture_) gain_.setValue(state_.requestedGain, juce::dontSendNotification);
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
    bounds(tap_, 570, 22, 44, 32);
    bounds(tuner_, 705, 22, 64, 32);
    bounds(midi_, 777, 22, 56, 32);
    bounds(setup_, 841, 22, 137, 32);
    bounds(save_, 275, 100, 65, 34);
    bounds(saveAs_, 350, 100, 82, 34);
    bounds(library_, 443, 100, 111, 34);
    bounds(preset_, 24, 94, 235, 56);
    bounds(presetState_, 24, 151, 530, 18);
    bounds(meterIn_, 575, 112, 188, 42);
    bounds(meterOut_, 792, 112, 188, 42);
    bounds(gain_, 38, 575, 144, 142);
    bounds(inspectorTitle_, 24, 536, 700, 32);
    bounds(stateLabel_, 212, 660, 758, 28);
    bounds(ampFile_, 212, 586, 536, 40);
    bounds(cabFile_, 212, 586, 536, 40);
    if (state_.ampPath.empty()) bounds(selectAmp_, 700, 178, 132, 28);
    else bounds(selectAmp_, 757, 590, 131, 28);
    if (state_.cabPath.empty()) bounds(selectCab_, 844, 178, 132, 28);
    else bounds(selectCab_, 757, 590, 131, 28);
    bounds(removeAmp_, 899, 590, 77, 28);
    bounds(removeCab_, 899, 590, 77, 28);
    const auto moduleBounds = [=](juce::Component &button, int x) {
        const int side = juce::jmax(36, juce::roundToInt(56 * juce::jmin(sx, sy)));
        button.setBounds(juce::roundToInt(x * sx) - side / 2,
                         juce::roundToInt(252 * sy) - side / 2, side, side);
    };
    moduleBounds(moduleGain_, 193);
    moduleBounds(moduleAmp_, 439);
    moduleBounds(moduleCab_, 685);
    bounds(assetState_, 212, 693, 764, 36);
    bounds(setupNote_, 500, 66, 478, 40);
}
void BesselEditor::paint(juce::Graphics &g) {
    g.fillAll(paper);
    g.addTransform(juce::AffineTransform::scale(getWidth() / 1000.0f, getHeight() / 760.0f));
    auto text = [&](juce::String s, float x, float y, float w, float h, float size, bool bold = false) {
        g.setColour(ink);
        g.setFont(juce::FontOptions(juce::jmax(size, 10.0f * 1000 / getWidth()), bold ? juce::Font::bold : juce::Font::plain));
        g.drawText(s, juce::Rectangle<float>(x, y, w, h), juce::Justification::centredLeft, true);
    };
    g.setColour(juce::Colour(0xfff8f6f0));
    g.fillRect(0, 525, 1000, 235);
    g.setColour(line);
    for (int y : {76, 171, 211, 525, 738}) g.drawHorizontalLine(y, 0, 1000);
    g.drawVerticalLine(176, 22, 55);
    text("B E S S E L .", 24, 22, 142, 34, 22, true);
    text("H A N K E L  D S P", 194, 21, 260, 20, 10, true);
    text("AMP MODELING & MULTI-EFFECTS", 194, 40, 300, 18, 9);
    text("--", 627, 22, 35, 32, 21, true);
    text("BPM", 666, 22, 34, 32, 10);
    g.setColour(juce::Colour(0xfffaf8f3));
    g.fillRoundedRectangle(24, 94, 235, 56, 7);
    g.setColour(line);
    g.drawRoundedRectangle(24, 94, 235, 56, 7, 1);
    text("MAIN INPUT", 580, 85, 180, 18, 10);
    text("MAIN OUTPUT", 797, 85, 180, 18, 10);
    const auto meter = [&](float x, float value) {
        g.setColour(line); g.fillRoundedRectangle(x, 104, 174, 5, 2);
        g.setColour(accent); g.fillRoundedRectangle(x, 104, 174 * juce::jlimit(0.0f, 1.0f, value), 5, 2);
    };
    meter(580, meters_.inputPeak); meter(797, meters_.outputPeak);
    text("SIGNAL ROUTING", 24, 181, 190, 20, 10, true);
    text(state_.supportedGain ? "Gain / NAM / Cab" : "Rig controls unavailable while loading or unsupported",
         240, 181, 440, 20, 12);
    // Four rows remain spatial slots, never simulated physical input/output buses.
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 8; ++col) {
            const float x = 70.0f + col * 123, y = 252.0f + row * 72;
            g.setColour(line.withAlpha(.6f));
            g.drawEllipse(x - 14, y - 14, 28, 28, 1);
            g.drawLine(x - 4, y, x + 4, y, 1);
            g.drawLine(x, y - 4, x, y + 4, 1);
        }
    }
    if (state_.supportedGain) {
        g.setColour(accent); g.drawLine(70, 252, 931, 252, 2);
        std::vector<std::pair<float, juce::String>> nodes{{70, "INPUT"}, {931, "OUTPUT"}};
        for (const auto &[x, title] : nodes) {
            g.setColour(accent); g.fillEllipse(x - 24, 228, 48, 48);
            g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(10, juce::Font::bold));
            g.drawText(title, juce::Rectangle<float>(x - 28, 228, 56, 48), juce::Justification::centred);
        }
        text("Utility Gain", 149, 281, 95, 20, 11);
        if (!state_.ampPath.empty()) text("NAM Amp", 395, 281, 100, 20, 11);
        if (!state_.cabPath.empty()) text("Cab IR", 650, 281, 100, 20, 11);
    } else text("The loaded rig cannot be edited here yet.", 30, 301, 700, 30, 16);
    if (gain_.isVisible()) text("Gain", 82, 568, 80, 22, 13);
    if (ampFile_.isVisible()) text("Model file", 26, 590, 180, 28, 13);
    if (cabFile_.isVisible()) text("Impulse response", 26, 590, 180, 28, 13);
    text("Preset library: 120 positions     |     Tap, Tuner and MIDI coming later", 24, 740, 950, 18, 10);
}
}

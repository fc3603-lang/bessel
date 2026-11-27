#include <bit>
#include "BesselProcessor.hpp"
#include "support/test_modules.hpp"
#include <memory>
using namespace bessel::desktop;
using namespace bessel::test;
// These tests step audio blocks themselves and assert what waits for one.
[[maybe_unused]] const int idleApplyOff =
    (bessel::desktop::BesselProcessor::idleApplyMilliseconds.store(-1), 0);
namespace {
// The level knob works in decibels; the rig and the host parameter in linear gain.
double dB(double linear) { return 20 * std::log10(linear); }
juce::Slider *findGain(juce::Component &root) {
    if (root.getComponentID() == "gain") return dynamic_cast<juce::Slider *>(&root);
    for (auto *child : root.getChildren())
        if (auto *slider = findGain(*child)) return slider;
    return nullptr;
}
void tick(BesselProcessor &p, juce::AudioBuffer<float> &audio) {
    for (int c = 0; c < audio.getNumChannels(); ++c)
        std::fill_n(audio.getWritePointer(c), audio.getNumSamples(), .25f);
    juce::MidiBuffer midi;
    p.processBlock(audio, midi);
}
}
BESSEL_TEST(editor_controls_real_audio_and_reopens, "editor") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    CHECK(p.hasEditor());
    p.prepareToPlay(48000, 128);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    CHECK(editor);
    auto *gain = findGain(*editor);
    CHECK(gain);
    gain->setValue(dB(2), juce::sendNotificationSync);
    juce::AudioBuffer<float> audio(2, 128);
    tick(p, audio);
    tick(p, audio);
    CHECK_NEAR(audio.getSample(0, 127), .5f, 1e-6);
    editor.reset();
    tick(p, audio);
    CHECK_NEAR(audio.getSample(0, 127), .5f, 1e-6);
    editor.reset(p.createEditor());
    CHECK(editor);
    CHECK_NEAR(findGain(*editor)->getValue(), dB(2), 1e-5);
}

#include "BesselEditor.hpp"
#include "HostState.hpp"
#include <chrono>
#include <thread>
namespace {
struct ParameterEvents : juce::AudioProcessorParameter::Listener {
    int values{}, begins{}, ends{};
    void parameterValueChanged(int, float) override { ++values; }
    void parameterGestureChanged(int, bool start) override { start ? ++begins : ++ends; }
};
juce::Component *findComponent(juce::Component &root, const juce::String &id) {
    if (root.getComponentID() == id) return &root;
    for (auto *child : root.getChildren())
        if (auto *found = findComponent(*child, id)) return found;
    return nullptr;
}
juce::Label &label(BesselEditor &editor, const juce::String &id) {
    auto *result = dynamic_cast<juce::Label *>(findComponent(editor, id));
    CHECK(result);
    return *result;
}
}
BESSEL_TEST(editor_host_refresh_gestures_meters_and_restore, "editor") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    BesselEditor editor(p);
    CHECK(label(editor, "gainState").getText().contains("Waiting for audio"));
    CHECK(label(editor, "inputMeter").getText().contains("No audio callback"));
    ParameterEvents events;
    auto *parameter = p.getParameters()[0];
    parameter->addListener(&events);
    parameter->setValueNotifyingHost(.5625f); // host asks for 2 x
    const auto writes = events.values;
    editor.refreshFromProcessor();
    CHECK_NEAR(findGain(editor)->getValue(), dB(2), 1e-5);
    CHECK(events.values == writes); // UI refresh must never echo host automation
    findGain(editor)->setValue(dB(4), juce::sendNotificationSync);
    CHECK(events.begins == 1);
    CHECK(events.ends == 1);
    p.prepareToPlay(48000, 128);
    juce::AudioBuffer<float> audio(2, 128);
    tick(p, audio); tick(p, audio);
    CHECK_NEAR(audio.getSample(1, 127), 1, 1e-5);
    editor.refreshFromProcessor();
    CHECK(label(editor, "gainState").getText().contains("Applied 12.0 dB"));
    CHECK(label(editor, "inputMeter").getText().contains("-12.0 dBFS"));
    CHECK(label(editor, "outputMeter").getText().contains("0.0 dBFS"));
    std::this_thread::sleep_for(std::chrono::milliseconds(320));
    editor.refreshFromProcessor();
    CHECK(label(editor, "inputMeter").getText().contains("No audio callback"));
    juce::MemoryBlock state;
    p.getStateInformation(state);
    BesselProcessor restored;
    restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    restored.prepareToPlay(48000, 128);
    BesselEditor restoredEditor(restored);
    tick(restored, audio);
    CHECK_NEAR(audio.getSample(0, 127), 1, 1e-5);
    CHECK_NEAR(findGain(restoredEditor)->getValue(), dB(4), 1e-5);
    for (auto size : {600, 1000}) {
        restoredEditor.setSize(size, 760);
        auto *gain = findGain(restoredEditor);
        CHECK(restoredEditor.getLocalBounds().contains(gain->getBounds()));
        CHECK(gain->getWidth() >= 64); // The design scales evenly: 116 design px at the 600 px minimum.
        CHECK(!gain->getBounds().intersects(findComponent(restoredEditor, "gainState")->getBounds()));
    }
    parameter->removeListener(&events);
}
BESSEL_TEST(editor_unsupported_rig_or_host_binding_cannot_control_wrong_target, "editor") {
    juce::ScopedJuceInitialiser_GUI gui;
    for (int variant : {0, 1}) {
        bessel::RigPreset rig;
        rig.graph.rigId = "custom-rig";
        rig.graph.nodes = {{"in", "utility.input", 2}, {"g", "utility.gain", 2},
                           {"out", "utility.output", 2}};
        rig.graph.connections = {{"in", "out", "g", "in"}, {"g", "out", "out", "in"}};
        rig.controls.baseValues = {{{"g", "gain"}, 1}};
        if (variant == 1) rig.controls.hostSlots = {{0, {"g", "bypass"}, 0}};
        auto encoded = bessel::desktop::encodeHostState(bessel::desktop::HostState{rig});
        CHECK(encoded);
        BesselProcessor p;
        p.setStateInformation(encoded.value->data(), static_cast<int>(encoded.value->size()));
        CHECK(p.lastError().empty());
        BesselEditor editor(p);
        CHECK(!findGain(editor)->isEnabled());
        auto previous = p.getParameters()[0]->getValue();
        findGain(editor)->setValue(dB(3), juce::sendNotificationSync);
        CHECK_NEAR(p.getParameters()[0]->getValue(), previous, 1e-7);
        p.prepareToPlay(48000, 128);
        juce::AudioBuffer<float> audio(2, 128);
        tick(p, audio); tick(p, audio);
        editor.refreshFromProcessor();
        CHECK(!findGain(editor)->isEnabled());
        CHECK(p.readEditorState().rigName == "custom-rig");
    }
}
// A rig with modules beyond Gain/NAM/Cab is read from the document and stays
// editable; the Gain control still addresses only its own stable target.
BESSEL_TEST(editor_extra_module_rig_is_editable_and_gain_controls_its_own_target, "editor") {
    juce::ScopedJuceInitialiser_GUI gui;
    bessel::RigPreset rig;
    rig.graph.rigId = "custom-rig";
    rig.graph.nodes = {{"in", "utility.input", 2}, {"g", "utility.gain", 2},
                       {"h", "utility.gain", 2}, {"out", "utility.output", 2}};
    rig.graph.nodes[2].gain = .5f;
    rig.graph.connections = {{"in", "out", "g", "in"}, {"g", "out", "h", "in"},
                             {"h", "out", "out", "in"}};
    rig.controls.baseValues = {{{"g", "gain"}, 1}};
    rig.controls.hostSlots = {{0, {"g", "gain"}, .53125f}};
    auto encoded = bessel::desktop::encodeHostState(bessel::desktop::HostState{rig});
    CHECK(encoded);
    BesselProcessor p;
    p.setStateInformation(encoded.value->data(), static_cast<int>(encoded.value->size()));
    CHECK(p.lastError().empty());
    BesselEditor editor(p);
    CHECK(findGain(editor)->isEnabled());
    const auto shown = p.readEditorState();
    CHECK(shown.nodes.size() == 2 && shown.nodes[1].instanceId == "h");
    CHECK(findComponent(editor, "module:h") != nullptr);
    findGain(editor)->setValue(dB(3), juce::sendNotificationSync);
    CHECK_NEAR(p.getParameters()[0]->getValue(), (3 + 16) / 32.f, 1e-6);
    p.prepareToPlay(48000, 128);
    juce::AudioBuffer<float> audio(2, 128);
    tick(p, audio); tick(p, audio);
    CHECK_NEAR(audio.getSample(0, 127), .25f * 3 * .5f, 1e-6);
    editor.refreshFromProcessor();
    CHECK(findGain(editor)->isEnabled());
    CHECK(p.readEditorState().rigName == "custom-rig");
}
BESSEL_TEST(editor_reopen_does_not_revive_stale_audio_meters, "editor") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128);
    juce::AudioBuffer<float> audio(2, 128);
    tick(p, audio);
    std::this_thread::sleep_for(std::chrono::milliseconds(320));
    BesselEditor reopened(p);
    CHECK(label(reopened, "inputMeter").getText().contains("No audio callback"));
    CHECK(label(reopened, "outputMeter").getText().contains("No audio callback"));
    tick(p, audio);
    reopened.refreshFromProcessor();
    CHECK(label(reopened, "inputMeter").getText().contains("-12.0 dBFS"));
}
BESSEL_TEST(editor_pending_rig_restore_pauses_gain_without_corrupting_host_value, "editor") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128);
    juce::AudioBuffer<float> audio(2, 128);
    tick(p, audio);
    BesselEditor editor(p);
    bessel::RigPreset rig;
    rig.graph.rigId = "wrong-mapping-restore";
    rig.graph.nodes = {{"in", "utility.input", 2}, {"g", "utility.gain", 2},
                       {"out", "utility.output", 2}};
    rig.graph.connections = {{"in", "out", "g", "in"}, {"g", "out", "out", "in"}};
    rig.controls.baseValues = {{{"g", "gain"}, 1}};
    rig.controls.hostSlots = {{0, {"g", "bypass"}, 0}};
    auto encoded = encodeHostState(HostState{rig});
    CHECK(encoded);
    p.setStateInformation(encoded.value->data(), static_cast<int>(encoded.value->size()));
    CHECK(p.lastError().empty());
    editor.refreshFromProcessor();
    CHECK(label(editor, "gainState").getText().contains("Applying rig"));
    CHECK(!findGain(editor)->isEnabled());
    const auto restoredValue = p.getParameters()[0]->getValue();
    findGain(editor)->setValue(dB(3), juce::sendNotificationSync);
    CHECK_NEAR(p.getParameters()[0]->getValue(), restoredValue, 1e-7);
}

namespace {
juce::TextButton &assetButton(BesselEditor &editor, const char *id) {
    auto *button = dynamic_cast<juce::TextButton *>(findComponent(editor, id));
    CHECK(button);
    return *button;
}
void finishAssetLoad(BesselProcessor &processor) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (processor.readEditorState().assetLoading && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    CHECK(!processor.readEditorState().assetLoading);
}
}
BESSEL_TEST(editor_asset_buttons_read_paths_and_remove_real_cab, "editor") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor processor;
    BesselEditor editor(processor);
    CHECK(assetButton(editor, "selectCab").isEnabled());
    CHECK(assetButton(editor, "selectAmp").isEnabled() == processor.readEditorState().namAvailable);
    CHECK(!assetButton(editor, "removeCab").isEnabled());
    juce::TemporaryFile ir(".wav");
    juce::MemoryOutputStream wav;
    // Three taps of unit energy (0.5, sqrt 0.375, -sqrt 0.375): played as written;
    // the first output sample and a steady level are both halved.
    wav.write("RIFF", 4); wav.writeInt(48); wav.write("WAVEfmt ", 8); wav.writeInt(16);
    wav.writeShort(3); wav.writeShort(1); wav.writeInt(48000); wav.writeInt(192000);
    wav.writeShort(4); wav.writeShort(32); wav.write("data", 4); wav.writeInt(12);
    for (const float tap : {.5f, 0.61237244f, -0.61237244f})
        wav.writeInt(static_cast<int>(std::bit_cast<std::uint32_t>(tap)));
    CHECK(ir.getFile().replaceWithData(wav.getData(), wav.getDataSize()));
    CHECK(processor.requestEditorAssets({}, ir.getFile().getFullPathName().toStdString()));
    finishAssetLoad(processor);
    editor.refreshFromProcessor();
    CHECK(label(editor, "cabFile").getText().contains(ir.getFile().getFileName()));
    CHECK(label(editor, "assetState").getText().containsIgnoreCase("audio off"));
    CHECK(assetButton(editor, "removeCab").isEnabled());
    assetButton(editor, "removeCab").onClick();
    finishAssetLoad(processor);
    editor.refreshFromProcessor();
    CHECK(processor.readEditorState().cabPath.empty());
    CHECK(!assetButton(editor, "removeCab").isEnabled());
    processor.prepareToPlay(48000, 128);
    juce::AudioBuffer<float> audio(2, 128);
    tick(processor, audio); tick(processor, audio);
    CHECK_NEAR(audio.getSample(0, 127), .25f, 1e-6);
    editor.setSize(600, 600);
    CHECK(editor.getLocalBounds().contains(assetButton(editor, "selectCab").getBounds()));
    CHECK(!findGain(editor)->getBounds().intersects(assetButton(editor, "selectCab").getBounds()));
}
BESSEL_TEST(editor_exposes_real_preset_library_and_selector, "editor") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor processor;
    BesselEditor editor(processor);
    CHECK(assetButton(editor, "presetLibrary").isEnabled());
    CHECK(assetButton(editor, "presetSelector").isEnabled());
    CHECK(!assetButton(editor, "presetSave").isEnabled());
    CHECK(!assetButton(editor, "presetSaveAs").isEnabled());
}
BESSEL_TEST(editor_save_as_headless_session_keeps_a_safe_configured_library, "editor") {
    juce::ScopedJuceInitialiser_GUI gui;
    struct Library {
        juce::File path = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getNonexistentChildFile("bessel-editor-library", "", false);
        Library() { CHECK(path.createDirectory().wasOk()); }
        ~Library() { path.deleteRecursively(); }
    } library;
    BesselProcessor processor;
    CHECK(processor.requestEditorBank(library.path.getFullPathName().toStdString()));
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (processor.readEditorState().editorBusy && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    CHECK(processor.readEditorState().bank);
    CHECK(processor.requestEditorSavePreset(0, "Existing", {}, false));
    while (processor.readEditorState().editorBusy && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    CHECK(processor.readEditorState().bank->slots[0]);
    auto editor = std::make_unique<BesselEditor>(processor);
    CHECK(assetButton(*editor, "presetSaveAs").isEnabled());
    // Save As opens inside the editor, not as a window of its own (a host
    // need not pass key presses to one), so it works without a display too.
    const auto open = [&] {
        assetButton(*editor, "presetSaveAs").onClick();
        auto *panel = findComponent(*editor, "presetDialog");
        CHECK(panel && panel->isVisible() && panel->getParentComponent() == editor.get());
        CHECK(!panel->isOnDesktop() && juce::Component::getCurrentlyModalComponent() == nullptr);
        auto *name = dynamic_cast<juce::TextEditor *>(findComponent(*panel, "presetName"));
        CHECK(name && name->isVisible() && name->getWidth() >= 160);
        return name;
    };
    // Esc cancels: nothing saved, the panel goes.
    auto *name = open();
    // JUCE delivers Esc / Return in a text field as a posted message to these.
    CHECK(name->onEscapeKey);
    name->onEscapeKey();
    CHECK(!findComponent(*editor, "presetDialog")->isVisible());
    CHECK(!processor.readEditorState().bank->slots[1]);
    // Typed over the selected name; Return saves to the first empty position.
    name = open();
    name->selectAll();
    name->insertTextAtCaret(juce::String::fromUTF8("夜色 Lead"));
    CHECK(name->getText() == juce::String::fromUTF8("夜色 Lead") && name->onReturnKey);
    name->onReturnKey();
    CHECK(!findComponent(*editor, "presetDialog")->isVisible());
    while ((processor.readEditorState().editorBusy || !processor.readEditorState().bank->slots[1]) &&
           std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    const auto saved = processor.readEditorState().bank->slots[1];
    CHECK(saved && saved->name == "夜色 Lead");
    // Left open when the editor closes: no callback after it has gone.
    open();
    editor.reset();
    CHECK(!processor.readEditorState().editorBusy);
}

namespace {
juce::Button &moduleButton(BesselEditor &editor, const char *id) {
    auto *button = dynamic_cast<juce::Button *>(findComponent(editor, id));
    CHECK(button);
    return *button;
}
// Exercise JUCE's real Button pointer-event path, including disabled/hidden and
// toggle handling, without opening a native peer or invoking onClick directly.
// Native-window pointer/keyboard acceptance remains a separate manual UI check.
void activateEditorButton(juce::Button &button) {
    const auto point = button.getLocalBounds().toFloat().getCentre();
    const auto time = juce::Time::getCurrentTime();
    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const juce::MouseEvent down(source, point, juce::ModifierKeys::leftButtonModifier,
        1.f, 0.f, 0.f, 0.f, 0.f, &button, &button, time, point, time, 1, false);
    const juce::MouseEvent up(source, point, juce::ModifierKeys{},
        1.f, 0.f, 0.f, 0.f, 0.f, &button, &button, time, point, time, 1, false);
    static_cast<juce::Component &>(button).mouseDown(down);
    static_cast<juce::Component &>(button).mouseUp(up);
}
struct InspectorCab {
    juce::TemporaryFile file{".wav"};
    InspectorCab() {
        juce::MemoryOutputStream wav;
        // Three taps of unit energy (0.5, sqrt 0.375, -sqrt 0.375): played as written;
        // the first output sample and a steady level are both halved.
        wav.write("RIFF", 4); wav.writeInt(48); wav.write("WAVEfmt ", 8); wav.writeInt(16);
        wav.writeShort(3); wav.writeShort(1); wav.writeInt(48000); wav.writeInt(192000);
        wav.writeShort(4); wav.writeShort(32); wav.write("data", 4); wav.writeInt(12);
        for (const float tap : {.5f, 0.61237244f, -0.61237244f})
            wav.writeInt(static_cast<int>(std::bit_cast<std::uint32_t>(tap)));
        CHECK(file.getFile().replaceWithData(wav.getData(), wav.getDataSize()));
    }
    std::string path() const { return file.getFile().getFullPathName().toStdString(); }
};
struct InspectorParameterEvents final : ParameterEvents {
    juce::AudioProcessorParameter &parameter;
    explicit InspectorParameterEvents(juce::AudioProcessorParameter &p) : parameter(p) {
        parameter.addListener(this);
    }
    ~InspectorParameterEvents() override { parameter.removeListener(this); }
    auto counts() const { return std::array{values, begins, ends}; }
};
void settleInspectorAudio(BesselProcessor &processor, juce::AudioBuffer<float> &audio, float expected) {
    tick(processor, audio); tick(processor, audio); tick(processor, audio);
    for (int c = 0; c < audio.getNumChannels(); ++c)
        for (int n = 0; n < audio.getNumSamples(); ++n)
            CHECK_NEAR(audio.getSample(c, n), expected, 1e-6);
}
std::uint64_t inspectorGeneration(BesselProcessor &processor) {
    const auto frame = processor.readAppliedState();
    CHECK(frame);
    return frame->applied.generation;
}
void visibleInspectorBounds(BesselEditor &editor, juce::Component &parent) {
    for (auto *child : parent.getChildren()) {
        if (!child->isVisible()) continue;
        CHECK(!child->getLocalBounds().isEmpty());
        CHECK(editor.getLocalBounds().contains(editor.getLocalArea(child, child->getLocalBounds())));
        visibleInspectorBounds(editor, *child);
    }
}
}

BESSEL_TEST(editor_module_inspector_defaults_to_real_gain_and_keeps_add_actions, "editor") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor processor;
    BesselEditor editor(processor);
    auto &gain = moduleButton(editor, "moduleGain");
    CHECK(gain.isVisible() && gain.isEnabled());
    CHECK(gain.getWantsKeyboardFocus());
    CHECK(gain.getName().isNotEmpty() || gain.getButtonText().isNotEmpty());
    CHECK(!moduleButton(editor, "moduleAmp").isVisible());
    CHECK(!moduleButton(editor, "moduleCab").isVisible());
    CHECK(label(editor, "moduleInspectorTitle").isVisible());
    CHECK(label(editor, "moduleInspectorTitle").getText().containsIgnoreCase("Input Level"));
    CHECK(findGain(editor)->isVisible());
    CHECK(!label(editor, "ampFile").isVisible());
    CHECK(!label(editor, "cabFile").isVisible());
    CHECK(assetButton(editor, "selectAmp").isVisible());
    CHECK(assetButton(editor, "selectAmp").isEnabled() == processor.readEditorState().namAvailable);
    CHECK(assetButton(editor, "selectCab").isVisible() && assetButton(editor, "selectCab").isEnabled());
    CHECK(!assetButton(editor, "removeAmp").isVisible());
    CHECK(!assetButton(editor, "removeCab").isVisible());
    InspectorParameterEvents events(*processor.getParameters()[0]);
    const auto before = events.counts();
    activateEditorButton(gain);
    CHECK(label(editor, "moduleInspectorTitle").getText().containsIgnoreCase("Input Level"));
    CHECK(events.counts() == before);
    CHECK(!processor.readEditorState().editorBusy && !processor.readEditorState().pending);
}

BESSEL_TEST(editor_module_space_key_is_consumed_without_a_global_shortcut, "editor") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor processor;
    BesselEditor editor(processor);
    auto &button = moduleButton(editor, "moduleGain");
    auto &component = static_cast<juce::Component &>(button);
    // Key routing to a component is synchronous; triggerClick activation is
    // asynchronous. Real focused Space selection is checked in the native UI.
    CHECK(component.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    CHECK(!component.keyPressed(juce::KeyPress('x')));
    for (const auto modifiers : {juce::ModifierKeys::shiftModifier, juce::ModifierKeys::ctrlModifier,
                                 juce::ModifierKeys::commandModifier})
        CHECK(!component.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey, modifiers, 0)));
    for (const auto *id : {"moduleGain", "moduleAmp", "moduleCab"})
        CHECK(!moduleButton(editor, id).isRegisteredForShortcut(juce::KeyPress(juce::KeyPress::spaceKey)));
    button.setEnabled(false);
    CHECK(!component.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
}

BESSEL_TEST(editor_module_cab_selection_reopen_and_removal_preserve_real_gain_audio, "editor") {
    juce::ScopedJuceInitialiser_GUI gui;
    InspectorCab cab;
    BesselProcessor processor;
    processor.prepareToPlay(48000, 128);
    auto editor = std::make_unique<BesselEditor>(processor);
    findGain(*editor)->setValue(dB(2), juce::sendNotificationSync);
    juce::AudioBuffer<float> audio(2, 128);
    settleInspectorAudio(processor, audio, .5f);
    InspectorParameterEvents events(*processor.getParameters()[0]);
    CHECK(processor.requestEditorAssets({}, cab.path()));
    finishAssetLoad(processor);
    CHECK(processor.readEditorState().pending); // Deterministic wait for an audio block, not a sleep race.
    editor->refreshFromProcessor();
    CHECK(!moduleButton(*editor, "moduleGain").isEnabled());
    CHECK(!assetButton(*editor, "selectCab").isEnabled());
    const auto pendingEvents = events.counts();
    activateEditorButton(moduleButton(*editor, "moduleGain"));
    CHECK(events.counts() == pendingEvents);
    settleInspectorAudio(processor, audio, .25f); // .25 input * Gain 2 * actual .5 IR.
    editor->refreshFromProcessor();
    auto &cabButton = moduleButton(*editor, "moduleCab");
    CHECK(cabButton.isVisible() && cabButton.isEnabled() && cabButton.getWantsKeyboardFocus());
    CHECK(cabButton.getName().isNotEmpty() || cabButton.getButtonText().isNotEmpty());
    const auto generation = inspectorGeneration(processor);
    const auto selectionEvents = events.counts();
    const auto hostValue = processor.getParameters()[0]->getValue();
    activateEditorButton(cabButton);
    CHECK(label(*editor, "moduleInspectorTitle").getText().containsIgnoreCase("Cab"));
    CHECK(label(*editor, "cabFile").isVisible());
    CHECK(label(*editor, "cabFile").getText().contains(cab.file.getFile().getFileName()));
    CHECK(label(*editor, "cabFile").getTooltip() == cab.file.getFile().getFullPathName());
    CHECK(!findGain(*editor)->isVisible() && !label(*editor, "ampFile").isVisible());
    CHECK(assetButton(*editor, "selectCab").isVisible() && assetButton(*editor, "removeCab").isVisible());
    CHECK(assetButton(*editor, "removeCab").isEnabled());
    settleInspectorAudio(processor, audio, .25f);
    CHECK(inspectorGeneration(processor) == generation && events.counts() == selectionEvents);
    CHECK_NEAR(processor.getParameters()[0]->getValue(), hostValue, 1e-7);
    activateEditorButton(moduleButton(*editor, "moduleGain"));
    CHECK(findGain(*editor)->isVisible() && !label(*editor, "cabFile").isVisible());
    CHECK(!assetButton(*editor, "removeCab").isVisible());
    activateEditorButton(moduleButton(*editor, "moduleCab"));
    editor.reset();
    settleInspectorAudio(processor, audio, .25f);
    editor = std::make_unique<BesselEditor>(processor);
    CHECK(label(*editor, "moduleInspectorTitle").getText().containsIgnoreCase("Input Level"));
    CHECK(moduleButton(*editor, "moduleCab").isVisible());
    CHECK(inspectorGeneration(processor) == generation && events.counts() == selectionEvents);
    activateEditorButton(moduleButton(*editor, "moduleCab"));
    activateEditorButton(assetButton(*editor, "removeCab"));
    finishAssetLoad(processor);
    settleInspectorAudio(processor, audio, .5f);
    editor->refreshFromProcessor();
    CHECK(processor.readEditorState().cabPath.empty());
    CHECK(!moduleButton(*editor, "moduleCab").isVisible());
    CHECK(label(*editor, "moduleInspectorTitle").getText().containsIgnoreCase("Input Level"));
    CHECK(findGain(*editor)->isVisible());
    CHECK(!assetButton(*editor, "removeCab").isVisible());
    CHECK(assetButton(*editor, "selectCab").isVisible() && assetButton(*editor, "selectCab").isEnabled());
    CHECK_NEAR(findGain(*editor)->getValue(), dB(2), 1e-5);
}

BESSEL_TEST(editor_module_inspector_external_graph_cannot_keep_a_stale_editable_cab, "editor") {
    juce::ScopedJuceInitialiser_GUI gui;
    InspectorCab cab;
    BesselProcessor processor;
    CHECK(processor.requestEditorAssets({}, cab.path()));
    finishAssetLoad(processor);
    processor.prepareToPlay(48000, 128);
    juce::AudioBuffer<float> audio(2, 128);
    settleInspectorAudio(processor, audio, .125f);
    BesselEditor editor(processor);
    activateEditorButton(moduleButton(editor, "moduleCab"));
    const auto oldTitle = label(editor, "moduleInspectorTitle").getText();
    CHECK(oldTitle.containsIgnoreCase("Cab"));
    bessel::RigPreset external;
    external.graph = {"external-inspector", {{"in", "utility.input", 2},
        {"foreign", "utility.gain", 2}, {"out", "utility.output", 2}},
        {{"in", "out", "foreign", "in"}, {"foreign", "out", "out", "in"}}};
    external.controls.baseValues = {{{"foreign", "gain"}, 3}};
    external.controls.hostSlots = {{0, {"foreign", "gain"}, .59375f}};
    auto encoded = encodeHostState(HostState{external});
    CHECK(encoded);
    processor.setStateInformation(encoded.value->data(), static_cast<int>(encoded.value->size()));
    CHECK(processor.lastError().empty());
    editor.refreshFromProcessor();
    CHECK(!moduleButton(editor, "moduleGain").isEnabled());
    settleInspectorAudio(processor, audio, .75f);
    editor.refreshFromProcessor();
    CHECK(!processor.readEditorState().supportedGain);
    CHECK(label(editor, "moduleInspectorTitle").isVisible());
    CHECK(label(editor, "moduleInspectorTitle").getText().isNotEmpty());
    CHECK(label(editor, "moduleInspectorTitle").getText() != oldTitle);
    CHECK(!label(editor, "cabFile").isVisible());
    CHECK(!findGain(editor)->isEnabled());
    CHECK(!assetButton(editor, "selectCab").isEnabled());
    CHECK(!assetButton(editor, "removeCab").isEnabled());
    InspectorParameterEvents events(*processor.getParameters()[0]);
    const auto before = events.counts();
    const auto generation = inspectorGeneration(processor);
    for (const auto *id : {"moduleGain", "moduleAmp", "moduleCab"}) {
        auto &button = moduleButton(editor, id);
        CHECK(!(button.isVisible() && button.isEnabled()));
        activateEditorButton(button);
    }
    settleInspectorAudio(processor, audio, .75f);
    CHECK(events.counts() == before && inspectorGeneration(processor) == generation);
    CHECK(processor.readEditorState().rigName == "external-inspector");
}

BESSEL_TEST(editor_module_inspector_minimum_window_contains_visible_controls_and_hit_regions, "editor") {
    juce::ScopedJuceInitialiser_GUI gui;
    InspectorCab cab;
    BesselProcessor processor;
    BesselEditor editor(processor);
    editor.setSize(600, 600);
    visibleInspectorBounds(editor, editor);
    CHECK(assetButton(editor, "selectCab").isVisible());
    CHECK(processor.requestEditorAssets({}, cab.path()));
    finishAssetLoad(processor);
    editor.refreshFromProcessor();
    activateEditorButton(moduleButton(editor, "moduleCab"));
    for (const auto side : {600, 1000}) {
        editor.setSize(side, side);
        visibleInspectorBounds(editor, editor);
        auto &title = label(editor, "moduleInspectorTitle");
        CHECK(title.isVisible() && title.getText().containsIgnoreCase("Cab"));
        for (const auto *id : {"moduleGain", "moduleCab"}) {
            auto &button = moduleButton(editor, id);
            CHECK(button.isVisible() && button.isEnabled());
            const auto centre = button.getLocalBounds().getCentre();
            CHECK(button.hitTest(centre.x, centre.y));
            CHECK(!editor.getLocalArea(&button, button.getLocalBounds()).intersects(
                editor.getLocalArea(&title, title.getLocalBounds())));
        }
        CHECK(!moduleButton(editor, "moduleGain").getBounds().intersects(
            moduleButton(editor, "moduleCab").getBounds()));
        CHECK(label(editor, "cabFile").isVisible());
        CHECK(assetButton(editor, "selectCab").isVisible());
        CHECK(assetButton(editor, "removeCab").isVisible());
        CHECK(!findGain(editor)->isVisible());
    }
}

#if BESSEL_TEST_EDITOR_USER_ASSETS
BESSEL_TEST(editor_module_amp_and_cab_details_use_their_own_assets, "editor") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor processor;
    CHECK(processor.requestEditorAssets(BESSEL_USER_NAM_FIXTURE_PATH, BESSEL_USER_IR_FIXTURE_PATH));
    finishAssetLoad(processor);
    CHECK(processor.lastError().empty());
    BesselEditor editor(processor);
    activateEditorButton(moduleButton(editor, "moduleAmp"));
    CHECK(label(editor, "moduleInspectorTitle").getText().containsIgnoreCase("Amp"));
    CHECK(label(editor, "ampFile").isVisible());
    CHECK(label(editor, "ampFile").getTooltip() == BESSEL_USER_NAM_FIXTURE_PATH);
    CHECK(!label(editor, "cabFile").isVisible() && !findGain(editor)->isVisible());
    CHECK(assetButton(editor, "removeAmp").isVisible() && assetButton(editor, "removeAmp").isEnabled());
    CHECK(!assetButton(editor, "removeCab").isVisible());
    activateEditorButton(moduleButton(editor, "moduleCab"));
    CHECK(label(editor, "moduleInspectorTitle").getText().containsIgnoreCase("Cab"));
    CHECK(label(editor, "cabFile").isVisible());
    CHECK(label(editor, "cabFile").getTooltip() == BESSEL_USER_IR_FIXTURE_PATH);
    CHECK(!label(editor, "ampFile").isVisible());
    activateEditorButton(moduleButton(editor, "moduleAmp"));
    activateEditorButton(assetButton(editor, "removeAmp"));
    finishAssetLoad(processor);
    editor.refreshFromProcessor();
    CHECK(processor.readEditorState().ampPath.empty());
    CHECK(processor.readEditorState().cabPath == BESSEL_USER_IR_FIXTURE_PATH);
    CHECK(!moduleButton(editor, "moduleAmp").isVisible());
    CHECK(moduleButton(editor, "moduleCab").isVisible());
    CHECK(label(editor, "moduleInspectorTitle").getText().containsIgnoreCase("Input Level"));
}
#endif

#include "BesselProcessor.hpp"
#include "BesselEditor.hpp"
#include "HostState.hpp"
#include "support/test_harness.hpp"
#include <chrono>
#include <cmath>
#include <filesystem>
#include <thread>
#include <unistd.h>
using namespace bessel;
using namespace bessel::desktop;
namespace {
using Kind = EditorGraphEdit::Kind;
void waitEffects(BesselProcessor &p) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(25);
    while (p.readEditorState().editorBusy && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    CHECK(!p.readEditorState().editorBusy);
    if (!p.lastError().empty()) throw std::runtime_error("processor error: " + p.lastError());
}
bool insert(BesselProcessor &p, const char *type, const char *after, std::int32_t slot = -1,
            const char *before = "") {
    const auto shown = p.readEditorState();
    if (!shown.editToken) return false;
    const bool accepted = p.requestEditorGraphEdit({Kind::insert, after, before, slot, type, {}},
                                                   *shown.editToken);
    if (accepted) waitEffects(p);
    return accepted;
}
const EditorNode &shownNode(const EditorState &state, std::string_view id) {
    for (const auto &node : state.nodes) if (node.instanceId == id) return node;
    CHECK(false); return state.nodes.front();
}
float shownValue(BesselProcessor &p, std::string_view node, std::string_view parameter) {
    const auto state = p.readEditorState();
    for (const auto &value : shownNode(state, node).parameters) if (value.id == parameter) return value.value;
    CHECK(false); return 0;
}
// Left-channel response to a unit impulse after settling on silence.
std::vector<float> impulse(BesselProcessor &p, unsigned blocks = 2) {
    juce::AudioBuffer<float> audio(2, 128); juce::MidiBuffer midi;
    for (int settle = 0; settle < 6; ++settle) { audio.clear(); p.processBlock(audio, midi); }
    std::vector<float> out;
    for (unsigned block = 0; block < blocks; ++block) {
        audio.clear();
        if (block == 0) { audio.setSample(0, 0, 1); audio.setSample(1, 0, 1); }
        p.processBlock(audio, midi);
        for (int n = 0; n < 128; ++n) out.push_back(audio.getSample(0, n));
    }
    return out;
}
void setDelay(BesselProcessor &p, float ms, float feedback, float mix) {
    CHECK(p.requestEditorParameter("delay", "time", ms));
    CHECK(p.requestEditorParameter("delay", "feedback", feedback));
    CHECK(p.requestEditorParameter("delay", "mix", mix));
}
struct EffectsBank {
    std::filesystem::path root;
    EffectsBank() {
        auto pattern = (std::filesystem::temp_directory_path() / "bessel-effects-XXXXXX").string();
        std::vector<char> chars(pattern.begin(), pattern.end()); chars.push_back(0);
        CHECK(::mkdtemp(chars.data())); root = chars.data();
    }
    ~EffectsBank() { std::error_code ignored; std::filesystem::remove_all(root, ignored); }
};
}

BESSEL_TEST(editor_effects_catalog_lists_addable_modules, "editor_effects") {
    const auto types = BesselProcessor::editorModuleTypes();
    std::vector<std::string> ids;
    for (const auto &type : types) ids.push_back(type.typeId);
    CHECK(ids == std::vector<std::string>({"amp", "cab", "dynamics.gate", "dynamics.compressor",
                                           "drive.overdrive", "eq.three_band", "modulation.chorus",
                                           "delay.digital", "reverb.room", "utility.gain"}));
    CHECK(types[0].file == "nam" && types[1].file == "wav" && types[2].file.empty());
    CHECK(types[7].title == "Digital Delay" && types[7].category == "Delay");
}

// Unprepared edits live in the configured document and must reach the DSP on
// prepare: checked with exact delay taps, not with a readback alone.
BESSEL_TEST(editor_effects_insert_and_parameters_while_unprepared_reach_audio, "editor_effects") {
    BesselProcessor p;
    CHECK(insert(p, "dynamics.gate", "g"));
    CHECK(insert(p, "delay.digital", "gate", 12));
    CHECK(insert(p, "eq.three_band", "gate", -1, "delay")); // On the gate -> delay connection.
    auto shown = p.readEditorState();
    std::vector<std::string> order;
    for (const auto &node : shown.nodes) order.push_back(node.instanceId);
    CHECK(order == std::vector<std::string>({"g", "gate", "eq", "delay"}));
    CHECK(shownNode(shown, "delay").slot == 12 && shownNode(shown, "g").slot == 1);
    CHECK(shownNode(shown, "g").parameters.empty()); // Host Slot 001 owns it.
    const auto &delay = shownNode(shown, "delay");
    CHECK(delay.typeId == "delay.digital" && delay.parameters.size() == 4);
    CHECK(delay.parameters[0].id == "time" && delay.parameters[0].unit == "ms");
    CHECK(delay.parameters[0].value == 350 && delay.parameters[0].maximum == 2000);
    CHECK(delay.parameters[3].id == "bypass" && delay.parameters[3].discrete);
    CHECK(!insert(p, "delay.digital", "missing"));
    CHECK(!insert(p, "reverb.none", "g"));
    CHECK(!insert(p, "delay.digital", "g", -1, "delay")); // No such connection.
    CHECK(!insert(p, "amp", "g"));                          // Needs a file.
    CHECK(!p.requestEditorParameter("delay", "time", 2001));
    CHECK(!p.requestEditorParameter("delay", "bypass", .5f));
    CHECK(!p.requestEditorParameter("delay", "depth", 1));
    CHECK(!p.requestEditorParameter("missing", "time", 10));
    CHECK(!p.requestEditorParameter("g", "gain", 2));
    setDelay(p, 1, .5f, .25f); // 48 frames at 48 kHz.
    CHECK(p.requestEditorParameter("gate", "bypass", 1)); // Keep the impulse audible.
    CHECK(shownValue(p, "delay", "time") == 1 && shownValue(p, "delay", "mix") == .25f);
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    const auto out = impulse(p);
    CHECK_NEAR(out[0], 1, 1e-6); CHECK_NEAR(out[48], .25f, 1e-6);
    CHECK_NEAR(out[96], .125f, 1e-6); CHECK_NEAR(out[144], .0625f, 1e-6);
    CHECK_NEAR(out[47], 0, 1e-7); CHECK_NEAR(out[49], 0, 1e-7);
    CHECK(shownValue(p, "delay", "mix") == .25f && shownValue(p, "gate", "bypass") == 1);
}

// Prepared edits are manual controls: applied by audio, visible in the readback,
// saved with the project, and never lost when more arrive than the queue holds.
BESSEL_TEST(editor_effects_prepared_parameters_apply_persist_and_coalesce, "editor_effects") {
    BesselProcessor p;
    CHECK(insert(p, "delay.digital", "g"));
    setDelay(p, 1, 0, 1);
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    CHECK_NEAR(impulse(p)[48], 1, 1e-6);
    const auto generation = p.readAppliedState()->applied.generation;
    CHECK(p.requestEditorParameter("delay", "mix", .5f));
    CHECK_NEAR(impulse(p)[48], .5f, 1e-6);
    CHECK(shownValue(p, "delay", "mix") == .5f);
    CHECK(p.readAppliedState()->applied.generation == generation); // No graph rebuild.
    CHECK(p.requestEditorParameter("delay", "time", 2)); // Crossfades to 96 frames.
    impulse(p); // Let the 1024-frame tap crossfade finish before measuring.
    const auto moved = impulse(p, 2);
    CHECK_NEAR(moved[96], .5f, 1e-6); CHECK_NEAR(moved[48], 0, 1e-6);
    // Far more requests than the control queue holds: the last one must win.
    for (int i = 1; i <= 300; ++i) CHECK(p.requestEditorParameter("delay", "mix", i / 400.f));
    for (int round = 0; round < 8; ++round) { impulse(p, 1); p.readEditorState(); }
    CHECK_NEAR(shownValue(p, "delay", "mix"), .75f, 1e-7);
    CHECK_NEAR(impulse(p)[96], .75f, 1e-6);
    // Host Gain and module parameters do not disturb each other.
    p.getParameters()[0]->setValue(.5625f);
    const auto doubled = impulse(p);
    CHECK_NEAR(doubled[0], 2, 1e-5); CHECK_NEAR(doubled[96], 1.5f, 1e-5);
    // A structural edit keeps the latest applied values.
    const auto token = p.readEditorState().editToken; CHECK(token);
    CHECK(p.requestEditorGraphEdit({Kind::swap, "g", "delay", -1, {}, {}}, *token)); waitEffects(p);
    CHECK_NEAR(impulse(p)[96], 1.5f, 1e-5);
    CHECK(p.readEditorState().nodes.front().instanceId == "delay");
    CHECK_NEAR(shownValue(p, "delay", "mix"), .75f, 1e-7);
    CHECK(shownValue(p, "delay", "time") == 2);
    // Project state from the running instance restores the same sound elsewhere.
    juce::MemoryBlock project; p.getStateInformation(project);
    BesselProcessor restored;
    restored.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
    CHECK(restored.lastError().empty());
    CHECK_NEAR(shownValue(restored, "delay", "mix"), .75f, 1e-7);
    restored.prepareToPlay(48000, 128); CHECK(restored.lastError().empty());
    const auto again = impulse(restored);
    CHECK_NEAR(again[0], 2, 1e-5); CHECK_NEAR(again[96], 1.5f, 1e-5);
    // Editing the restored project before it runs keeps everything else.
    restored.releaseResources();
    CHECK(restored.requestEditorParameter("delay", "mix", .25f));
    CHECK(shownValue(restored, "delay", "time") == 2);
    restored.prepareToPlay(48000, 128); CHECK(restored.lastError().empty());
    const auto edited = impulse(restored);
    CHECK_NEAR(edited[0], 2, 1e-5); CHECK_NEAR(edited[96], .5f, 1e-5);
}

BESSEL_TEST(editor_effects_remove_and_bank_roundtrip_keep_modules_and_values, "editor_effects") {
    EffectsBank bank; BesselProcessor p;
    CHECK(insert(p, "eq.three_band", "g"));
    CHECK(insert(p, "delay.digital", "eq"));
    CHECK(insert(p, "utility.gain", "delay"));
    setDelay(p, 1, 0, .5f);
    CHECK(p.requestEditorParameter("gain", "gain", 3));
    CHECK(p.requestEditorParameter("eq", "mid", -6));
    auto token = p.readEditorState().editToken; CHECK(token);
    CHECK(p.requestEditorGraphEdit({Kind::remove, "eq", {}, -1, {}, {}}, *token)); waitEffects(p);
    CHECK(p.readEditorState().nodes.size() == 3);
    CHECK(p.requestEditorBank((bank.root / "library").string())); waitEffects(p);
    CHECK(p.requestEditorSavePreset(3, "Delay then gain", {}, false)); waitEffects(p);
    const auto saved = PresetBank(bank.root / "library").readSlot(3); CHECK(saved);
    BesselProcessor recalled;
    CHECK(recalled.requestEditorBank((bank.root / "library").string())); waitEffects(recalled);
    CHECK(recalled.requestEditorLoadPreset(3, saved.value->token)); waitEffects(recalled);
    const auto shown = recalled.readEditorState();
    CHECK(shown.nodes.size() == 3 && shown.nodes[1].instanceId == "delay" && shown.nodes[2].instanceId == "gain");
    CHECK(shownValue(recalled, "gain", "gain") == 3 && shownValue(recalled, "delay", "mix") == .5f);
    recalled.prepareToPlay(48000, 128); CHECK(recalled.lastError().empty());
    const auto out = impulse(recalled);
    CHECK_NEAR(out[0], 3, 1e-5); CHECK_NEAR(out[48], 1.5f, 1e-5);
}

// The editor's add, knob, bypass and remove controls must reach the same
// processor requests, and show values only from the processor's readback.
BESSEL_TEST(editor_effects_add_module_knobs_bypass_and_remove_controls, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    BesselEditor editor(p);
    const auto find = [&](const juce::String &id) -> juce::Component * {
        std::function<juce::Component *(juce::Component &)> search = [&](juce::Component &root) -> juce::Component * {
            if (root.getComponentID() == id) return &root;
            for (auto *child : root.getChildren()) if (auto *found = search(*child)) return found;
            return nullptr;
        };
        return search(editor);
    };
    // Default rig: in -> g(cell 1) -> out. Cell 4 lies on the g -> out wire,
    // cell 0 on in -> g, cell 20 on no wire (appended before the output).
    CHECK(editor.requestAddModule(4, "delay.digital")); waitEffects(p);
    CHECK(editor.requestAddModule(0, "dynamics.gate")); waitEffects(p);
    CHECK(editor.requestAddModule(20, "eq.three_band")); waitEffects(p);
    CHECK(!editor.requestAddModule(4, "utility.gain"));  // Occupied.
    CHECK(!editor.requestAddModule(32, "utility.gain")); // Outside the grid.
    CHECK(!editor.requestAddModule(9, "cab"));           // Needs a file.
    auto shown = p.readEditorState();
    std::vector<std::string> order;
    for (const auto &node : shown.nodes) order.push_back(node.instanceId);
    CHECK(order == std::vector<std::string>({"gate", "g", "delay", "eq"}));
    CHECK(shownNode(shown, "gate").slot == 0 && shownNode(shown, "delay").slot == 4 &&
          shownNode(shown, "eq").slot == 20);
    editor.refreshFromProcessor();
    auto *delayButton = dynamic_cast<juce::Button *>(find("module:delay"));
    CHECK(delayButton && delayButton->isVisible() && delayButton->getButtonText() == "DELAY");
    CHECK(!find("param:time")); // Gain is selected: no generic knobs yet.
    delayButton->onClick();
    auto *title = dynamic_cast<juce::Label *>(find("moduleInspectorTitle"));
    CHECK(title && title->getText().contains("Digital Delay"));
    auto *time = dynamic_cast<juce::Slider *>(find("param:time"));
    auto *mix = dynamic_cast<juce::Slider *>(find("param:mix"));
    auto *bypass = dynamic_cast<juce::ToggleButton *>(find("moduleBypass"));
    auto *remove = dynamic_cast<juce::Button *>(find("removeModule"));
    CHECK(time && mix && bypass && remove);
    CHECK(time->isVisible() && mix->isVisible() && bypass->isVisible() && remove->isVisible());
    CHECK(time->getMinimum() == 1 && time->getMaximum() == 2000 && time->getValue() == 350);
    CHECK(time->getTextFromValue(350).contains("ms"));
    CHECK(!find("gain")->isVisible() && !find("gainState")->isVisible());
    for (auto *control : std::initializer_list<juce::Component *>{time, mix, bypass, remove})
        CHECK(editor.getLocalBounds().contains(control->getBounds()));
    CHECK(!time->getBounds().intersects(mix->getBounds()));
    mix->setValue(.8, juce::sendNotificationSync);
    time->setValue(1, juce::sendNotificationSync);
    CHECK_NEAR(shownValue(p, "delay", "mix"), .8f, 1e-6);
    CHECK(shownValue(p, "delay", "time") == 1);
    bypass->setToggleState(true, juce::sendNotificationSync);
    CHECK(shownValue(p, "delay", "bypass") == 1);
    // Selecting another module rebuilds the knobs for it without sending values.
    dynamic_cast<juce::Button *>(find("module:eq"))->onClick();
    CHECK(find("param:mid_freq") && !find("param:time"));
    CHECK(dynamic_cast<juce::Slider *>(find("param:mid"))->getValue() == 0);
    CHECK_NEAR(shownValue(p, "delay", "mix"), .8f, 1e-6);
    CHECK(shownValue(p, "eq", "mid") == 0 && shownValue(p, "eq", "mid_freq") == 800);
    CHECK(!bypass->getToggleState());
    // The values set through the controls are what the audio renders.
    dynamic_cast<juce::Button *>(find("module:gate"))->onClick();
    dynamic_cast<juce::ToggleButton *>(find("moduleBypass"))->setToggleState(true, juce::sendNotificationSync);
    delayButton->onClick();
    CHECK(bypass->getToggleState());
    bypass->setToggleState(false, juce::sendNotificationSync);
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    const auto out = impulse(p);
    CHECK_NEAR(out[0], 1, 1e-6); CHECK_NEAR(out[48], .8f, 1e-6);
    editor.refreshFromProcessor();
    CHECK_NEAR(mix->getValue(), .8, 1e-6);
    mix->setValue(.25, juce::sendNotificationSync);
    CHECK_NEAR(impulse(p)[48], .25f, 1e-6);
    editor.refreshFromProcessor();
    CHECK_NEAR(mix->getValue(), .25, 1e-6);
    // The automation button assigns a host slot; the knob then moves the host
    // parameter, and a host move shows on the knob.
    auto *automate = dynamic_cast<juce::Button *>(find("auto:mix"));
    CHECK(automate && automate->isVisible() && automate->getButtonText() == "A" && !automate->getToggleState());
    CHECK(editor.getLocalBounds().contains(automate->getBounds()));
    automate->onClick();
    impulse(p, 1); editor.refreshFromProcessor();
    CHECK(automate->getToggleState() && automate->getButtonText() == "A2");
    CHECK(dynamic_cast<juce::Button *>(find("auto:time"))->getButtonText() == "A");
    mix->setValue(.5, juce::sendNotificationSync);
    CHECK_NEAR(p.getParameters()[1]->getValue(), .5f, 1e-6);
    CHECK_NEAR(impulse(p)[48], .5f, 1e-6);
    p.getParameters()[1]->setValue(.75f);
    impulse(p, 1); editor.refreshFromProcessor();
    CHECK_NEAR(mix->getValue(), .75, 1e-6);
    automate->onClick();
    impulse(p, 1); editor.refreshFromProcessor();
    CHECK(!automate->getToggleState() && automate->getButtonText() == "A");
    CHECK_NEAR(mix->getValue(), .75, 1e-6);
    mix->setValue(.25, juce::sendNotificationSync);
    CHECK_NEAR(impulse(p)[48], .25f, 1e-6);
    remove->onClick(); waitEffects(p);
    impulse(p, 1); editor.refreshFromProcessor();
    CHECK(!find("module:delay") && !find("param:time"));
    CHECK(p.readEditorState().nodes.size() == 3);
    editor.setSize(600, 600);
    dynamic_cast<juce::Button *>(find("module:eq"))->onClick();
    for (const auto *id : {"param:low", "param:mid", "param:mid_freq", "param:high", "moduleBypass", "removeModule"})
        CHECK(find(id) && find(id)->isVisible() && editor.getLocalBounds().contains(find(id)->getBounds()));
}

// A whole pedalboard: every effect type in one chain, named from its caption,
// neutral when its parameters say so, and identical after a project reload.
BESSEL_TEST(editor_effects_full_chain_neutral_settings_and_project_roundtrip, "editor_effects") {
    BesselProcessor p;
    const char *previous = "g";
    const std::vector<std::pair<const char *, const char *>> chain{
        {"dynamics.gate", "gate"}, {"dynamics.compressor", "comp"}, {"drive.overdrive", "drive"},
        {"eq.three_band", "eq"}, {"modulation.chorus", "chorus"}, {"delay.digital", "delay"},
        {"reverb.room", "reverb"}};
    for (const auto &[type, id] : chain) { CHECK(insert(p, type, previous)); previous = id; }
    auto shown = p.readEditorState();
    CHECK(shown.nodes.size() == 8);
    for (std::size_t i = 0; i < chain.size(); ++i) CHECK(shown.nodes[i + 1].instanceId == chain[i].second);
    CHECK(shownNode(shown, "comp").parameters.size() == 6 && shownNode(shown, "reverb").parameters.size() == 5);
    CHECK(shownValue(p, "reverb", "decay") == 1.8f && shownValue(p, "drive", "drive") == 15);
    // Neutral settings: the chain passes an impulse through untouched.
    CHECK(p.requestEditorParameter("gate", "bypass", 1));
    CHECK(p.requestEditorParameter("comp", "ratio", 1));
    CHECK(p.requestEditorParameter("drive", "bypass", 1));
    CHECK(p.requestEditorParameter("chorus", "mix", 0));
    CHECK(p.requestEditorParameter("delay", "mix", 0));
    CHECK(p.requestEditorParameter("reverb", "mix", 0));
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    const auto neutral = impulse(p);
    CHECK_NEAR(neutral[0], 1, 1e-5);
    for (std::size_t n = 1; n < neutral.size(); ++n) CHECK_NEAR(neutral[n], 0, 1e-5);
    // Engage everything while running, then reload the project elsewhere.
    CHECK(p.requestEditorParameter("comp", "ratio", 8));
    CHECK(p.requestEditorParameter("comp", "threshold", -30));
    CHECK(p.requestEditorParameter("drive", "bypass", 0));
    CHECK(p.requestEditorParameter("chorus", "mix", .5f));
    CHECK(p.requestEditorParameter("delay", "time", 1));
    CHECK(p.requestEditorParameter("delay", "mix", .4f));
    CHECK(p.requestEditorParameter("reverb", "predelay", 0));
    CHECK(p.requestEditorParameter("reverb", "mix", .6f));
    juce::AudioBuffer<float> audio(2, 128); juce::MidiBuffer midi;
    audio.clear(); p.processBlock(audio, midi);
    CHECK(shownValue(p, "reverb", "mix") == .6f && shownValue(p, "comp", "ratio") == 8);
    juce::MemoryBlock project; p.getStateInformation(project);
    const auto render = [&](BesselProcessor &target) {
        target.releaseResources();
        target.prepareToPlay(48000, 128); CHECK(target.lastError().empty());
        return impulse(target, 40);
    };
    const auto original = render(p);
    BesselProcessor restored;
    restored.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
    CHECK(restored.lastError().empty() && restored.readEditorState().nodes.size() == 8);
    const auto again = render(restored);
    bool wet = false;
    for (std::size_t n = 0; n < original.size(); ++n) {
        CHECK(again[n] == original[n]);
        CHECK(std::isfinite(original[n]));
        wet |= n > 2000 && original[n] != 0; // The 29.7 ms reverb line has come round.
    }
    CHECK(wet);
}

namespace {
std::int32_t shownSlot(BesselProcessor &p, std::string_view node, std::string_view parameter) {
    const auto state = p.readEditorState();
    for (const auto &value : shownNode(state, node).parameters) if (value.id == parameter) return value.hostSlot;
    CHECK(false); return -1;
}
void settle(BesselProcessor &p) {
    juce::AudioBuffer<float> audio(2, 128); juce::MidiBuffer midi;
    for (int block = 0; block < 3; ++block) { audio.clear(); p.processBlock(audio, midi); p.readEditorState(); }
}
}

// Host automation of a module parameter: assigning keeps the sound, the host
// parameter then drives it, editor edits go through the host parameter, and
// releasing keeps the last value.
BESSEL_TEST(editor_automation_assign_drive_edit_and_release_keep_the_sound, "editor_effects") {
    BesselProcessor p;
    CHECK(insert(p, "delay.digital", "g"));
    setDelay(p, 2, 0, .25f);
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    CHECK_NEAR(impulse(p)[96], .25f, 1e-5);
    CHECK(shownSlot(p, "delay", "mix") == -1);
    CHECK(!p.requestEditorAutomation("g", "gain", true));      // Slot 001 is fixed.
    CHECK(!p.requestEditorAutomation("delay", "nope", true));
    CHECK(p.requestEditorAutomation("delay", "mix", true));
    CHECK(p.requestEditorAutomation("delay", "mix", true));     // Already asked: no second slot.
    CHECK(p.requestEditorAutomation("delay", "feedback", true));
    CHECK_NEAR(impulse(p)[96], .25f, 1e-5);                     // Assigning changes nothing audible.
    CHECK(shownSlot(p, "delay", "mix") == 1 && shownSlot(p, "delay", "feedback") == 2);
    CHECK_NEAR(p.getParameters()[1]->getValue(), .25f, 1e-6);   // The host sees the current value.
    CHECK_NEAR(p.getParameters()[2]->getValue(), 0, 1e-6);
    CHECK_NEAR(p.getParameters()[0]->getValue(), .53125f, 1e-6);
    // The host drives the parameter.
    p.getParameters()[1]->setValue(.75f);
    CHECK_NEAR(impulse(p)[96], .75f, 1e-5);
    CHECK_NEAR(shownValue(p, "delay", "mix"), .75f, 1e-6);
    // An editor edit of an automated parameter is a host parameter write.
    CHECK(p.requestEditorParameter("delay", "mix", .5f));
    CHECK_NEAR(p.getParameters()[1]->getValue(), .5f, 1e-6);
    CHECK_NEAR(impulse(p)[96], .5f, 1e-5);
    p.editorParameterGesture("delay", "mix", true);
    p.editorParameterGesture("delay", "mix", false);
    p.editorParameterGesture("delay", "time", true);            // Not automated: nothing to open.
    p.editorParameterGesture("delay", "time", false);
    // Project state carries mapping and value.
    juce::MemoryBlock project; p.getStateInformation(project);
    BesselProcessor restored;
    restored.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
    CHECK(restored.lastError().empty());
    CHECK(shownSlot(restored, "delay", "mix") == 1);
    CHECK_NEAR(shownValue(restored, "delay", "mix"), .5f, 1e-6);
    restored.prepareToPlay(48000, 128); CHECK(restored.lastError().empty());
    CHECK_NEAR(impulse(restored)[96], .5f, 1e-5);
    restored.getParameters()[1]->setValue(1);
    CHECK_NEAR(impulse(restored)[96], 1, 1e-5);
    // Releasing keeps the value; afterwards the slot is deaf and free again.
    CHECK(p.requestEditorAutomation("delay", "mix", false));
    CHECK_NEAR(impulse(p)[96], .5f, 1e-5);
    CHECK(shownSlot(p, "delay", "mix") == -1 && shownSlot(p, "delay", "feedback") == 2);
    CHECK_NEAR(shownValue(p, "delay", "mix"), .5f, 1e-6);
    p.getParameters()[1]->setValue(.9f);
    CHECK_NEAR(impulse(p)[96], .5f, 1e-5);
    CHECK(p.requestEditorParameter("delay", "mix", .1f));
    CHECK_NEAR(impulse(p)[96], .1f, 1e-5);
    CHECK(p.requestEditorAutomation("delay", "time", true));
    settle(p);
    CHECK(shownSlot(p, "delay", "time") == 1);                  // Lowest free slot is reused.
    CHECK_NEAR(impulse(p)[96], .1f, 1e-5);
    // Until an audio block has taken the new mapping, an edit is refused
    // rather than lost on the wrong side of it; afterwards it works.
    CHECK(p.requestEditorAutomation("delay", "mix", true));
    CHECK(!p.requestEditorParameter("delay", "mix", .6f));
    settle(p);
    CHECK(p.requestEditorParameter("delay", "mix", .6f));
    CHECK_NEAR(impulse(p)[96], .6f, 1e-5);
    CHECK(shownSlot(p, "delay", "mix") == 3);
}

BESSEL_TEST(editor_automation_unprepared_remove_and_bank_roundtrip, "editor_effects") {
    EffectsBank bank; BesselProcessor p;
    CHECK(insert(p, "delay.digital", "g"));
    CHECK(insert(p, "eq.three_band", "delay"));
    setDelay(p, 2, 0, .25f);
    // Unprepared: the mapping lives in the document, the value in the host parameter.
    CHECK(p.requestEditorAutomation("delay", "mix", true));
    CHECK(p.requestEditorAutomation("eq", "mid", true));
    CHECK(shownSlot(p, "delay", "mix") == 1 && shownSlot(p, "eq", "mid") == 2);
    CHECK_NEAR(p.getParameters()[1]->getValue(), .25f, 1e-6);
    CHECK_NEAR(p.getParameters()[2]->getValue(), .5f, 1e-6);    // 0 dB in -15..15.
    p.getParameters()[1]->setValue(.8f);
    CHECK_NEAR(shownValue(p, "delay", "mix"), .8f, 1e-6);
    CHECK(p.requestEditorAutomation("eq", "mid", false));
    CHECK(shownSlot(p, "eq", "mid") == -1 && shownValue(p, "eq", "mid") == 0);
    CHECK(p.requestEditorAutomation("eq", "low", true));
    CHECK(shownSlot(p, "eq", "low") == 2);
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    CHECK_NEAR(impulse(p)[96], .8f, 1e-5);
    CHECK(shownSlot(p, "delay", "mix") == 1 && shownSlot(p, "eq", "low") == 2);
    // Removing a module frees its slot; the other mapping keeps working.
    auto token = p.readEditorState().editToken; CHECK(token);
    CHECK(p.requestEditorGraphEdit({Kind::remove, "eq", {}, -1, {}, {}}, *token)); waitEffects(p);
    settle(p); settle(p);
    CHECK(shownSlot(p, "delay", "mix") == 1);
    CHECK_NEAR(impulse(p)[96], .8f, 1e-5);
    CHECK(p.requestEditorAutomation("delay", "feedback", true));
    settle(p);
    CHECK(shownSlot(p, "delay", "feedback") == 2);              // The removed module's slot.
    // A bank preset carries the mapping and its values.
    CHECK(p.requestEditorBank((bank.root / "library").string())); waitEffects(p);
    CHECK(p.requestEditorSavePreset(5, "Automated delay", {}, false)); waitEffects(p);
    const auto saved = PresetBank(bank.root / "library").readSlot(5); CHECK(saved);
    BesselProcessor recalled;
    CHECK(recalled.requestEditorBank((bank.root / "library").string())); waitEffects(recalled);
    CHECK(recalled.requestEditorLoadPreset(5, saved.value->token)); waitEffects(recalled);
    CHECK(shownSlot(recalled, "delay", "mix") == 1 && shownSlot(recalled, "delay", "feedback") == 2);
    CHECK_NEAR(shownValue(recalled, "delay", "mix"), .8f, 1e-6);
    recalled.prepareToPlay(48000, 128); CHECK(recalled.lastError().empty());
    CHECK_NEAR(impulse(recalled)[96], .8f, 1e-5);
    recalled.getParameters()[1]->setValue(.3f);
    CHECK_NEAR(impulse(recalled)[96], .3f, 1e-5);
}

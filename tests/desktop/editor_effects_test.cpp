#include "BesselProcessor.hpp"
#include "BesselEditor.hpp"
#include "HostState.hpp"
#include "support/test_harness.hpp"
#include <chrono>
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
    CHECK(ids == std::vector<std::string>({"amp", "cab", "dynamics.gate", "eq.three_band",
                                           "delay.digital", "utility.gain"}));
    CHECK(types[0].file == "nam" && types[1].file == "wav" && types[2].file.empty());
    CHECK(types[4].title == "Digital Delay" && types[4].category == "Delay");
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
    remove->onClick(); waitEffects(p);
    impulse(p, 1); editor.refreshFromProcessor();
    CHECK(!find("module:delay") && !find("param:time"));
    CHECK(p.readEditorState().nodes.size() == 3);
    editor.setSize(600, 600);
    dynamic_cast<juce::Button *>(find("module:eq"))->onClick();
    for (const auto *id : {"param:low", "param:mid", "param:mid_freq", "param:high", "moduleBypass", "removeModule"})
        CHECK(find(id) && find(id)->isVisible() && editor.getLocalBounds().contains(find(id)->getBounds()));
}

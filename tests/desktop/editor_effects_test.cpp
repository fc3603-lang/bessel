#include "BesselProcessor.hpp"
#include "GlobalSetup.hpp"
#include "Appearance.hpp"
#include "BesselEditor.hpp"
#include "HostState.hpp"
#include "AssetLibrary.hpp"
#include "AnalyserView.hpp"
#include "ModelBrowser.hpp"
#include "bessel/application/graph_edit.hpp"
#include "bessel/modules/effects.hpp"
#include "bessel/engine/pitch.hpp"
#include "support/test_harness.hpp"
#include "support/test_files.hpp"
#include <CoreFoundation/CoreFoundation.h>
#include <set>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <thread>
#include <unistd.h>
using namespace bessel;
using namespace bessel::desktop;
using bessel::test::TemporaryDirectory, bessel::test::halfCabWavBytes, bessel::test::writeTestFile;
namespace {
// Every editor in this program uses its own NAM / IR / preset-library index,
// never this account's one; removed when the program ends.
struct OwnLibraryIndex {
    juce::File folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("bessel-editor-tests-" + juce::String(getpid()));
    bool set = setenv("BESSEL_ASSET_LIBRARY",
        folder.getChildFile("Asset Library.json").getFullPathName().toRawUTF8(), 0) == 0;
    ~OwnLibraryIndex() { folder.deleteRecursively(); }
} ownLibraryIndexFolder;
const bool ownLibraryIndex = ownLibraryIndexFolder.set;
using Kind = EditorGraphEdit::Kind;
// The editor's grid in design units: column centres from x = 112, 70 apart.
constexpr float cellLeft = BesselEditor::gridLeft, cellStep = BesselEditor::gridStepX, cellTop = BesselEditor::gridTop;
constexpr float rowStep = BesselEditor::gridStepY;
juce::Point<float> cellPoint(std::int32_t slot) {
    return {cellLeft + static_cast<float>(gridColumn(slot)) * cellStep,
            cellTop + static_cast<float>(gridRow(slot)) * rowStep};
}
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
// Adds a module to the serial chain at a cell off the wires (the cell
// decides its place in the chain), as an off-wire add did before modules
// could be placed with no cable.
bool chainAt(BesselProcessor &p, const char *type, std::int32_t slot) {
    for (const auto &c : p.readEditorState().connections)
        if (c.sourceId != "in" && (c.destinationId == "level" || c.destinationId == "convert" || c.destinationId == "out"))
            return insert(p, type, c.sourceId.c_str(), slot, c.destinationId.c_str());
    return false;
}
// The reference three-tap cabinet IR (mono float WAV) in a private directory.
struct IrFile {
    TemporaryDirectory folder{"bessel-editor-add"};
    std::filesystem::path directory{folder.path}, path;
    explicit IrFile(unsigned rate = 48000) : path(writeTestFile(directory / "half.wav", halfCabWavBytes(rate))) {}
};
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
// Feedback and mix as fractions; the delay takes percent. The repeat high cut is
// set off so echoes are exact copies.
void setDelay(BesselProcessor &p, float ms, float feedback, float mix) {
    CHECK(p.requestEditorParameter("delay", "time", ms));
    CHECK(p.requestEditorParameter("delay", "feedback", feedback * 100));
    CHECK(p.requestEditorParameter("delay", "mix", mix * 100));
    CHECK(p.requestEditorParameter("delay", "high_cut", 20000));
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
    // The catalogue heads follow the three original ones.
    CHECK(ids.size() > 6 + bessel::headModels().size());
    for (std::size_t i = 0; i < bessel::headModels().size(); ++i) CHECK(ids[6 + i] == bessel::headModels()[i].typeId);
    ids.erase(ids.begin() + 6, ids.begin() + 6 + static_cast<std::ptrdiff_t>(bessel::headModels().size()));
    // Each catalogue's models follow its original type.
    const auto follow = [&](const std::string &original, auto models) {
        const auto at = static_cast<std::size_t>(std::find(ids.begin(), ids.end(), original) - ids.begin());
        CHECK(at + models.size() < ids.size());
        for (std::size_t i = 0; i < models.size(); ++i) CHECK(ids[at + 1 + i] == models[i].typeId);
        ids.erase(ids.begin() + static_cast<std::ptrdiff_t>(at) + 1, ids.begin() + static_cast<std::ptrdiff_t>(at + 1 + models.size()));
    };
    for (const auto &family : bessel::presetFamilies()) {
        std::vector<bessel::PresetModel> members;
        for (const auto &m : bessel::presetModels()) if (m.base == family.base) members.push_back(m);
        follow(std::string(family.base), members);
    }
    // The catalogue drives follow the four original ones.
    for (std::size_t i = 0; i < bessel::driveModels().size(); ++i) CHECK(ids[12 + i] == bessel::driveModels()[i].typeId);
    ids.erase(ids.begin() + 12, ids.begin() + 12 + static_cast<std::ptrdiff_t>(bessel::driveModels().size()));
    follow("delay.digital", bessel::delayModels());
    follow("reverb.room", bessel::reverbModels());
    follow("modulation.chorus", bessel::chorusModels());
    follow("modulation.phaser", bessel::phaserModels());
    follow("modulation.flanger", bessel::flangerModels());
    CHECK(ids == std::vector<std::string>({"amp", "cab", "ir.player", "head.clean", "head.edge", "head.high_gain", "dynamics.gate", "dynamics.compressor",
                                           "drive.overdrive", "drive.mid_boost", "drive.hard_clip",
                                           "drive.fuzz", "eq.parametric", "eq.graphic", "filter.basic",
                                           "filter.wah", "filter.formant", "dynamics.multiband",
                                           "distortion.dynamic", "stereo.enhancer", "volume.pan",
                                           "delay.multitap", "delay.tentap", "delay.dense", "delay.matrix",
                                           "modulation.ring", "modulation.rotary", "filter.resonator",
                                           "modulation.chorus",
                                           "modulation.tremolo", "modulation.phaser", "modulation.flanger",
                                           "delay.digital", "reverb.room", "routing.crossover", "routing.mixer", "routing.multiplexer", "analysis.rta", "tool.looper", "routing.send", "routing.return", "pitch.shifter", "pitch.synth", "pitch.vocoder", "eq.tonematch", "utility.gain"}));
    const auto h = bessel::headModels().size(); // The catalogue heads after the original three.
    CHECK(types[6].title == bessel::headModels()[0].title && types[6].category == "Amp" && types[6].file.empty());
    CHECK(types[0].file == "nam" && types[1].file == "wav" && types[2].file == "wav" && types[6 + h].file.empty());
    CHECK(types[2].title == "IR Player" && types[2].category == "Cab");
    CHECK(types[3].title == "58 Clean Head" && types[3].category == "Amp" && types[3].file.empty());
    CHECK(types[5].title == "60 High Gain Head" && types[5].category == "Amp");
    const auto titled = [&](const std::string &id) -> const EditorModuleType & {
        return *std::find_if(types.begin(), types.end(), [&](const auto &t) { return t.typeId == id; });
    };
    CHECK(titled("delay.digital").title == "15 Digital Delay" && titled("delay.digital").category == "Delay");
    CHECK(titled("reverb.room").title == "16 Reverb" && titled("reverb.room").category == "Reverb");
    CHECK(titled("modulation.chorus").title == "13 Chorus" && titled("modulation.flanger").title == "12 Flanger");
    CHECK(titled("modulation.phaser").title == "10 Phaser" && titled("modulation.phaser").category == "Modulation");
    CHECK(titled("delay.multitap").title == "13 Multitap Delay" && titled("filter.basic").title == "Filter");
    CHECK(titled("dynamics.compressor").title == "11 Compressor" && titled("filter.wah").title == "08 Wah");
    CHECK(titled("drive.mid_boost").title == "22 Mid Boost Overdrive" && titled("drive.mid_boost").category == "Drive");
}

// Unprepared edits live in the configured document and must reach the DSP on
// prepare: checked with exact delay taps, not with a readback alone.
BESSEL_TEST(editor_effects_insert_and_parameters_while_unprepared_reach_audio, "editor_effects") {
    BesselProcessor p;
    CHECK(insert(p, "dynamics.gate", "g"));
    CHECK(insert(p, "delay.digital", "gate", 12));
    CHECK(insert(p, "eq.parametric", "gate", -1, "delay")); // On the gate -> delay connection.
    auto shown = p.readEditorState();
    std::vector<std::string> order;
    for (const auto &node : shown.nodes) order.push_back(node.instanceId);
    CHECK(order == std::vector<std::string>({"g", "gate", "peq", "delay"}));
    CHECK(shownNode(shown, "delay").slot == 12 && shownNode(shown, "g").slot == -1); // Level: no cell.
    CHECK(shownNode(shown, "g").parameters.empty()); // Host Slot 001 owns it.
    const auto &delay = shownNode(shown, "delay");
    CHECK(delay.typeId == "delay.digital" && delay.parameters.size() == 7);
    CHECK(delay.parameters[0].id == "mode" && delay.parameters[0].choices.size() == 2);
    CHECK(delay.parameters[1].id == "time" && delay.parameters[1].unit == "ms");
    CHECK(delay.parameters[1].value == 375 && delay.parameters[1].maximum == 4000);
    CHECK(delay.parameters[2].id == "division" && delay.parameters[2].choices.size() == 6);
    CHECK(delay.parameters[6].id == "bypass" && delay.parameters[6].discrete && delay.parameters[6].choices.empty());
    CHECK(!insert(p, "delay.digital", "missing"));
    CHECK(!insert(p, "reverb.none", "g"));
    CHECK(!insert(p, "delay.digital", "g", -1, "delay")); // No such connection.
    CHECK(!insert(p, "amp", "g"));                          // Needs a file.
    CHECK(!p.requestEditorParameter("delay", "time", 4001));
    CHECK(!p.requestEditorParameter("delay", "bypass", .5f));
    CHECK(!p.requestEditorParameter("delay", "depth", 1));
    CHECK(!p.requestEditorParameter("missing", "time", 10));
    CHECK(!p.requestEditorParameter("g", "gain", 2));
    setDelay(p, 1, .5f, .25f); // 48 frames at 48 kHz.
    CHECK(p.requestEditorParameter("gate", "bypass", 1)); // Keep the impulse audible.
    CHECK(shownValue(p, "delay", "time") == 1 && shownValue(p, "delay", "mix") == 25);
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    const auto out = impulse(p);
    CHECK_NEAR(out[0], 1, 1e-6); CHECK_NEAR(out[48], .25f, 1e-6);
    CHECK_NEAR(out[96], .125f, 1e-6); CHECK_NEAR(out[144], .0625f, 1e-6);
    CHECK_NEAR(out[47], 0, 1e-7); CHECK_NEAR(out[49], 0, 1e-7);
    CHECK(shownValue(p, "delay", "mix") == 25 && shownValue(p, "gate", "bypass") == 1);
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
    CHECK(p.requestEditorParameter("delay", "mix", 50));
    CHECK_NEAR(impulse(p)[48], .5f, 1e-6);
    CHECK(shownValue(p, "delay", "mix") == 50);
    CHECK(p.readAppliedState()->applied.generation == generation); // No graph rebuild.
    CHECK(p.requestEditorParameter("delay", "time", 2)); // Crossfades to 96 frames.
    impulse(p); // Let the 1024-frame tap crossfade finish before measuring.
    const auto moved = impulse(p, 2);
    CHECK_NEAR(moved[96], .5f, 1e-6); CHECK_NEAR(moved[48], 0, 1e-6);
    // Far more requests than the control queue holds: the last one must win.
    for (int i = 1; i <= 300; ++i) CHECK(p.requestEditorParameter("delay", "mix", i / 4.f));
    for (int round = 0; round < 8; ++round) { impulse(p, 1); p.readEditorState(); }
    CHECK_NEAR(shownValue(p, "delay", "mix"), 75, 1e-7);
    CHECK_NEAR(impulse(p)[96], .75f, 1e-6);
    // Host Gain and module parameters do not disturb each other.
    p.getParameters()[0]->setValue(.5625f);
    const auto doubled = impulse(p);
    CHECK_NEAR(doubled[0], 2, 1e-5); CHECK_NEAR(doubled[96], 1.5f, 1e-5);
    // A structural edit keeps the latest applied values.
    const auto token = p.readEditorState().editToken; CHECK(token);
    CHECK(p.requestEditorGraphEdit({Kind::place, "delay", {}, 20, {}, {}}, *token)); waitEffects(p);
    CHECK_NEAR(impulse(p)[96], 1.5f, 1e-5);
    CHECK(shownNode(p.readEditorState(), "delay").slot == 20);
    CHECK_NEAR(shownValue(p, "delay", "mix"), 75, 1e-7);
    CHECK(shownValue(p, "delay", "time") == 2);
    // Project state from the running instance restores the same sound elsewhere.
    juce::MemoryBlock project; p.getStateInformation(project);
    BesselProcessor restored;
    restored.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
    CHECK(restored.lastError().empty());
    CHECK_NEAR(shownValue(restored, "delay", "mix"), 75, 1e-7);
    restored.prepareToPlay(48000, 128); CHECK(restored.lastError().empty());
    const auto again = impulse(restored);
    CHECK_NEAR(again[0], 2, 1e-5); CHECK_NEAR(again[96], 1.5f, 1e-5);
    // Editing the restored project before it runs keeps everything else.
    restored.releaseResources();
    CHECK(restored.requestEditorParameter("delay", "mix", 25));
    CHECK(shownValue(restored, "delay", "time") == 2);
    restored.prepareToPlay(48000, 128); CHECK(restored.lastError().empty());
    const auto edited = impulse(restored);
    CHECK_NEAR(edited[0], 2, 1e-5); CHECK_NEAR(edited[96], .5f, 1e-5);
}

BESSEL_TEST(editor_effects_remove_and_bank_roundtrip_keep_modules_and_values, "editor_effects") {
    EffectsBank bank; BesselProcessor p;
    CHECK(insert(p, "eq.parametric", "g"));
    CHECK(insert(p, "delay.digital", "peq"));
    CHECK(insert(p, "utility.gain", "delay"));
    setDelay(p, 1, 0, .5f);
    CHECK(p.requestEditorParameter("gain", "gain", 3));
    CHECK(p.requestEditorParameter("peq", "b2_gain", -6));
    auto token = p.readEditorState().editToken; CHECK(token);
    CHECK(p.requestEditorGraphEdit({Kind::remove, "peq", {}, -1, {}, {}}, *token)); waitEffects(p);
    CHECK(p.readEditorState().nodes.size() == 3);
    CHECK(p.requestEditorBank((bank.root / "library").string())); waitEffects(p);
    CHECK(p.requestEditorSavePreset(3, "Delay then gain", {}, false)); waitEffects(p);
    const auto saved = PresetBank(bank.root / "library").readSlot(3); CHECK(saved);
    BesselProcessor recalled;
    CHECK(recalled.requestEditorBank((bank.root / "library").string())); waitEffects(recalled);
    CHECK(recalled.requestEditorLoadPreset(3, saved.value->token)); waitEffects(recalled);
    const auto shown = recalled.readEditorState();
    CHECK(shown.nodes.size() == 3 && shown.nodes[1].instanceId == "delay" && shown.nodes[2].instanceId == "gain");
    CHECK(shownValue(recalled, "gain", "gain") == 3 && shownValue(recalled, "delay", "mix") == 50);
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
    // cell 0 on the wire from the IN marker, cell 20 on no wire (appended before the output).
    CHECK(editor.requestAddModule(4, "delay.digital")); waitEffects(p);
    CHECK(editor.requestAddModule(0, "dynamics.gate")); waitEffects(p);
    CHECK(editor.requestAddModule(20, "eq.parametric")); waitEffects(p);
    CHECK(!editor.requestAddModule(4, "utility.gain"));  // Occupied.
    CHECK(!editor.requestAddModule(gridSlots, "utility.gain")); // Outside the grid.
    CHECK(!editor.requestAddModule(9, "cab"));           // Needs a file.
    auto shown = p.readEditorState();
    std::vector<std::string> order;
    for (const auto &node : shown.nodes) order.push_back(node.instanceId);
    CHECK(order == std::vector<std::string>({"g", "gate", "delay", "peq"}));
    CHECK(shownNode(shown, "gate").slot == 0 && shownNode(shown, "delay").slot == 4 &&
          shownNode(shown, "peq").slot == 20);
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
    CHECK(time->getMinimum() == 1 && time->getMaximum() == 4000 && time->getValue() == 375);
    CHECK(time->getTextFromValue(375).contains("ms"));
    CHECK(!find("gain")->isVisible() && !find("gainState")->isVisible());
    for (auto *control : std::initializer_list<juce::Component *>{time, mix, bypass, remove})
        CHECK(editor.getLocalBounds().contains(control->getBounds()));
    CHECK(!time->getBounds().intersects(mix->getBounds()));
    mix->setValue(80, juce::sendNotificationSync);
    time->setValue(1, juce::sendNotificationSync);
    CHECK_NEAR(shownValue(p, "delay", "mix"), 80, 1e-6);
    CHECK(shownValue(p, "delay", "time") == 1);
    bypass->setToggleState(true, juce::sendNotificationSync);
    CHECK(shownValue(p, "delay", "bypass") == 1);
    // Selecting another module rebuilds the knobs for it without sending values.
    dynamic_cast<juce::Button *>(find("module:peq"))->onClick();
    // Thirty knobs: tabs by band, two bands a tab, a band to a row.
    CHECK(find("param:b1_freq") && find("param:b2_freq") && !find("param:b3_freq") && !find("param:time"));
    CHECK(dynamic_cast<juce::Button *>(find("knobTab0"))->getButtonText() == "Band 1-2");
    CHECK(dynamic_cast<juce::Button *>(find("knobTab2"))->getButtonText() == "Band 5" && !find("knobTab3")->isVisible());
    CHECK(find("param:b2_on")->getY() > find("param:b1_on")->getY() && find("param:b2_on")->getX() == find("param:b1_on")->getX());
    dynamic_cast<juce::Button *>(find("knobTab1"))->onClick();
    CHECK(find("param:b3_freq") && find("param:b4_freq") && !find("param:b2_freq"));
    dynamic_cast<juce::Button *>(find("knobTab0"))->onClick();
    // A log knob (frequency): its middle is 632 Hz. The same knob slot showing a linear
    // parameter afterwards has its middle at the middle of the range again.
    auto *freqKnob = dynamic_cast<juce::Slider *>(find("param:b2_freq"));
    CHECK_NEAR(freqKnob->proportionOfLengthToValue(.5), std::sqrt(20.0 * 20000.0), .5);
    delayButton->onClick();
    for (auto *child : editor.getChildren())
        if (auto *knob = dynamic_cast<juce::Slider *>(child); knob && knob->isVisible() &&
            knob->getComponentID().startsWith("param:") && knob->getComponentID() != "param:high_cut")
            CHECK_NEAR(knob->proportionOfLengthToValue(.5), (knob->getMinimum() + knob->getMaximum()) / 2, 1e-6);
    dynamic_cast<juce::Button *>(find("module:peq"))->onClick();
    CHECK(dynamic_cast<juce::Slider *>(find("param:b2_gain"))->getValue() == 0);
    CHECK_NEAR(shownValue(p, "delay", "mix"), 80, 1e-6);
    CHECK(shownValue(p, "peq", "b2_gain") == 0 && shownValue(p, "peq", "b2_freq") == 250);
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
    CHECK_NEAR(mix->getValue(), 80, 1e-6);
    mix->setValue(25, juce::sendNotificationSync);
    CHECK_NEAR(impulse(p)[48], .25f, 1e-6);
    editor.refreshFromProcessor();
    CHECK_NEAR(mix->getValue(), 25, 1e-6);
    // The automation button assigns a host slot; the knob then moves the host
    // parameter, and a host move shows on the knob.
    auto *automate = dynamic_cast<juce::Button *>(find("auto:mix"));
    CHECK(automate && automate->isVisible() && automate->getButtonText() == "A" && !automate->getToggleState());
    CHECK(editor.getLocalBounds().contains(automate->getBounds()));
    automate->onClick();
    impulse(p, 1); editor.refreshFromProcessor();
    CHECK(automate->getToggleState() && automate->getButtonText() == "A2");
    CHECK(dynamic_cast<juce::Button *>(find("auto:time"))->getButtonText() == "A");
    mix->setValue(50, juce::sendNotificationSync);
    CHECK_NEAR(p.getParameters()[1]->getValue(), .5f, 1e-6);
    CHECK_NEAR(impulse(p)[48], .5f, 1e-6);
    p.getParameters()[1]->setValue(.75f);
    impulse(p, 1); editor.refreshFromProcessor();
    CHECK_NEAR(mix->getValue(), 75, 1e-6);
    automate->onClick();
    impulse(p, 1); editor.refreshFromProcessor();
    CHECK(!automate->getToggleState() && automate->getButtonText() == "A");
    CHECK_NEAR(mix->getValue(), 75, 1e-6);
    mix->setValue(25, juce::sendNotificationSync);
    CHECK_NEAR(impulse(p)[48], .25f, 1e-6);
    remove->onClick(); waitEffects(p);
    impulse(p, 1); editor.refreshFromProcessor();
    CHECK(!find("module:delay") && !find("param:time"));
    CHECK(p.readEditorState().nodes.size() == 3);
    editor.setSize(600, 600);
    dynamic_cast<juce::Button *>(find("module:peq"))->onClick(); // Back at its first page.
    for (const auto *id : {"param:b1_gain", "param:b1_freq", "param:b2_q", "knobTab2", "moduleBypass", "removeModule"})
        CHECK(find(id) && find(id)->isVisible() && editor.getLocalBounds().contains(find(id)->getBounds()));
    dynamic_cast<juce::Button *>(find("knobTab2"))->onClick();
    CHECK(find("param:b5_gain") && find("param:b5_gain")->isVisible() && !find("param:b1_gain"));
}

// A whole pedalboard: every effect type in one chain, named from its caption,
// neutral when its parameters say so, and identical after a project reload.
BESSEL_TEST(editor_effects_full_chain_neutral_settings_and_project_roundtrip, "editor_effects") {
    BesselProcessor p;
    const char *previous = "g";
    const std::vector<std::pair<const char *, const char *>> chain{
        {"dynamics.gate", "gate"}, {"dynamics.compressor", "comp"}, {"drive.overdrive", "drive"},
        {"eq.parametric", "peq"}, {"modulation.chorus", "chorus"}, {"delay.digital", "delay"},
        {"reverb.room", "reverb"}};
    for (const auto &[type, id] : chain) { CHECK(insert(p, type, previous)); previous = id; }
    auto shown = p.readEditorState();
    CHECK(shown.nodes.size() == 8);
    for (std::size_t i = 0; i < chain.size(); ++i) CHECK(shown.nodes[i + 1].instanceId == chain[i].second);
    CHECK(shownNode(shown, "comp").parameters.size() == 6 && shownNode(shown, "reverb").parameters.size() == 8);
    CHECK(shownValue(p, "reverb", "decay") == 1.8f && shownValue(p, "drive", "drive") == 3);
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
    CHECK(p.requestEditorParameter("chorus", "mix", 50));
    CHECK(p.requestEditorParameter("delay", "time", 1));
    CHECK(p.requestEditorParameter("delay", "mix", 40));
    CHECK(p.requestEditorParameter("reverb", "predelay", 0));
    CHECK(p.requestEditorParameter("reverb", "mix", 60));
    juce::AudioBuffer<float> audio(2, 128); juce::MidiBuffer midi;
    audio.clear(); p.processBlock(audio, midi);
    CHECK(shownValue(p, "reverb", "mix") == 60 && shownValue(p, "comp", "ratio") == 8);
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
    CHECK_NEAR(shownValue(p, "delay", "mix"), 75, 1e-6);
    // An editor edit of an automated parameter is a host parameter write.
    CHECK(p.requestEditorParameter("delay", "mix", 50));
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
    CHECK_NEAR(shownValue(restored, "delay", "mix"), 50, 1e-6);
    restored.prepareToPlay(48000, 128); CHECK(restored.lastError().empty());
    CHECK_NEAR(impulse(restored)[96], .5f, 1e-5);
    restored.getParameters()[1]->setValue(1);
    CHECK_NEAR(impulse(restored)[96], 1, 1e-5);
    // Releasing keeps the value; afterwards the slot is deaf and free again.
    CHECK(p.requestEditorAutomation("delay", "mix", false));
    CHECK_NEAR(impulse(p)[96], .5f, 1e-5);
    CHECK(shownSlot(p, "delay", "mix") == -1 && shownSlot(p, "delay", "feedback") == 2);
    CHECK_NEAR(shownValue(p, "delay", "mix"), 50, 1e-6);
    p.getParameters()[1]->setValue(.9f);
    CHECK_NEAR(impulse(p)[96], .5f, 1e-5);
    CHECK(p.requestEditorParameter("delay", "mix", 10));
    CHECK_NEAR(impulse(p)[96], .1f, 1e-5);
    CHECK(p.requestEditorAutomation("delay", "time", true));
    settle(p);
    CHECK(shownSlot(p, "delay", "time") == 1);                  // Lowest free slot is reused.
    CHECK_NEAR(impulse(p)[96], .1f, 1e-5);
    // Until an audio block has taken the new mapping, an edit is refused
    // rather than lost on the wrong side of it; afterwards it works.
    CHECK(p.requestEditorAutomation("delay", "mix", true));
    CHECK(!p.requestEditorParameter("delay", "mix", 60));
    settle(p);
    CHECK(p.requestEditorParameter("delay", "mix", 60));
    CHECK_NEAR(impulse(p)[96], .6f, 1e-5);
    CHECK(shownSlot(p, "delay", "mix") == 3);
}

// The host's own parameter list names an automated slot after what it drives
// and shows values in the parameter's units; a freed slot goes back to its
// number. Expected texts follow from the parameter ranges (Parametric EQ gain
// -18..18 dB; frequency 20 Hz..20 kHz on a log scale, so its middle is
// sqrt(20 x 20000) = 632 Hz), not from the formatting code.
namespace {
struct InfoListener final : juce::AudioProcessorListener {
    int infoChanges = 0;
    void audioProcessorParameterChanged(juce::AudioProcessor *, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor *, const ChangeDetails &details) override {
        infoChanges += details.parameterInfoChanged;
    }
};
}
BESSEL_TEST(editor_automation_names_host_parameters_after_their_targets, "editor_effects") {
    BesselProcessor p;
    InfoListener listener; p.addListener(&listener);
    const auto name = [](BesselProcessor &q, int slot) { return q.getParameters()[slot]->getName(64); };
    CHECK(insert(p, "eq.parametric", "g"));
    CHECK(insert(p, "eq.parametric", "peq"));
    const auto second = p.readEditorState().nodes[2].instanceId;
    CHECK(second != "peq");
    CHECK(name(p, 0) == "Host Slot 001" && name(p, 1) == "Host Slot 002");
    CHECK(p.getParameters()[1]->getText(.25f, 64) == "0.25");
    listener.infoChanges = 0;
    CHECK(p.requestEditorAutomation("peq", "b2_gain", true));
    CHECK(p.requestEditorAutomation("peq", "b2_freq", true));
    CHECK(p.requestEditorAutomation("peq", "bypass", true));
    CHECK(p.requestEditorAutomation(second, "b2_gain", true));
    (void)p.readEditorState();
    CHECK(listener.infoChanges >= 1);
    CHECK(name(p, 0) == "Host Slot 001");
    CHECK(name(p, 1) == "Parametric EQ Band 2 gain");
    CHECK(name(p, 2) == "Parametric EQ Band 2 freq");
    CHECK(name(p, 3) == "Parametric EQ Bypass");
    CHECK(name(p, 4) == juce::String("Parametric EQ (") + second + ") Band 2 gain");
    CHECK(name(p, 5) == "Host Slot 006");
    CHECK(p.getParameters()[1]->getName(6) == "Parame");
    // Values in units.
    auto *mid = p.getParameters()[1], *freq = p.getParameters()[2], *bypass = p.getParameters()[3];
    CHECK(mid->getText(.5f, 64) == "0.0 dB");
    CHECK(mid->getText(.75f, 64) == "9.0 dB");
    CHECK(mid->getText(0, 64) == "-18.0 dB");
    CHECK(freq->getText(.5f, 64) == "632 Hz");
    CHECK(freq->getText(0, 64) == "20 Hz" && freq->getText(1, 64) == "20000 Hz");
    CHECK(bypass->getText(0, 64) == "Off" && bypass->getText(1, 64) == "On");
    CHECK_NEAR(mid->getValueForText("9 dB"), .75f, 1e-6);
    CHECK_NEAR(mid->getValueForText("-40"), 0, 1e-6);
    CHECK_NEAR(freq->getValueForText("632.4555"), .5f, 1e-5);
    CHECK_NEAR(freq->getValueForText("200"), 1.f / 3, 1e-5); // One decade of three.
    CHECK_NEAR(bypass->getValueForText("On"), 1, 1e-6);
    CHECK_NEAR(bypass->getValueForText("off"), 0, 1e-6);
    // Polling again reports nothing new.
    const auto settled = listener.infoChanges;
    (void)p.readEditorState(); (void)p.readEditorState();
    CHECK(listener.infoChanges == settled);
    // A restored project names its slots without a single audio block,
    // prepared or not.
    juce::MemoryBlock project; p.getStateInformation(project);
    for (const bool prepared : {false, true}) {
        BesselProcessor restored;
        if (prepared) { restored.prepareToPlay(48000, 128); CHECK(restored.lastError().empty()); }
        InfoListener heard; restored.addListener(&heard);
        restored.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
        CHECK(restored.lastError().empty());
        (void)restored.readEditorState(); // What the posted refresh does on the message thread.
        CHECK(heard.infoChanges >= 1);
        CHECK(name(restored, 1) == "Parametric EQ Band 2 gain" && name(restored, 3) == "Parametric EQ Bypass");
        CHECK(name(restored, 4) == juce::String("Parametric EQ (") + second + ") Band 2 gain");
        restored.removeListener(&heard);
    }
    // Released, or its module removed: the slot is a number again.
    CHECK(p.requestEditorAutomation("peq", "b2_freq", false));
    (void)p.readEditorState();
    CHECK(name(p, 2) == "Host Slot 003" && name(p, 1) == "Parametric EQ Band 2 gain");
    CHECK(p.getParameters()[2]->getText(.5f, 64) == "0.5");
    const auto token = p.readEditorState().editToken; CHECK(token.has_value());
    CHECK(p.requestEditorGraphEdit({Kind::remove, second, {}, -1, {}, {}}, *token)); waitEffects(p);
    (void)p.readEditorState();
    CHECK(name(p, 4) == "Host Slot 005" && name(p, 1) == "Parametric EQ Band 2 gain");
    p.removeListener(&listener);
}

// A host that sends no audio (Logic with the transport stopped and another
// track selected) must not leave the editor stuck: after the quiet period the
// processor applies what is waiting itself, edit after edit, and the result is
// what the host then hears and saves.
BESSEL_TEST(editor_edits_apply_while_the_host_sends_no_audio, "editor_effects") {
    struct Idle {
        Idle() { BesselProcessor::idleApplyMilliseconds.store(0); }
        ~Idle() { BesselProcessor::idleApplyMilliseconds.store(-1); }
    };
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    CHECK_NEAR(impulse(p)[0], 1, 1e-5);
    // Off: an edit waits for audio (the behaviour the user was stuck in).
    auto token = p.readEditorState().editToken; CHECK(token.has_value());
    CHECK(p.requestEditorGraphEdit({Kind::insert, "g", {}, -1, "delay.digital", {}}, *token));
    for (int n = 0; n < 200 && p.readEditorState().editorBusy; ++n)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    CHECK(p.readEditorState().pending && !p.readEditorState().editToken);
    {
        Idle idle;
        // The first poll starts the quiet period, the next one applies.
        (void)p.readEditorState();
        auto shown = p.readEditorState();
        CHECK(!shown.pending && shown.editToken.has_value());
        CHECK(shown.nodes.size() == 2 && shown.nodes[1].typeId == "delay.digital");
        // Further edits, a parameter and an automation mapping, still without audio.
        CHECK(p.requestEditorGraphEdit({Kind::insert, "delay", {}, -1, "eq.parametric", {}}, *shown.editToken));
        for (int n = 0; n < 400; ++n) {
            shown = p.readEditorState();
            if (!shown.pending && !shown.editorBusy && shown.nodes.size() == 3) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        CHECK(shown.nodes.size() == 3 && shown.editToken.has_value());
        CHECK(p.requestEditorParameter("delay", "time", 2));
        CHECK(p.requestEditorParameter("delay", "feedback", 0));
        CHECK(p.requestEditorParameter("delay", "mix", 25));
        CHECK(p.requestEditorAutomation("delay", "mix", true));
        (void)p.readEditorState(); (void)p.readEditorState();
        CHECK(shownSlot(p, "delay", "mix") == 1);
        CHECK(p.requestEditorParameter("delay", "mix", 50)); // Accepted: the mapping is applied.
        (void)p.readEditorState(); (void)p.readEditorState();
        CHECK(p.requestEditorUndo(false, *p.readEditorState().editToken));
        for (int n = 0; n < 400; ++n) {
            shown = p.readEditorState();
            if (!shown.pending && !shown.editorBusy && shown.nodes.size() == 2) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        CHECK(shown.nodes.size() == 2 && shown.canRedo);
        // Saved as shown, and no meter or tuner reading came from the silent blocks.
        juce::MemoryBlock project; p.getStateInformation(project);
        BesselProcessor restored;
        restored.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
        CHECK(restored.readEditorState().nodes.size() == 2);
    }
    // Audio returns: the host hears the chain built meanwhile (2 ms = 96 frames).
    const auto heard = impulse(p);
    CHECK_NEAR(heard[96], .5f, 1e-4);
}

// Delay tempo sync end to end: the host's tempo reaches the module through
// processBlock, Mode and Division are stepped knobs that name their positions,
// the host sees those names, and a Free project reopens on its own time.
// Frames by hand at 48 kHz: 1/8 at 120 BPM = 12000, at 150 BPM = 9600.
namespace {
struct Tempo final : juce::AudioPlayHead {
    double bpm = 120;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo info; info.setBpm(bpm); info.setIsPlaying(true); info.setTimeInSamples(0);
        return info;
    }
};
std::size_t firstEcho(BesselProcessor &p, std::size_t frames) {
    juce::AudioBuffer<float> audio(2, 128); juce::MidiBuffer midi;
    for (int settle = 0; settle < 1200; ++settle) { audio.clear(); p.processBlock(audio, midi); } // Empty the line.
    for (std::size_t done = 0; done < frames; done += 128) {
        audio.clear();
        if (done == 0) { audio.setSample(0, 0, 1); audio.setSample(1, 0, 1); }
        p.processBlock(audio, midi);
        for (int n = done == 0 ? 1 : 0; n < 128; ++n)
            if (std::abs(audio.getSample(0, n)) > 1e-6f) return done + static_cast<std::size_t>(n);
    }
    return 0;
}
}
BESSEL_TEST(editor_delay_sync_follows_host_tempo_with_a_named_choice_knob, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p; Tempo tempo; p.setPlayHead(&tempo);
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    BesselEditor editor(p);
    CHECK(insert(p, "delay.digital", "g"));
    impulse(p); setDelay(p, 10, 0, .5f); impulse(p);
    CHECK(firstEcho(p, 2000) == 480);
    juce::MemoryBlock unsynced; p.getStateInformation(unsynced);
    CHECK(!p.requestEditorParameter("delay", "division", 6) && !p.requestEditorParameter("delay", "division", 1.5f));
    CHECK(!p.requestEditorParameter("delay", "mode", 2));
    CHECK(p.requestEditorParameter("delay", "division", 1)); impulse(p);
    CHECK(firstEcho(p, 2000) == 480); // Still Free: the division waits for Sync.
    CHECK(p.requestEditorParameter("delay", "mode", 1)); impulse(p);
    CHECK(firstEcho(p, 20000) == 12000);
    tempo.bpm = 150;
    CHECK(firstEcho(p, 20000) == 9600);
    // The knobs: stepped, named.
    const auto find = [&](const juce::String &id) -> juce::Component * {
        for (auto *child : editor.getChildren()) if (child->getComponentID() == id) return child;
        return nullptr;
    };
    editor.refreshFromProcessor();
    auto *module = dynamic_cast<juce::Button *>(find("module:delay"));
    CHECK(module != nullptr);
    module->onClick(); editor.refreshFromProcessor();
    auto *mode = dynamic_cast<juce::Slider *>(find("param:mode"));
    CHECK(mode && mode->getTextFromValue(0) == "Free" && mode->getTextFromValue(1) == "Sync");
    auto *knob = dynamic_cast<juce::Slider *>(find("param:division"));
    CHECK(knob && knob->isVisible() && knob->getInterval() == 1 && knob->getMaximum() == 5);
    CHECK(knob->getValue() == 1 && knob->getTextFromValue(1) == "1/8" && knob->getTextFromValue(0) == "1/16");
    CHECK(knob->getValueFromText("1/8 dotted") == 2);
    knob->setValue(3, juce::sendNotificationSync); impulse(p);
    CHECK(shownValue(p, "delay", "division") == 3);
    CHECK(firstEcho(p, 30000) == 19200); // 1/4 at 150 BPM.
    // Automated: the host parameter names the positions and steps between them.
    CHECK(p.requestEditorAutomation("delay", "division", true)); settle(p);
    auto *host = p.getParameters()[1];
    CHECK(host->getName(64) == "15 Digital Delay Division");
    CHECK(host->getText(host->getValue(), 64) == "1/4" && host->getText(0, 64) == "1/16" &&
          host->getText(1, 64) == "1/8 triplet");
    CHECK_NEAR(host->getValueForText("1/2"), .8f, 1e-6);
    host->setValue(.2f); settle(p);                 // 1 of 5: 1/8.
    CHECK(shownValue(p, "delay", "division") == 1);
    CHECK(firstEcho(p, 20000) == 9600);
    // Saved and reopened with the choice; the Free project keeps its own time.
    juce::MemoryBlock synced; p.getStateInformation(synced);
    BesselProcessor again; Tempo slow; slow.bpm = 120; again.setPlayHead(&slow);
    again.setStateInformation(synced.getData(), static_cast<int>(synced.getSize()));
    again.prepareToPlay(48000, 128); CHECK(again.lastError().empty()); impulse(again);
    CHECK(shownValue(again, "delay", "division") == 1 && firstEcho(again, 20000) == 12000);
    BesselProcessor old; old.setPlayHead(&slow);
    old.setStateInformation(unsynced.getData(), static_cast<int>(unsynced.getSize()));
    old.prepareToPlay(48000, 128); CHECK(old.lastError().empty()); impulse(old);
    CHECK(shownValue(old, "delay", "mode") == 0 && firstEcho(old, 2000) == 480);
    old.releaseResources(); again.releaseResources(); p.releaseResources();
}

// Scenes hold their own value of every module parameter. Levels are read off
// a delay with 2 ms time and no feedback: the echo at frame 96 equals "mix".
namespace {
bool scene(BesselProcessor &p, std::uint32_t index) {
    const auto shown = p.readEditorState();
    if (!shown.editToken || !p.requestEditorScene(index, *shown.editToken)) return false;
    waitEffects(p); settle(p); settle(p);
    return true;
}
float echo(BesselProcessor &p) { return impulse(p)[96]; }
}
BESSEL_TEST(editor_scenes_keep_their_own_switches_and_knobs, "editor_effects") {
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    CHECK(insert(p, "delay.digital", "g")); impulse(p);
    setDelay(p, 2, 0, .25f); impulse(p, 40); // Let the time change finish its crossfade.
    CHECK_NEAR(echo(p), .25f, 1e-5);
    CHECK(!p.readEditorState().scenesEnabled && p.readEditorState().scene == 0);
    CHECK(scene(p, 0));                                   // Nothing to turn on yet.
    CHECK(!p.readEditorState().scenesEnabled);
    CHECK(!p.requestEditorScene(4, *p.readEditorState().editToken));
    // Turning Scenes on copies the current sound into each of them.
    CHECK(scene(p, 1));
    auto shown = p.readEditorState();
    CHECK(shown.scenesEnabled && shown.scene == 1 && shown.supportedGain);
    CHECK_NEAR(echo(p), .25f, 1e-5);
    // An edit belongs to the Scene it is made in: a knob and a switch.
    CHECK(p.requestEditorParameter("delay", "mix", 75));
    CHECK_NEAR(echo(p), .75f, 1e-5);
    CHECK(scene(p, 0));
    CHECK(p.readEditorState().scene == 0);
    CHECK_NEAR(echo(p), .25f, 1e-5);
    CHECK_NEAR(shownValue(p, "delay", "mix"), 25, 1e-6);
    CHECK(p.requestEditorParameter("delay", "bypass", 1));
    CHECK_NEAR(echo(p), 0, 1e-5);
    CHECK(scene(p, 1));
    CHECK_NEAR(echo(p), .75f, 1e-5);
    CHECK(shownValue(p, "delay", "bypass") == 0 && shownValue(p, "delay", "mix") == 75);
    CHECK(scene(p, 2));                                   // Untouched copy of the start.
    CHECK_NEAR(echo(p), .25f, 1e-5);
    // Selecting a Scene does not rebuild the rig.
    const auto generation = p.readAppliedState()->applied.generation;
    CHECK(scene(p, 1) && scene(p, 3) && scene(p, 1));
    CHECK(p.readAppliedState()->applied.generation == generation);
    // A module added in one Scene exists, with its start values, in all;
    // the Scene in force and every Scene's values survive the edit.
    CHECK(insert(p, "utility.gain", "delay")); settle(p);
    shown = p.readEditorState();
    CHECK(shown.scene == 1 && shown.nodes.size() == 3);
    const auto added = shown.nodes[2].instanceId;
    CHECK(p.requestEditorParameter(added, "gain", 2));
    CHECK_NEAR(echo(p), 1.5f, 1e-4);
    CHECK(scene(p, 2));
    CHECK_NEAR(echo(p), .25f, 1e-5);                      // Gain 1 here.
    CHECK(scene(p, 0));
    CHECK_NEAR(echo(p), 0, 1e-5);                         // Still bypassed here.
    CHECK(scene(p, 1));
    CHECK_NEAR(echo(p), 1.5f, 1e-4);
    // Automation outranks Scenes for its parameter and can be released.
    CHECK(p.requestEditorAutomation("delay", "mix", true)); settle(p);
    CHECK(shownSlot(p, "delay", "mix") == 1);
    p.getParameters()[1]->setValue(.5f);
    CHECK_NEAR(echo(p), 1, 1e-4);
    CHECK(scene(p, 2));
    CHECK_NEAR(echo(p), .5f, 1e-4);                       // Host value, this Scene's gain.
    CHECK(scene(p, 1));
    CHECK(p.requestEditorAutomation("delay", "mix", false)); settle(p);
    CHECK_NEAR(echo(p), 1, 1e-4);                         // Released: keeps .5 in this Scene.
    CHECK(scene(p, 2));
    CHECK_NEAR(echo(p), .25f, 1e-5);
    CHECK(scene(p, 1));
    // Removing the module and undoing brings back its per-Scene values.
    auto token = p.readEditorState().editToken;
    CHECK(p.requestEditorGraphEdit({Kind::remove, added, {}, -1, {}, {}}, *token)); waitEffects(p); settle(p);
    CHECK_NEAR(echo(p), .5f, 1e-4);
    CHECK(p.readEditorState().scene == 1 && p.readEditorState().canUndo);
    CHECK(p.requestEditorUndo(false, *p.readEditorState().editToken)); waitEffects(p); settle(p);
    CHECK(p.readEditorState().scene == 1);
    CHECK_NEAR(echo(p), 1, 1e-4);
    // Undoing past the point where Scenes were turned on keeps the Scenes.
    while (p.readEditorState().canUndo) {
        CHECK(p.requestEditorUndo(false, *p.readEditorState().editToken)); waitEffects(p); settle(p);
        CHECK(p.lastError().empty() && p.readEditorState().scenesEnabled && p.readEditorState().supportedGain);
    }
    while (p.readEditorState().canRedo) {
        CHECK(p.requestEditorUndo(true, *p.readEditorState().editToken)); waitEffects(p); settle(p);
    }
    // Everything redone includes the removal; step back once to the full rig.
    CHECK(p.readEditorState().nodes.size() == 2 && p.readEditorState().scene == 1);
    CHECK_NEAR(echo(p), .5f, 1e-4);
    CHECK(p.requestEditorUndo(false, *p.readEditorState().editToken)); waitEffects(p); settle(p);
    CHECK(p.readEditorState().nodes.size() == 3 && p.readEditorState().scene == 1);
    CHECK_NEAR(echo(p), 1, 1e-4);
    // The project reopens in the same Scene with every Scene intact, with or
    // without audio first; unprepared, Scenes still select and edit.
    juce::MemoryBlock project; p.getStateInformation(project);
    BesselProcessor cold;
    cold.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
    CHECK(cold.lastError().empty());
    shown = cold.readEditorState();
    CHECK(shown.scenesEnabled && shown.scene == 1 && shownValue(cold, "delay", "mix") == 50);
    CHECK(cold.requestEditorScene(0, *shown.editToken));
    CHECK(cold.readEditorState().scene == 0 && shownValue(cold, "delay", "bypass") == 1);
    CHECK(cold.requestEditorParameter("delay", "bypass", 0));
    CHECK(cold.requestEditorScene(2, *cold.readEditorState().editToken));
    CHECK(shownValue(cold, "delay", "mix") == 25 && shownValue(cold, "delay", "bypass") == 0);
    CHECK(cold.requestEditorParameter("delay", "mix", 12.5));
    cold.prepareToPlay(48000, 128); CHECK(cold.lastError().empty());
    CHECK(cold.readEditorState().scene == 2);
    CHECK_NEAR(echo(cold), .125f, 1e-5);
    CHECK(scene(cold, 0));
    CHECK_NEAR(echo(cold), .25f, 1e-5);                   // Bypass taken off above; mix as first set.
    CHECK(scene(cold, 1));
    CHECK_NEAR(echo(cold), 1, 1e-4);
    BesselProcessor warm;
    warm.prepareToPlay(48000, 128);
    warm.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
    CHECK(warm.lastError().empty());
    CHECK_NEAR(echo(warm), 1, 1e-4);
    CHECK(warm.readEditorState().scene == 1);
    CHECK(scene(warm, 0));
    CHECK_NEAR(echo(warm), 0, 1e-5);
    // A bank preset carries the Scenes and opens in the one it was saved in,
    // prepared or not.
    EffectsBank bank;
    CHECK(scene(p, 2));
    CHECK(p.requestEditorBank((bank.root / "library").string())); waitEffects(p);
    CHECK(p.requestEditorSavePreset(7, "Scenes", {}, false)); waitEffects(p);
    CHECK(p.lastError().empty());
    const auto saved = PresetBank(bank.root / "library").readSlot(7); CHECK(saved);
    for (const bool prepared : {true, false}) {
        BesselProcessor recalled;
        if (prepared) recalled.prepareToPlay(48000, 128);
        CHECK(recalled.requestEditorBank((bank.root / "library").string())); waitEffects(recalled);
        CHECK(recalled.requestEditorLoadPreset(7, saved.value->token)); waitEffects(recalled);
        if (!prepared) recalled.prepareToPlay(48000, 128);
        CHECK(recalled.lastError().empty());
        settle(recalled); settle(recalled);
        CHECK(recalled.readEditorState().scenesEnabled && recalled.readEditorState().scene == 2);
        CHECK_NEAR(echo(recalled), .25f, 1e-5);
        CHECK(scene(recalled, 1));
        CHECK_NEAR(echo(recalled), 1, 1e-4);
        recalled.releaseResources();
    }
    warm.releaseResources(); cold.releaseResources(); p.releaseResources();
}

// The Scene buttons: the one in force is lit, a click selects, and the
// inspector knobs follow the Scene.
BESSEL_TEST(editor_scene_buttons_select_and_knobs_follow, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    BesselEditor editor(p);
    CHECK(insert(p, "delay.digital", "g")); impulse(p);
    const auto find = [&](const juce::String &id) -> juce::Component * {
        for (auto *child : editor.getChildren()) if (child->getComponentID() == id) return child;
        return nullptr;
    };
    const auto button = [&](int n) { return dynamic_cast<juce::Button *>(find("scene" + juce::String(n))); };
    const auto lit = [&] {
        int which = 0, count = 0;
        for (int n = 1; n <= 4; ++n) if (button(n)->getToggleState()) { which = n; ++count; }
        return count == 1 ? which : -count;
    };
    const auto step = [&] { waitEffects(p); settle(p); settle(p); editor.refreshFromProcessor(); };
    editor.refreshFromProcessor();
    for (int n = 1; n <= 4; ++n) CHECK(button(n) && button(n)->isVisible() && button(n)->isEnabled());
    CHECK(find("scene5") == nullptr && lit() == 1);
    dynamic_cast<juce::Button *>(find("module:delay"))->onClick(); editor.refreshFromProcessor();
    auto *mix = dynamic_cast<juce::Slider *>(find("param:mix"));
    CHECK(mix && mix->getValue() == 20);
    button(3)->onClick(); step();
    CHECK(lit() == 3 && p.readEditorState().scenesEnabled);
    mix = dynamic_cast<juce::Slider *>(find("param:mix"));
    mix->setValue(80, juce::sendNotificationSync); step();
    button(1)->onClick(); step();
    CHECK(lit() == 1);
    CHECK_NEAR(dynamic_cast<juce::Slider *>(find("param:mix"))->getValue(), 20, 1e-6);
    button(3)->onClick(); step();
    CHECK(lit() == 3);
    CHECK_NEAR(dynamic_cast<juce::Slider *>(find("param:mix"))->getValue(), 80, 1e-6);
    CHECK(find("module:delay") && find("module:delay")->isVisible());
    p.releaseResources();
}

// Levels live in the IN and OUT markers, in decibels: 0 dB is unity, the
// bottom is silence, and neither takes a grid cell. Expected samples are
// input x 10^(dB/20): a 1.0 impulse at -6.0206 dB in and +6.0206 dB out.
BESSEL_TEST(editor_levels_sit_in_the_markers_in_decibels, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    BesselEditor editor(p);
    const auto find = [&](const juce::String &id) -> juce::Component * {
        for (auto *child : editor.getChildren()) if (child->getComponentID() == id) return child;
        return nullptr;
    };
    const auto step = [&] { waitEffects(p); settle(p); settle(p); editor.refreshFromProcessor(); };
    const auto halfDb = 20 * std::log10(.5), doubleDb = 20 * std::log10(2.0);
    step();
    // IN is the input level: selected at first, a knob in dB at 0 dB.
    auto *in = dynamic_cast<juce::Button *>(find("moduleGain"));
    auto *knob = dynamic_cast<juce::Slider *>(find("gain"));
    CHECK(in && in->isVisible() && in->getButtonText() == "IN1" && in->getToggleState());
    CHECK(knob && knob->isVisible() && knob->getMinimum() == -60 && knob->getMaximum() == 24);
    CHECK_NEAR(knob->getValue(), 0, 1e-6);
    CHECK(knob->getTextFromValue(0) == "0.0 dB" && knob->getTextFromValue(-60) == "-inf dB");
    CHECK(in->getBounds().getCentreX() < editor.getWidth() / 10); // At the left marker, on no cell.
    CHECK(shownNode(p.readEditorState(), "g").slot == -1);
    // Every knob position is a non-negative gain; the bottom is silence.
    knob->setValue(halfDb, juce::sendNotificationSync); step();
    CHECK_NEAR(impulse(p)[0], .5f, 1e-5);
    CHECK_NEAR(p.getParameters()[0]->getValue(), (.5f + 16) / 32, 1e-6);
    knob->setValue(-60, juce::sendNotificationSync); step();
    CHECK_NEAR(impulse(p)[0], 0, 1e-7);
    knob->setValue(halfDb, juce::sendNotificationSync); step();
    // OUT: clicking the marker adds the output level, without an undo step.
    CHECK(find("module:level") == nullptr || !find("module:level")->isVisible());
    const juce::Point<float> out(954 * editor.getWidth() / 1000.f, BesselEditor::gridTop * editor.getHeight() / 760.f);
    const auto now = juce::Time::getCurrentTime();
    editor.mouseUp(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), out, juce::ModifierKeys::leftButtonModifier,
                                    0, 0, 0, 0, 0, &editor, &editor, now, out, now, 1, false));
    step(); editor.refreshFromProcessor();
    auto shown = p.readEditorState();
    CHECK(shown.nodes.size() == 2 && shown.nodes[1].instanceId == "level" && shown.nodes[1].slot == -1);
    CHECK(!shown.canUndo);
    auto *outButton = dynamic_cast<juce::Button *>(find("module:level"));
    CHECK(outButton && outButton->isVisible() && outButton->getButtonText() == "OUT1" && outButton->getToggleState());
    CHECK(outButton->getBounds().getCentreX() > editor.getWidth() * 9 / 10);
    CHECK(dynamic_cast<juce::Label *>(find("moduleInspectorTitle"))->getText() == "Output Level");
    CHECK_NEAR(impulse(p)[0], .5f, 1e-5);            // Added at unity: nothing audible.
    knob = dynamic_cast<juce::Slider *>(find("gain"));
    CHECK(knob->isVisible()); CHECK_NEAR(knob->getValue(), 0, 1e-6);
    CHECK(find("param:gain") == nullptr || !find("param:gain")->isVisible()); // One level knob, no generic ones.
    knob->setValue(doubleDb, juce::sendNotificationSync); step();
    CHECK_NEAR(impulse(p)[0], 1, 1e-5);              // -6 dB in, +6 dB out.
    CHECK_NEAR(shownValue(p, "level", "gain"), 2, 1e-5);
    CHECK_NEAR(p.getParameters()[0]->getValue(), (.5f + 16) / 32, 1e-6); // The input level is untouched.
    // Back on IN the knob shows the input level again.
    in->onClick(); editor.refreshFromProcessor();
    CHECK_NEAR(dynamic_cast<juce::Slider *>(find("gain"))->getValue(), halfDb, 1e-4);
    // Modules go between the two: the grid holds only them, and nothing is
    // placed behind the output level or ahead of the input level.
    CHECK(editor.requestAddModule(0, "delay.digital")); step();
    CHECK(editor.requestAddModule(7, "eq.parametric")); step(); // On the wire delay -> output level.
    std::vector<std::string> order;
    for (const auto &node : p.readEditorState().nodes) order.push_back(node.instanceId);
    CHECK(order == std::vector<std::string>({"g", "delay", "peq", "level"}));
    const auto token = *p.readEditorState().editToken;
    for (const auto *id : {"g", "level"}) {
        CHECK(!p.requestEditorGraphEdit({Kind::remove, id, {}, -1, {}, {}}, token));
        CHECK(!p.requestEditorGraphEdit({Kind::swap, id, "delay", -1, {}, {}}, token));
        CHECK(!p.requestEditorGraphEdit({Kind::place, id, {}, 9, {}, {}}, token));
        CHECK(!p.requestEditorGraphEdit({Kind::branch, id, {}, -1, {}, {}}, token));
    }
    CHECK(!p.requestEditorGraphEdit({Kind::insert, "level", {}, -1, "utility.gain", {}, {}}, token));
    // Undoing back past the point where it was added keeps the output level
    // and its setting: the volume never jumps.
    while (p.readEditorState().canUndo) {
        CHECK(p.requestEditorUndo(false, *p.readEditorState().editToken)); step();
    }
    order.clear();
    for (const auto &node : p.readEditorState().nodes) order.push_back(node.instanceId);
    CHECK(order == std::vector<std::string>({"g", "level"}));
    CHECK_NEAR(impulse(p)[0], 1, 1e-5);
    // The output level belongs to Scenes; the input level (Host Slot 001) does not.
    CHECK(p.requestEditorScene(1, *p.readEditorState().editToken)); step();
    CHECK(p.requestEditorParameter("level", "gain", 1)); step();
    CHECK_NEAR(impulse(p)[0], .5f, 1e-5);
    CHECK(p.requestEditorScene(0, *p.readEditorState().editToken)); step();
    CHECK_NEAR(impulse(p)[0], 1, 1e-5);
    // Saved and reopened, prepared or not.
    juce::MemoryBlock project; p.getStateInformation(project);
    BesselProcessor again;
    again.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
    CHECK(again.lastError().empty() && again.readEditorState().supportedGain);
    CHECK_NEAR(shownValue(again, "level", "gain"), 2, 1e-5);
    again.prepareToPlay(48000, 128); CHECK(again.lastError().empty());
    CHECK_NEAR(impulse(again)[0], 1, 1e-5);
    again.releaseResources(); p.releaseResources();
}

// A document from before the levels moved into the markers may hold the
// input level in the middle of the chain. It still opens and sounds the
// same; the next edit puts the level first.
BESSEL_TEST(editor_older_rig_with_gain_mid_chain_opens_and_is_tidied_by_the_next_edit, "editor_effects") {
    BesselProcessor p;
    CHECK(insert(p, "delay.digital", "g"));
    juce::MemoryBlock bytes; p.getStateInformation(bytes);
    auto state = decodeHostState({static_cast<const char *>(bytes.getData()), bytes.getSize()});
    CHECK(state);
    auto &rig = std::get<RigPreset>(state.value->core);
    rig.graph.connections = {{"in", "out", "delay", "in"}, {"delay", "out", "g", "in"}, {"g", "out", "out", "in"}};
    for (auto &node : rig.graph.nodes) {          // As the older build stored it: on grid cells.
        if (node.instanceId == "delay") node.layoutSlot = 1;
        if (node.instanceId == "g") node.layoutSlot = 3;
    }
    const auto older = encodeHostState(*state.value); CHECK(older);
    BesselProcessor old;
    old.setStateInformation(older.value->data(), static_cast<int>(older.value->size()));
    CHECK(old.lastError().empty());
    auto shown = old.readEditorState();
    CHECK(shown.supportedGain && shown.nodes.size() == 2);
    CHECK(shown.nodes[0].instanceId == "delay" && shown.nodes[1].instanceId == "g");
    CHECK(shownNode(shown, "g").slot == -1 && shownNode(shown, "delay").slot == 1);
    CHECK(insert(old, "eq.parametric", "delay", 5));
    shown = old.readEditorState();
    std::vector<std::string> order;
    for (const auto &node : shown.nodes) order.push_back(node.instanceId);
    CHECK(order == std::vector<std::string>({"g", "delay", "peq"}));
    old.prepareToPlay(48000, 128); CHECK(old.lastError().empty());
    CHECK_NEAR(impulse(old)[0], 1, 1e-5);
    old.releaseResources();
}

// Drive is one entry in the add menu; which drive it is, is chosen in the model browser (the
// four original drives and the 87 catalogue ones) and replaces the module in its cell.
BESSEL_TEST(editor_drive_model_is_chosen_in_the_inspector, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    BesselEditor editor(p);
    const auto find = [&](const juce::String &id) -> juce::Component * {
        for (auto *child : editor.getChildren()) if (child->getComponentID() == id) return child;
        return nullptr;
    };
    const auto step = [&] { waitEffects(p); settle(p); settle(p); editor.refreshFromProcessor(); };
    auto *model = dynamic_cast<juce::Button *>(find("moduleModelBrowse"));
    auto *browser = dynamic_cast<ModelBrowser *>(find("modelBrowser"));
    CHECK(model && browser && !model->isVisible()); // The input level has no models.
    CHECK(editor.requestAddModule(3, "drive.overdrive")); step();
    CHECK(editor.requestAddModule(5, "delay.digital")); step();
    dynamic_cast<juce::Button *>(find("module:delay"))->onClick(); editor.refreshFromProcessor();
    CHECK(model->isVisible() && model->getButtonText() == "15 Digital Delay  ..." && !find("moduleModel")); // A delay has models too.
    dynamic_cast<juce::Button *>(find("module:drive"))->onClick(); editor.refreshFromProcessor();
    CHECK(model->isVisible() && model->isEnabled() && model->getButtonText() == "21 Overdrive  ...");
    model->onClick();
    CHECK(browser->isVisible() && browser->catalogue() && browser->catalogue()->heading == "Drive model");
    std::size_t drives = 0;
    for (const auto &type : BesselProcessor::editorModuleTypes()) drives += type.category == "Drive" ? 1 : 0;
    CHECK(browser->shown().size() == drives && drives == 24 && browser->pages() == 1 && browser->ranges() == 0); // 20 + the 4 originals: one page.
    // Filters: the groups (Boost...Special) and the families.
    browser->setGroup(4); // Fuzz.
    CHECK(!browser->shown().empty());
    for (const auto *m : browser->shown()) CHECK(m->group == 4);
    browser->setGroup(-1);
    browser->setQuery("dz-1");
    CHECK(browser->shown().size() == 1 && browser->shown()[0]->typeId == "drive.m015");
    browser->setQuery("");
    // Choosing another model replaces the module in place and keeps it selected; the browser
    // follows it, a right click closes it.
    for (const char *choice : {"drive.m074", "drive.fuzz", "drive.m006", "drive.m048"}) {
        const auto &shown = browser->shown();
        const auto at = static_cast<std::size_t>(std::find_if(shown.begin(), shown.end(), [&](const auto *m) { return m->typeId == choice; }) - shown.begin());
        CHECK(at < shown.size());
        browser->choose(at, std::string(choice) == "drive.m048"); step();
        const auto state = p.readEditorState();
        CHECK(p.lastError().empty() && state.nodes.size() == 3);
        std::string type, id;
        for (const auto &node : state.nodes) if (node.slot == 3) { type = node.typeId; id = node.instanceId; }
        CHECK(type == choice);
        CHECK(state.nodes[1].instanceId == id && state.nodes[2].instanceId == "delay"); // Same place in the chain.
        auto *button = dynamic_cast<juce::Button *>(find("module:" + juce::String(id)));
        CHECK(button && button->isVisible() && button->getToggleState() && model->isVisible());
        CHECK(model->getButtonText().startsWith(juce::String(std::string(bessel::findDriveModel(choice)->title))));
    }
    CHECK(!browser->isVisible());
    // A head opens the amp catalogue in the same browser, its filters its own.
    CHECK(editor.requestAddModule(7, "head.clean")); step();
    dynamic_cast<juce::Button *>(find("module:head"))->onClick(); editor.refreshFromProcessor();
    model->onClick();
    CHECK(browser->catalogue()->heading == "Amp model" && browser->shown().size() == 3 + bessel::headModels().size());
    dynamic_cast<juce::Button *>(find("module:delay"))->onClick(); editor.refreshFromProcessor();
    CHECK(!browser->isVisible());
    p.releaseResources();
}

// The amp heads are a model family too, but too many for a list box: the head's card has a
// button that opens the amp browser (every head, the NAM Amp not among them, in name order, a
// page at a time, with filters and a fuzzy search). A choice replaces the head in place and the
// browser stays open; selecting another module closes it.
BESSEL_TEST(editor_head_model_is_chosen_in_the_amp_browser, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    BesselEditor editor(p);
    const auto find = [&](const juce::String &id) -> juce::Component * {
        for (auto *child : editor.getChildren()) if (child->getComponentID() == id) return child;
        return nullptr;
    };
    const auto step = [&] { waitEffects(p); settle(p); settle(p); editor.refreshFromProcessor(); };
    const auto headAt3 = [&] {
        for (const auto &node : p.readEditorState().nodes) if (node.slot == 3) return node.typeId;
        return std::string{};
    };
    CHECK(!find("moduleModel")); // No list box: the model browser.
    auto *button = dynamic_cast<juce::TextButton *>(find("moduleModelBrowse"));
    auto *browser = dynamic_cast<ModelBrowser *>(find("modelBrowser"));
    CHECK(button && browser && !browser->isVisible());
    CHECK(editor.requestAddModule(3, "head.clean")); step();
    CHECK(editor.requestAddModule(5, "delay.digital")); step();
    dynamic_cast<juce::Button *>(find("module:head"))->onClick(); editor.refreshFromProcessor();
    CHECK(button->isVisible() && button->getButtonText() == "58 Clean Head  ...");
    // All fifteen of a head's knobs on one page of two rows, no tabs.
    CHECK(!find("knobTab0")->isVisible());
    for (const auto *id : {"param:input", "param:gain", "param:speaker", "param:level"}) CHECK(find(id) && find(id)->isVisible());
    CHECK(find("param:level")->getY() > find("param:input")->getY());
    button->onClick();
    CHECK(browser->isVisible());
    const auto &all = browser->shown();
    CHECK(all.size() == 3 + bessel::headModels().size() && all.size() == 60 && browser->pages() == 1); // 57 + 3: one page.
    // It opens on the page that holds the current head.
    const auto at = std::find_if(all.begin(), all.end(), [](const auto *m) { return m->typeId == "head.clean"; }) - all.begin();
    CHECK(browser->page() == static_cast<int>(at) / ModelBrowser::perPage);
    const auto name = [](const auto *m) { return juce::String(std::string(bessel::modelName(m->title))); };
    for (std::size_t i = 1; i < all.size(); ++i) CHECK(name(all[i - 1]).compareNatural(name(all[i]), false) <= 0); // By name, not number.
    for (const auto *m : all) CHECK(juce::String(std::string(m->title)).startsWith(juce::String(m->number).paddedLeft('0', 2) + " "));
    std::set<int> numbers; // 01-60, no gaps.
    for (const auto *m : all) numbers.insert(m->number);
    CHECK(numbers.size() == 60 && *numbers.begin() == 1 && *numbers.rbegin() == 60);
    for (const auto *m : all) CHECK(m->typeId.rfind("head.", 0) == 0);
    // One page: turning stays on it.
    browser->setPage(5); CHECK(browser->page() == 0);
    browser->turn(1); CHECK(browser->page() == 0);
    browser->turn(-1); CHECK(browser->page() == 0 && browser->position() == 0.0f);
    // Wheel up and a leftward swipe go on, whichever way the system scrolls; down and right go back.
    CHECK(ModelBrowser::pagewards({0, .1f, false, false, false}) > 0 && ModelBrowser::pagewards({0, -.1f, true, false, false}) > 0);
    CHECK(ModelBrowser::pagewards({0, -.1f, false, false, false}) < 0 && ModelBrowser::pagewards({0, .1f, true, false, false}) < 0);
    CHECK(ModelBrowser::pagewards({-.1f, .01f, true, true, false}) > 0 && ModelBrowser::pagewards({.1f, 0, true, true, false}) < 0);
    CHECK(ModelBrowser::pagewards({.1f, .01f, false, true, false}) > 0);
    CHECK(!browser->findChildWithID("ampPagePrev") && !browser->findChildWithID("ampPageNext"));
    // No number ranges for a catalogue on one page; numbers typed in the search: in number order
    // (a model's number is its title's, not its type ID's).
    CHECK(browser->ranges() == 0 && !browser->findChildWithID("modelRange0") && !browser->findChildWithID("modelRange1"));
    browser->setQuery("10-15");
    CHECK(browser->shown().size() == 6 && browser->shown()[0]->number == 10 && browser->shown()[5]->typeId == "head.m100");
    browser->setQuery("23");
    CHECK(!browser->shown().empty() && browser->shown()[0]->typeId == "head.m093");
    browser->setQuery("0-3");
    CHECK(browser->shown().size() == 3 && browser->shown()[2]->typeId == "head.m124");
    browser->setQuery("58-");
    CHECK(browser->shown().size() == 3 && browser->shown().back()->typeId == "head.high_gain");
    // Model numbers in names are found too, and the title as shown.
    browser->setQuery("5152");
    CHECK(!browser->shown().empty() && bessel::modelName(browser->shown()[0]->title).find("5152") != std::string_view::npos);
    browser->setQuery("23 Orenj Rkrvb 51");
    CHECK(!browser->shown().empty() && browser->shown()[0]->typeId == "head.m093");
    browser->setQuery("58 clean");
    CHECK(!browser->shown().empty() && browser->shown()[0]->typeId == "head.clean");
    browser->setQuery("");
    // Filters and search.
    browser->setGroup(4);
    CHECK(!browser->shown().empty() && browser->page() == 0);
    for (const auto *m : browser->shown()) CHECK(m->group == 4);
    browser->setGroup(4); browser->setStyle(6); // High-gain modern ones.
    CHECK(!browser->shown().empty());
    for (const auto *m : browser->shown()) CHECK(m->style == 6 && m->group == 4);
    browser->setGroup(-1); browser->setStyle(-1);
    browser->setQuery("bsmn");
    CHECK(!browser->shown().empty() && bessel::modelName(browser->shown()[0]->title).starts_with("Bsmn"));
    browser->setQuery("zzqq");
    CHECK(browser->shown().empty());
    // Choosing the best match replaces the head.
    browser->setQuery("jcn 901");
    CHECK(!browser->shown().empty() && browser->shown()[0]->typeId == "head.m335");
    const std::string chosen(browser->shown()[0]->typeId);
    CHECK(browser->findChildWithID("modelPage") && browser->findChildWithID("modelPage")->isVisible());
    browser->choose(0, false); step(); // A click.
    CHECK(p.lastError().empty() && headAt3() == chosen && browser->isVisible());
    CHECK(button->getButtonText().startsWith(juce::String(std::string(bessel::findHeadModel(chosen)->title))));
    // The replaced head's new grid button (and any cable handle) stays under the open browser:
    // after the replacement the browser is still the frontmost visible child.
    // A module added meanwhile (a new grid button, as a replacement under a new instance name gets).
    CHECK(editor.requestAddModule(7, "reverb.room")); step();
    CHECK(find("module:reverb") && browser->isVisible());
    editor.setSize(1000, 760);
    editor.refreshFromProcessor();
    int front = -1;
    for (int i = editor.getNumChildComponents(); --i >= 0;)
        if (editor.getChildComponent(i)->isVisible() && !editor.getChildComponent(i)->isAlwaysOnTop()) { front = i; break; } // Not the resize corner.
    CHECK(front == editor.getIndexOfChildComponent(browser));
    std::string headId;
    for (const auto &node : p.readEditorState().nodes) if (node.slot == 3) headId = node.instanceId;
    auto *head = find("module:" + juce::String(headId));
    CHECK(head && editor.getIndexOfChildComponent(head) < editor.getIndexOfChildComponent(browser));
    // At the smallest window the filters keep usable widths.
    editor.setSize(600, 600);
    auto *styleList = browser->findChildWithID("modelStyle");
    CHECK(styleList && styleList->getWidth() >= 120 && browser->findChildWithID("modelGroup5")->getRight() <= styleList->getX());
    editor.setSize(1000, 760);
    // A right click chooses and closes.
    browser->setQuery("");
    const std::string closing(browser->shown()[1]->typeId);
    browser->choose(1, true); step();
    CHECK(!browser->isVisible() && headAt3() == closing);
    button->onClick(); CHECK(browser->isVisible());
    // Another module selected: the browser closes.
    dynamic_cast<juce::Button *>(find("module:delay"))->onClick(); editor.refreshFromProcessor();
    CHECK(!browser->isVisible() && button->getButtonText().startsWith("15 ")); // The delay's own models.
    p.releaseResources();
}

// Every model catalogue (amps, drives, the effect families): a group button or style for each group
// or style that has models and none for an empty one (the 12-01 selection emptied some, such as
// the reverbs' Sfx), so no filter opens an empty page; each fits on one page without number ranges.
BESSEL_TEST(editor_model_browser_offers_no_empty_filters, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    ModelBrowser browser([](const std::string &) {});
    browser.setSize(1000, 760);
    std::set<const ModelCatalogue *> seen;
    for (const auto &type : BesselProcessor::editorModuleTypes()) {
        const auto *c = modelCatalogueFor(type.typeId);
        if (!c || !seen.insert(c).second) continue;
        browser.open(*c, std::string(c->entries.front().typeId), true);
        CHECK(browser.shown().size() == c->entries.size() && browser.pages() == 1 && browser.ranges() == 0);
        CHECK(browser.findChildWithID("modelGroup0") != nullptr); // All.
        for (std::size_t g = 0; g < c->groups.size(); ++g) {
            const bool used = std::any_of(c->entries.begin(), c->entries.end(), [&](const ModelEntry &e) { return e.group == static_cast<int>(g); });
            CHECK((browser.findChildWithID("modelGroup" + juce::String(static_cast<int>(g) + 1)) != nullptr) == used);
            if (!used) continue;
            browser.setGroup(static_cast<int>(g));
            CHECK(!browser.shown().empty());
        }
        browser.setGroup(-1);
        auto *styles = dynamic_cast<juce::ComboBox *>(browser.findChildWithID("modelStyle"));
        CHECK(styles);
        std::size_t usedStyles = 0;
        for (std::size_t st = 0; st < c->styles.size(); ++st)
            usedStyles += std::any_of(c->entries.begin(), c->entries.end(), [&](const ModelEntry &e) { return e.style == static_cast<int>(st); }) ? 1 : 0;
        CHECK(c->styles.empty() || styles->getNumItems() == static_cast<int>(usedStyles) + 1); // With "All styles".
        for (int item = 1; item < styles->getNumItems(); ++item) {
            browser.setStyle(styles->getItemId(item) - 2);
            CHECK(!browser.shown().empty());
        }
        browser.setStyle(-1);
    }
    CHECK(seen.size() >= 14); // Amp, Drive, Reverb, Delay, Chorus, Flanger, Phaser and the preset families.
}

// Fuzzy name search: every word must match, whole, across spaces or with its letters in order;
// a match at the start of the name ranks first.
BESSEL_TEST(editor_amp_browser_search_matches_loosely, "editor_effects") {
    CHECK(ModelBrowser::match("brit 100", "Britannic 100 Treble") > 0);
    CHECK(ModelBrowser::match("trrnt", "Torrent 100 Red") > 0);
    CHECK(ModelBrowser::match("leadrhythm", "Indigo Lead/Rhythm") > 0);
    CHECK(ModelBrowser::match("xyz", "Ember") == 0 && ModelBrowser::match("ember bass", "Ember") == 0);
    CHECK(ModelBrowser::match("", "Ember") > 0);
    CHECK(ModelBrowser::match("ember", "Ember Plus") > ModelBrowser::match("ember", "Studio Ember"));
    CHECK(ModelBrowser::match("red", "Torrent 100 Red") > ModelBrowser::match("red", "Shredder"));
    CHECK(ModelBrowser::match("red", "Quadrant S Lead Orange") == 0);     // Short words: whole only.
    CHECK(ModelBrowser::match("trnt", "Quadrant S Lead Orange Tint") == 0); // Letters too far apart.
}

// Every control a user can see must be the thing under the pointer at its own
// centre: a control that answers to the API but lies under another component
// cannot be clicked (the model selector was covered by the title label).
namespace {
// Controls among the children of root (the editor itself by default).
void expectControlsReachable(BesselEditor &editor, const char *scene, juce::Component *root = nullptr,
                             int atLeast = 10) {
    if (!root) root = &editor;
    int checked = 0;
    for (auto *child : root->getChildren()) {
        const bool control = dynamic_cast<juce::Button *>(child) || dynamic_cast<juce::Slider *>(child) ||
                             dynamic_cast<juce::ComboBox *>(child);
        if (!control || !child->isVisible() || !child->isEnabled() || child->getBounds().isEmpty()) continue;
        const auto *hit = editor.getComponentAt(editor.getLocalPoint(root, child->getBounds().getCentre()));
        const bool reached = hit && (hit == child || child->isParentOf(hit));
        if (!reached)
            throw std::runtime_error(std::string(scene) + " at width " + std::to_string(editor.getWidth()) +
                ": '" + child->getComponentID().toStdString() + "' is covered by '" +
                (hit ? hit->getComponentID().toStdString() : std::string("nothing")) + "'");
        ++checked;
    }
    CHECK(checked >= atLeast);
}
}
BESSEL_TEST(editor_every_visible_control_is_reachable_by_the_pointer, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    IrFile ir;
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    BesselEditor editor(p);
    const auto find = [&](const juce::String &id) -> juce::Component * {
        for (auto *child : editor.getChildren()) if (child->getComponentID() == id) return child;
        throw std::runtime_error("no component " + id.toStdString()); // Fail, not crash.
    };
    const auto click = [&](const juce::String &id) {
        auto *button = dynamic_cast<juce::Button *>(find(id));
        if (!button) throw std::runtime_error(id.toStdString() + " is not a button");
        button->onClick(); editor.refreshFromProcessor();
    };
    const auto step = [&] { waitEffects(p); settle(p); settle(p); editor.refreshFromProcessor(); };
    const auto both = [&](const char *scene) {
        for (const int side : {600, 1000}) { editor.setSize(side, side == 600 ? 600 : 760); editor.refreshFromProcessor(); expectControlsReachable(editor, scene); }
    };
    editor.setVisible(true); // Hit-testing ignores a hidden root; it is never put on the desktop here.
    step(); both("input level");
    CHECK(editor.requestAddModule(1, "drive.overdrive")); step();
    CHECK(editor.requestAddModule(3, "delay.digital")); step();
    CHECK(editor.requestAddModule(5, "cab", ir.path.string())); step();
    CHECK(editor.requestGraphEdit({Kind::branch, "delay", {}, -1, {}, {}})); step();
    for (const auto *id : {"module:drive", "module:delay", "moduleCab"}) {
        click(id);
        both(id);
    }
    CHECK(!find("moduleModelBrowse")->isVisible()); // Cab selected last.
    click("module:drive");
    CHECK(find("moduleModelBrowse")->isVisible() && find("moduleModelBrowse")->isEnabled());
    CHECK(p.requestEditorOutputLevel(*p.readEditorState().editToken)); step();
    click("module:level");
    both("output level");
    // With the tuner open its own controls are reachable and nothing else is.
    dynamic_cast<juce::Button *>(find("tuner"))->setToggleState(true, juce::dontSendNotification);
    click("tuner");
    CHECK(find("tunerOverlay")->isVisible());
    for (const int side : {600, 1000}) {
        editor.setSize(side, side == 600 ? 600 : 760); editor.refreshFromProcessor();
        auto *overlay = find("tunerOverlay");
        expectControlsReachable(editor, "tuner open", overlay, 4);
        for (auto *child : editor.getChildren()) {
            // The window's resize corner stays usable.
            if (child == overlay || !child->isVisible() || child->getBounds().isEmpty() ||
                dynamic_cast<juce::ResizableCornerComponent *>(child)) continue;
            const auto *hit = editor.getComponentAt(child->getBounds().getCentre());
            if (!(hit == overlay || overlay->isParentOf(hit)))
                throw std::runtime_error("tuner open: '" + child->getComponentID().toStdString() + "' at " +
                                         child->getBounds().toString().toStdString() + " is not covered");
        }
    }
    p.releaseResources();
}

// Logic asks for the plug-in state from its own threads while the window is
// open. A refresh that met the processor busy at that moment used to show the
// rig as unavailable for one frame: every control was disabled, which closes
// an open menu (the model list flashed and vanished). Short busy moments must
// leave the shown controls as they were; a long one is shown.
//
// Judged by the editor's own reads (lastFullReadMs), not by a read of the
// test's own: that one took the processor lock just before each refresh, the
// host thread waiting on it got the lock next, and the editor's read lost. In
// a slow (TSan) build the editor then went past its hold time and showed busy,
// as designed, while the test's read had been free: a "flicker" that was not.
BESSEL_TEST(editor_busy_moments_do_not_flicker_controls_off, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    BesselEditor editor(p);
    CHECK(editor.requestAddModule(1, "drive.overdrive")); waitEffects(p); settle(p); settle(p);
    editor.refreshFromProcessor();
    juce::Component *model = nullptr, *drive = nullptr;
    for (auto *child : editor.getChildren()) {
        if (child->getComponentID() == "moduleModelBrowse") model = child;
        if (child->getComponentID() == "module:drive") drive = child;
    }
    CHECK(model && drive);
    dynamic_cast<juce::Button *>(drive)->onClick();
    editor.refreshFromProcessor();
    CHECK(model->isVisible() && model->isEnabled());
    std::atomic<bool> stop{false};
    std::atomic<int> saves{0};
    std::thread host([&] {
        while (!stop.load()) {
            juce::MemoryBlock state; p.getStateInformation(state); saves.fetch_add(1);
            std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
    });
    // A busy read leaves lastFullReadMs as it was. Within the hold (500 ms;
    // 400 here for the time between the read and this check) the controls
    // must stay on; a processor busy for longer is shown as busy on purpose.
    int contended = 0, held = 0, flickers = 0;
    for (int i = 0; i < 400; ++i) {
        const auto before = editor.lastFullReadMs();
        editor.refreshFromProcessor();
        const bool busy = editor.lastFullReadMs() == before;
        const auto age = juce::Time::getMillisecondCounterHiRes() - editor.lastFullReadMs();
        const bool on = model->isEnabled() && drive->isEnabled();
        contended += busy ? 1 : 0;
        if (busy && age < 400) { ++held; flickers += on ? 0 : 1; }
        else if (!busy) flickers += on ? 0 : 1; // A free read shows the rig as it is: available.
    }
    stop = true; host.join();
    CHECK(saves.load() > 0);
    CHECK(contended > 0); // The busy moments did happen,
    CHECK(held > 0);      // and some fell within the hold.
    CHECK(flickers == 0);
    p.releaseResources();
}

// The rule behind the test above, with the clock given: deterministic, and it
// covers the long-busy branch the threaded test cannot count on reaching.
BESSEL_TEST(editor_busy_read_hold_rule, "editor_effects") {
    constexpr auto hold = BesselEditor::holdsBusyRead;
    // A free read is always shown.
    CHECK(!hold(false, false, 1000, 1000));
    CHECK(!hold(false, true, 1000, 1000));
    // Busy within 500 ms of the last free read, over a shown free state: held.
    CHECK(hold(true, false, 1000, 1000));
    CHECK(hold(true, false, 1500, 1000));
    // Busy for longer: shown as busy.
    CHECK(!hold(true, false, 1500.5, 1000));
    // Once busy is shown, later busy reads replace it (nothing fresh to keep).
    CHECK(!hold(true, true, 1100, 1000));
    // The first reading (the editor starts with a busy state) is shown, busy or not.
    CHECK(!hold(true, true, 0, 0));
    // A run of busy reads 30 times a second: held up to 500 ms, then shown.
    int heldFrames = 0;
    bool shownBusy = false;
    for (int frame = 0; frame < 30; ++frame) {
        const bool h = hold(true, shownBusy, 1000 + frame * 1000.0 / 30, 1000);
        heldFrames += h ? 1 : 0;
        if (!h) shownBusy = true;
    }
    CHECK(heldFrames == 16); // Frames 0-15: 1000 to 1500 ms.
    CHECK(shownBusy);
}

// The tuner takes every click while shown: its own controls inside its panel,
// a click anywhere else closes it. A4 can be moved; Mute silences the output
// only while the tuner is shown, Thru leaves it playing.
BESSEL_TEST(editor_tuner_closes_on_outside_click_and_mutes_or_passes, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    GlobalSetup().file().deleteFile(); // This program's own Global Setup: the defaults.
    const double rate = 48000;
    BesselProcessor p;
    p.prepareToPlay(rate, 256); CHECK(p.lastError().empty());
    juce::AudioBuffer<float> block(2, 256); juce::MidiBuffer midi;
    std::uint64_t position = 0;
    float lastPeak = 0;
    const auto play = [&](double hz, int blocks) {
        for (int b = 0; b < blocks; ++b) {
            for (int n = 0; n < 256; ++n, ++position) {
                const double t = 6.28318530717958647692 * hz * static_cast<double>(position) / rate;
                const auto sample = static_cast<float>(.1 * (std::sin(t) + .5 * std::sin(2 * t)));
                block.setSample(0, n, sample); block.setSample(1, n, sample);
            }
            p.processBlock(block, midi);
            lastPeak = block.getMagnitude(0, 256);
        }
    };
    auto editor = std::make_unique<BesselEditor>(p);
    editor->setVisible(true);
    const auto find = [&](const juce::String &id, juce::Component *root) -> juce::Component * {
        for (auto *child : root->getChildren()) if (child->getComponentID() == id) return child;
        throw std::runtime_error("no component " + id.toStdString());
    };
    auto *tuner = dynamic_cast<juce::Button *>(find("tuner", editor.get()));
    auto *overlay = find("tunerOverlay", editor.get());
    const auto press = [&](const char *id) {
        auto *button = dynamic_cast<juce::Button *>(find(id, overlay));
        if (button->isEnabled()) button->onClick(); // As a click would: a disabled button takes none.
    };
    const auto clickAt = [&](juce::Point<float> at) {
        const auto now = juce::Time::getCurrentTime();
        overlay->mouseDown(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at,
            juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, overlay, overlay, now, at, now, 1, false));
    };
    play(220, 40);
    CHECK(lastPeak > .05f); // Tuner closed: the output plays.
    CHECK(!overlay->isVisible());
    tuner->setToggleState(true, juce::dontSendNotification); tuner->onClick();
    CHECK(overlay->isVisible() && editor->getComponentAt(juce::Point<int>{40, 400}) == overlay); // Over the grid.
    // Mute is the first choice: the output fades out over one block, then stays silent.
    CHECK(p.tunerMutes());
    play(220, 1);
    play(220, 4);
    CHECK(lastPeak == 0.f);
    editor->refreshFromProcessor();
    CHECK(editor->shownTuner() && editor->shownTuner()->note == "A");
    if (editor->shownTuner()) CHECK(std::abs(editor->shownTuner()->cents) < 1.5);
    // A4 = 442 Hz: the same 220 Hz is now about 15.7 cents flat.
    press("tunerReferenceUp"); press("tunerReferenceUp");
    CHECK(p.tunerReference() == 442.0);
    editor->refreshFromProcessor();
    CHECK(editor->shownTuner().has_value());
    if (editor->shownTuner()) CHECK_NEAR(editor->shownTuner()->cents, 1200 * std::log2(440.0 / 442.0), 1.5);
    for (int i = 0; i < 40; ++i) press("tunerReferenceUp");
    CHECK(p.tunerReference() == BesselProcessor::tunerReferenceMax);
    for (int i = 0; i < 40; ++i) press("tunerReferenceDown");
    CHECK(p.tunerReference() == BesselProcessor::tunerReferenceMin);
    p.setTunerReference(440);
    // Thru: the output plays while the tuner is shown.
    press("tunerThru");
    CHECK(!p.tunerMutes());
    play(220, 1); play(220, 4);
    CHECK(lastPeak > .05f);
    press("tunerMute");
    CHECK(p.tunerMutes());
    play(220, 2);
    CHECK(lastPeak == 0.f);
    // The output meter reads what leaves the plug-in: nothing.
    CHECK(p.readMeters().outputPeak == 0.f);
    // An offline render (a bounce) is never muted.
    p.setNonRealtime(true);
    play(220, 2);
    CHECK(lastPeak > .05f);
    p.setNonRealtime(false);
    play(220, 2);
    CHECK(lastPeak == 0.f);
    // A hidden window does not keep the track silent.
    editor->setVisible(false); editor->refreshFromProcessor();
    play(220, 1); play(220, 2);
    CHECK(lastPeak > .05f);
    editor->setVisible(true); editor->refreshFromProcessor();
    play(220, 2);
    CHECK(lastPeak == 0.f);
    // A click inside the panel keeps the tuner; one outside closes it, and the
    // output plays again.
    clickAt({500.f, 300.f}); // Between the note and the scale.
    CHECK(tuner->getToggleState() && overlay->isVisible());
    clickAt({40.f, 400.f}); // Over the grid's first column.
    CHECK(!tuner->getToggleState() && !overlay->isVisible());
    play(220, 1); play(220, 2);
    CHECK(lastPeak > .05f);
    // Closing the editor while the tuner mutes never leaves the output silent.
    tuner->setToggleState(true, juce::dontSendNotification); tuner->onClick();
    play(220, 3);
    CHECK(lastPeak == 0.f);
    editor.reset();
    play(220, 1); play(220, 2);
    CHECK(lastPeak > .05f);
    p.releaseResources();
    GlobalSetup().file().deleteFile();
}

// The tuner's A4 and Mute / Thru are this user's (Global Setup): a choice made in one
// window is what the next window, in any project, starts with.
BESSEL_TEST(editor_tuner_settings_are_kept_for_every_window, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    GlobalSetup setup;
    setup.file().deleteFile();
    CHECK(setup.file().getParentDirectory() == AssetLibrary::defaultIndex().getParentDirectory()); // Not this account's.
    const auto find = [](const juce::String &id, juce::Component *root) -> juce::Component * {
        std::function<juce::Component *(juce::Component *)> walk = [&](juce::Component *c) -> juce::Component * {
            if (c->getComponentID() == id) return c;
            for (auto *child : c->getChildren()) if (auto *f = walk(child)) return f;
            return nullptr;
        };
        return walk(root);
    };
    {
        BesselProcessor p;
        BesselEditor editor(p);
        CHECK(p.tunerReference() == 440.0 && p.tunerMutes());
        auto *overlay = find("tunerOverlay", &editor);
        CHECK(overlay);
        dynamic_cast<juce::Button *>(find("tunerReferenceUp", overlay))->onClick();
        dynamic_cast<juce::Button *>(find("tunerReferenceUp", overlay))->onClick();
        dynamic_cast<juce::Button *>(find("tunerThru", overlay))->onClick();
        CHECK(setup.read().tunerReference == 442.0 && !setup.read().tunerMutes);
    }
    BesselProcessor other;
    BesselEditor editor(other);
    CHECK(other.tunerReference() == 442.0 && !other.tunerMutes());
    setup.file().deleteFile();
}

// Global Setup's file: every value read back as written, out-of-range values brought into
// range, and a file that cannot be read is never replaced (it may be repaired by hand).
BESSEL_TEST(global_setup_file_round_trips_clamps_and_keeps_a_bad_file, "editor_effects") {
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("bessel-global-setup-" + juce::String(getpid()));
    folder.deleteRecursively();
    GlobalSetup setup(folder.getChildFile("Global Setup.json"));
    CHECK(setup.read() == GlobalSettings{}); // No file: the defaults.
    GlobalSettings s;
    s.tunerReference = 436;
    s.tunerMutes = false;
    DeviceSettings d;
    d.inputName = "Interface A";
    d.outputName = "Interface B";
    d.midiInputName = "Pedal";
    d.midiOutputName = "Synth";
    d.sampleRate = 96000;
    d.bufferFrames = 64;
    d.inputChannels = 1;
    d.outputChannels = 2;
    d.inputStarts = {2, 4, -1, -1};
    d.outputStarts = {0, -1, 6, -1};
    s.device = d;
    s.inputTrimDb = {3, -2, 0, 12};
    s.monitorEqOn = true;
    s.monitorEq[1] = {2500, -4, 2};
    s.displayScale = 150;
    s.smallTuner = true;
    CHECK(setup.write(s));
    CHECK(setup.read() == s);
    // Out of range.
    CHECK(setup.file().replaceWithText(R"({"tunerReference": 500, "inputTrimDb": [40, -40, 0, 0],
        "device": {"sampleRate": 12345, "bufferFrames": 7, "inputChannels": 2, "outputChannels": 1,
                   "inputStarts": [999, -5, 0, 0]},
        "monitorEq": [{"frequency": 5, "gain": 30, "q": 0}, {}, {}]})"));
    const auto clamped = setup.read();
    CHECK(clamped.tunerReference == 450.0 && clamped.inputTrimDb[0] == inputTrimLimitDb &&
          clamped.inputTrimDb[1] == -inputTrimLimitDb);
    CHECK(clamped.device && clamped.device->sampleRate == 48000 && clamped.device->bufferFrames == 128);
    CHECK(clamped.device->outputChannels == 2); // Stereo in is always stereo out.
    CHECK(clamped.device->inputStarts[0] == deviceChannelLimit && clamped.device->inputStarts[1] == -1);
    CHECK(clamped.monitorEq[0].frequencyHz == 20 && clamped.monitorEq[0].gainDb == monitorGainLimitDb &&
          clamped.monitorEq[0].q == 0.1f);
    // Unreadable: read as the defaults, never written over.
    CHECK(setup.file().replaceWithText("{ not json"));
    CHECK(setup.read() == GlobalSettings{});
    CHECK(!setup.write(s));
    CHECK(setup.file().loadFileAsString() == "{ not json");
    folder.deleteRecursively();
}

// A full board must fit. The engine's default capacity (64 parameters)
// refused the 14th module of an ordinary board with an unreadable error; 20
// modules (about 100 parameters) with Scenes on, prepared and not, saved and
// reopened, must all work.
BESSEL_TEST(editor_a_board_of_twenty_modules_fits_with_scenes, "editor_effects") {
    const char *types[] = {"dynamics.gate", "dynamics.compressor", "drive.overdrive", "drive.mid_boost", "eq.parametric",
                           "modulation.chorus", "modulation.phaser", "modulation.flanger", "modulation.tremolo",
                           "delay.digital", "reverb.room", "delay.digital", "reverb.room", "eq.parametric",
                           "dynamics.compressor", "drive.fuzz", "drive.hard_clip", "modulation.chorus", "delay.digital",
                           "reverb.room"};
    for (const bool prepared : {true, false}) {
        BesselProcessor p;
        if (prepared) { p.prepareToPlay(48000, 128); CHECK(p.lastError().empty()); }
        const auto settleAll = [&] { waitEffects(p); if (prepared) settle(p); };
        for (const auto *type : types) {
            const auto shown = p.readEditorState();
            CHECK(shown.editToken.has_value());
            CHECK(p.requestEditorGraphEdit({Kind::insert, shown.nodes.back().instanceId, {}, -1, type, {}, {}},
                                           *shown.editToken));
            settleAll();
        }
        auto shown = p.readEditorState();
        std::size_t parameters = 0;
        for (const auto &node : shown.nodes) parameters += node.parameters.size();
        CHECK(shown.nodes.size() == 21 && parameters > 90 && shown.supportedGain);
        CHECK(p.requestEditorScene(2, *shown.editToken)); settleAll();
        CHECK(p.readEditorState().scenesEnabled && p.readEditorState().scene == 2);
        const auto last = p.readEditorState().nodes.back().instanceId;
        CHECK(p.requestEditorParameter(last, "mix", .5f)); settleAll();
        CHECK_NEAR(shownValue(p, last, "mix"), .5f, 1e-6);
        juce::MemoryBlock project; p.getStateInformation(project);
        BesselProcessor again;
        again.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
        CHECK(again.lastError().empty());
        again.prepareToPlay(48000, 128); CHECK(again.lastError().empty()); settle(again);
        CHECK(again.readEditorState().nodes.size() == 21 && again.readEditorState().scene == 2);
        CHECK_NEAR(shownValue(again, last, "mix"), .5f, 1e-6);
        again.releaseResources();
        if (prepared) p.releaseResources();
    }
}

BESSEL_TEST(editor_automation_unprepared_remove_and_bank_roundtrip, "editor_effects") {
    EffectsBank bank; BesselProcessor p;
    CHECK(insert(p, "delay.digital", "g"));
    CHECK(insert(p, "eq.parametric", "delay"));
    setDelay(p, 2, 0, .25f);
    // Unprepared: the mapping lives in the document, the value in the host parameter.
    CHECK(p.requestEditorAutomation("delay", "mix", true));
    CHECK(p.requestEditorAutomation("peq", "b2_gain", true));
    CHECK(shownSlot(p, "delay", "mix") == 1 && shownSlot(p, "peq", "b2_gain") == 2);
    CHECK_NEAR(p.getParameters()[1]->getValue(), .25f, 1e-6);
    CHECK_NEAR(p.getParameters()[2]->getValue(), .5f, 1e-6);    // 0 dB in -15..15.
    p.getParameters()[1]->setValue(.8f);
    CHECK_NEAR(shownValue(p, "delay", "mix"), 80, 1e-6);
    CHECK(p.requestEditorAutomation("peq", "b2_gain", false));
    CHECK(shownSlot(p, "peq", "b2_gain") == -1 && shownValue(p, "peq", "b2_gain") == 0);
    CHECK(p.requestEditorAutomation("peq", "b1_gain", true));
    CHECK(shownSlot(p, "peq", "b1_gain") == 2);
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    CHECK_NEAR(impulse(p)[96], .8f, 1e-5);
    CHECK(shownSlot(p, "delay", "mix") == 1 && shownSlot(p, "peq", "b1_gain") == 2);
    // Removing a module frees its slot; the other mapping keeps working.
    auto token = p.readEditorState().editToken; CHECK(token);
    CHECK(p.requestEditorGraphEdit({Kind::remove, "peq", {}, -1, {}, {}}, *token)); waitEffects(p);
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
    CHECK_NEAR(shownValue(recalled, "delay", "mix"), 80, 1e-6);
    recalled.prepareToPlay(48000, 128); CHECK(recalled.lastError().empty());
    CHECK_NEAR(impulse(recalled)[96], .8f, 1e-5);
    recalled.getParameters()[1]->setValue(.3f);
    CHECK_NEAR(impulse(recalled)[96], .3f, 1e-5);
}

BESSEL_TEST(editor_add_cab_from_the_grid_prepared_and_unprepared, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    IrFile ir;
    for (const bool prepared : {false, true}) {
        BesselProcessor p;
        if (prepared) p.prepareToPlay(48000, 128);
        BesselEditor editor(p);
        const auto settle = [&] { if (prepared) impulse(p); }; // Audio blocks apply the edit.
        // Two cabs from the add menu: neither is the picker's first choice.
        CHECK(editor.requestAddModule(4, "cab", ir.path.string())); waitEffects(p);
        settle();
        CHECK(editor.requestAddModule(6, "cab", ir.path.string())); waitEffects(p); // On the wire after cab.
        settle();
        const auto shown = p.readEditorState();
        std::vector<std::string> order;
        for (const auto &node : shown.nodes) order.push_back(node.instanceId);
        CHECK(order == std::vector<std::string>({"g", "cab", "cab2"}));
        CHECK(shownNode(shown, "cab").slot == 4 && shownNode(shown, "cab2").slot == 6);
        CHECK(shownNode(shown, "cab").assetPath == std::filesystem::absolute(ir.path).lexically_normal().string());
        CHECK(shown.supportedGain && shown.editToken);
        if (prepared) {
            const auto response = impulse(p);
            CHECK(std::abs(response[0] - .25f) < 1e-5f); // Two 0.5 impulse responses in series.
            p.releaseResources();
        }
    }
}

BESSEL_TEST(editor_module_replace_keeps_cell_and_chain_position, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    IrFile ir;
    for (const bool prepared : {false, true}) {
        BesselProcessor p;
        if (prepared) p.prepareToPlay(48000, 128);
        BesselEditor editor(p);
        const auto settle = [&] { waitEffects(p); if (prepared) impulse(p); };
        CHECK(editor.requestAddModule(0, "dynamics.gate")); settle();
        CHECK(editor.requestAddModule(3, "delay.digital")); settle();
        CHECK(editor.requestAddModule(5, "eq.parametric")); settle();
        CHECK(p.requestEditorAutomation("delay", "time", true)); settle();
        {
            const auto automated = p.readEditorState();
            bool mapped = false;
            for (const auto &parameter : shownNode(automated, "delay").parameters)
                mapped = mapped || (parameter.id == "time" && parameter.hostSlot == 1);
            CHECK(mapped);
        }
        // Cells 3 and 5 lie on the wire into the output, so each went last:
        // g -> gate -> delay (cell 3) -> eq (cell 5).
        CHECK(!editor.requestReplaceModule("g", "modulation.chorus"));  // Carries Host Slot 001.
        CHECK(!editor.requestReplaceModule("missing", "modulation.chorus"));
        CHECK(!editor.requestReplaceModule("peq", "cab"));               // Needs a file.
        CHECK(editor.requestReplaceModule("peq", "modulation.chorus")); settle();
        auto shown = p.readEditorState();
        std::vector<std::string> order;
        for (const auto &node : shown.nodes) order.push_back(node.instanceId);
        CHECK(order == std::vector<std::string>({"g", "gate", "delay", "chorus"}));
        CHECK(shownNode(shown, "chorus").slot == 5 && shownNode(shown, "chorus").typeId == "modulation.chorus");
        // A module with an automated parameter takes its slot with it.
        CHECK(editor.requestReplaceModule("delay", "cab", ir.path.string())); settle();
        shown = p.readEditorState();
        order.clear();
        for (const auto &node : shown.nodes) order.push_back(node.instanceId);
        CHECK(order == std::vector<std::string>({"g", "gate", "cab", "chorus"}));
        CHECK(shownNode(shown, "cab").slot == 3 && shownNode(shown, "cab").typeId == "cab.ir");
        CHECK(shown.supportedGain && shown.editToken);
        for (const auto &node : shown.nodes)
            for (const auto &parameter : node.parameters) CHECK(parameter.hostSlot < 0);
        // The freed slot is handed out again and the new mapping stays, even
        // though the old one is released asynchronously.
        CHECK(p.requestEditorAutomation("chorus", "rate", true)); settle();
        shown = p.readEditorState();
        for (const auto &parameter : shownNode(shown, "chorus").parameters)
            CHECK((parameter.hostSlot == 1) == (parameter.id == "rate"));
        if (prepared) {
            // Gate open at unity, chorus fully dry, 0.5 cab: the impulse comes out halved.
            CHECK(p.requestEditorParameter("gate", "bypass", 1)); impulse(p);
            CHECK(p.requestEditorParameter("chorus", "mix", 0)); impulse(p);
            impulse(p, 8);
            CHECK(std::abs(impulse(p)[0] - .5f) < 1e-4f);
            p.releaseResources();
        }
    }
}
BESSEL_TEST(editor_double_click_bypass_dims_module_and_wires_avoid_modules, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128);
    BesselEditor editor(p);
    const auto settle = [&] { waitEffects(p); impulse(p); };
    const auto button = [&](const juce::String &id) -> juce::Button * {
        for (auto *child : editor.getChildren())
            if (child->getComponentID() == id) return dynamic_cast<juce::Button *>(child);
        return nullptr;
    };
    CHECK(editor.requestAddModule(4, "delay.digital")); settle();
    CHECK(editor.requestAddModule(6, "reverb.room")); settle();
    editor.refreshFromProcessor();
    auto *delay = button("module:delay");
    CHECK(delay && !delay->getTooltip().contains("(bypassed)"));
    CHECK(shownValue(p, "delay", "bypass") == 0);
    // The same call a double-click makes.
    CHECK(editor.toggleBypass("delay")); impulse(p);
    editor.refreshFromProcessor();
    CHECK(shownValue(p, "delay", "bypass") == 1 && button("module:delay")->getTooltip().contains("(bypassed)"));
    CHECK(shownValue(p, "reverb", "bypass") == 0);
    CHECK(editor.toggleBypass("delay")); impulse(p);
    editor.refreshFromProcessor();
    CHECK(shownValue(p, "delay", "bypass") == 0 && !button("module:delay")->getTooltip().contains("(bypassed)"));
    CHECK(!editor.toggleBypass("g")); // No bypass of its own here.
    CHECK(!editor.toggleBypass("missing"));
    // Scatter the chain over the grid, including backwards and across rows.
    using Kind = EditorGraphEdit::Kind;
    CHECK(editor.requestGraphEdit({Kind::place, "delay", {}, 16, {}, {}})); settle();
    CHECK(editor.requestGraphEdit({Kind::place, "reverb", {}, 2, {}, {}})); settle();
    CHECK(!editor.requestGraphEdit({Kind::place, "g", {}, 29, {}, {}})); // The input level stays in the IN marker.
    CHECK(chainAt(p, "eq.parametric", 18)); settle();
    CHECK(chainAt(p, "dynamics.gate", 10)); settle();
    editor.refreshFromProcessor();
    const auto &shown = editor.shownState();
    const auto centre = [](std::int32_t slot) {
        return cellPoint(slot);
    };
    std::size_t drawn = 0;
    for (const auto &wire : shown.connections) {
        const auto points = editor.wirePoints(wire);
        if (points.empty()) continue;
        ++drawn;
        // Right-angle segments only, entering the destination from the left.
        for (std::size_t i = 1; i < points.size(); ++i)
            CHECK(points[i - 1].x == points[i].x || points[i - 1].y == points[i].y);
        CHECK(points[points.size() - 2].x < points.back().x);
        // No segment comes within a module's circle, except at its own ends.
        for (const auto &node : shown.nodes) {
            if (node.instanceId == wire.sourceId || node.instanceId == wire.destinationId || node.slot < 0) continue;
            const auto c = centre(node.slot);
            for (std::size_t i = 1; i < points.size(); ++i)
                CHECK(juce::Line<float>(points[i - 1], points[i]).findNearestPointTo(c).getDistanceFrom(c) > 28);
        }
    }
    // A serial chain has one wire more than modules; the one from the main
    // input to the input level lies inside the IN marker and is not drawn.
    CHECK(drawn == shown.nodes.size());
    p.releaseResources();
}

// The reported session: a cab, a drive added behind it, then the drive dragged
// to a cell in front of the cab; and the cab bypassed by double-click.
BESSEL_TEST(editor_move_to_a_cell_reorders_the_chain_and_cab_bypass_passes_dry, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    IrFile ir;
    BesselProcessor p;
    p.prepareToPlay(48000, 128);
    BesselEditor editor(p);
    const auto settle = [&] { waitEffects(p); impulse(p); };
    const auto order = [&] {
        std::vector<std::string> ids;
        for (const auto &node : p.readEditorState().nodes) ids.push_back(node.instanceId);
        return ids;
    };
    CHECK(editor.requestAddModule(3, "cab", ir.path.string())); settle();
    CHECK(editor.requestAddModule(5, "drive.overdrive")); settle();
    CHECK(order() == std::vector<std::string>({"g", "cab", "drive"}));
    // Drop the drive on cell 2, before the cab (cell 3).
    CHECK(editor.requestGraphEdit({Kind::place, "drive", {}, 2, {}, {}})); settle();
    CHECK(order() == std::vector<std::string>({"g", "drive", "cab"}));
    // A cell in a lower row of an earlier column also comes earlier.
    CHECK(editor.requestGraphEdit({Kind::place, "drive", {}, 8, {}, {}})); settle();
    CHECK(order() == std::vector<std::string>({"g", "drive", "cab"})); // Never ahead of the input level.
    // Off the wires, a cell takes the module with no cable (FM9-style): the
    // chain and its sound stay as they were until a cable is drawn.
    const auto before = impulse(p);
    CHECK(editor.requestAddModule(18, "delay.digital")); settle();
    {
        const auto shown = p.readEditorState();
        CHECK(shownNode(shown, "delay").slot == 18);
        CHECK(std::none_of(shown.connections.begin(), shown.connections.end(), [](const Connection &c) {
            return c.sourceId == "delay" || c.destinationId == "delay";
        }));
        const auto after = impulse(p);
        for (std::size_t i = 0; i < 8; ++i) CHECK_NEAR(after[i], before[i], 1e-6);
    }
    editor.refreshFromProcessor();
    // Every wire now runs to the right: none doubles back.
    for (const auto &wire : editor.shownState().connections) {
        const auto points = editor.wirePoints(wire);
        if (!points.empty()) CHECK(points.back().x > points.front().x);
    }
    // Cab bypass: 0.5 impulse response engaged, the dry signal when bypassed.
    CHECK(p.requestEditorParameter("drive", "bypass", 1) ); impulse(p);
    CHECK(p.requestEditorParameter("delay", "bypass", 1)); impulse(p);
    impulse(p, 8);
    CHECK(std::abs(impulse(p)[0] - .5f) < 1e-5f);
    CHECK(shownValue(p, "cab", "bypass") == 0);
    CHECK(editor.toggleBypass("cab")); impulse(p); impulse(p);
    CHECK(shownValue(p, "cab", "bypass") == 1);
    CHECK(std::abs(impulse(p)[0] - 1) < 1e-5f);
    CHECK(editor.toggleBypass("cab")); impulse(p); impulse(p);
    CHECK(std::abs(impulse(p)[0] - .5f) < 1e-5f);
    // The state survives a project reload.
    CHECK(editor.toggleBypass("cab")); impulse(p); impulse(p);
    juce::MemoryBlock saved; p.getStateInformation(saved);
    BesselProcessor restored;
    restored.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    restored.prepareToPlay(48000, 128);
    CHECK(shownValue(restored, "cab", "bypass") == 1);
    CHECK(std::abs(impulse(restored)[0] - 1) < 1e-5f);
    restored.releaseResources();
    p.releaseResources();
}

// A project saved before Cab / NAM modules had a bypass holds no value for it.
// It must reopen with its modules, not fall back to the default rig.
BESSEL_TEST(editor_project_saved_before_asset_bypass_existed_still_restores, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    IrFile ir;
    BesselProcessor p;
    p.prepareToPlay(48000, 128);
    BesselEditor editor(p);
    CHECK(editor.requestAddModule(5, "cab", ir.path.string())); waitEffects(p); impulse(p);
    juce::MemoryBlock bytes; p.getStateInformation(bytes);
    auto state = decodeHostState({static_cast<const char *>(bytes.getData()), bytes.getSize()});
    CHECK(state);
    auto &daw = std::get<DawState>(state.value->core);
    const auto cabValue = [](const auto &value) { return value.address.instanceId == "cab"; };
    // As the older build wrote it: no value for the Cab at all (its settings came later).
    CHECK(std::erase_if(daw.applied.state.parameters, cabValue) == effectParameters("cab.ir").size());
    std::erase_if(daw.applied.document.baseValues, cabValue);
    std::erase_if(daw.committed.controls.baseValues, cabValue);
    const auto older = encodeHostState(*state.value);
    CHECK(older);
    for (const bool preparedFirst : {false, true}) {
        BesselProcessor reopened;
        if (preparedFirst) reopened.prepareToPlay(48000, 128);
        reopened.setStateInformation(older.value->data(), static_cast<int>(older.value->size()));
        if (!preparedFirst) reopened.prepareToPlay(48000, 128);
        CHECK(reopened.lastError().empty());
        impulse(reopened);
        const auto shown = reopened.readEditorState();
        CHECK(shown.supportedGain && shown.nodes.size() == 2 && shownNode(shown, "cab").slot == 5);
        CHECK(shownValue(reopened, "cab", "bypass") == 0);   // The new parameter starts at its default,
        CHECK(std::abs(impulse(reopened)[0] - .5f) < 1e-5f); // so the cab is heard as saved.
        reopened.releaseResources();
    }
    // A state naming a parameter the module does not have is still refused.
    state = decodeHostState({static_cast<const char *>(bytes.getData()), bytes.getSize()});
    auto &broken = std::get<DawState>(state.value->core);
    for (auto &value : broken.applied.state.parameters)
        if (cabValue(value)) { value.address.parameterId = "nonsense"; break; }
    const auto refused = encodeHostState(*state.value);
    CHECK(refused);
    BesselProcessor fresh;
    fresh.setStateInformation(refused.value->data(), static_cast<int>(refused.value->size()));
    CHECK(!fresh.lastError().empty());
    p.releaseResources();
}

// Reported from Logic: after reopening a project the chain was missing and the
// editor said the rig could not be edited. A host that has not yet run audio
// on the track leaves the restored rig waiting; it must be shown meanwhile.
BESSEL_TEST(editor_restored_project_is_shown_while_the_host_runs_no_audio, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    IrFile ir;
    juce::MemoryBlock saved;
    {
        BesselProcessor p;
        p.prepareToPlay(48000, 128);
        BesselEditor editor(p);
        CHECK(editor.requestAddModule(5, "cab", ir.path.string())); waitEffects(p); impulse(p);
        CHECK(editor.requestAddModule(6, "delay.digital")); waitEffects(p); impulse(p);
        CHECK(p.requestEditorParameter("delay", "time", 123)); impulse(p);
        p.getStateInformation(saved);
        p.releaseResources();
    }
    BesselProcessor reopened;
    reopened.prepareToPlay(48000, 128);
    reopened.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(reopened.lastError().empty());
    BesselEditor editor(reopened);
    // No audio block yet: the saved chain is visible, read only.
    auto shown = reopened.readEditorState();
    CHECK(shown.pending && !shown.supportedGain && !shown.editToken);
    std::vector<std::string> order;
    for (const auto &node : shown.nodes) order.push_back(node.instanceId);
    CHECK(order == std::vector<std::string>({"g", "cab", "delay"}));
    CHECK(shownNode(shown, "cab").slot == 5 && shown.connections.size() >= 4);
    CHECK(shownValue(reopened, "delay", "time") == 123);
    editor.refreshFromProcessor();
    juce::Button *cab = nullptr;
    for (auto *child : editor.getChildren())
        if (child->getComponentID() == "moduleCab" || child->getComponentID() == "module:cab")
            cab = dynamic_cast<juce::Button *>(child);
    CHECK(cab && cab->isVisible() && !cab->isEnabled());
    CHECK(!editor.requestAddModule(7, "dynamics.gate")); // Nothing can be edited yet.
    CHECK(!reopened.requestEditorParameter("delay", "time", 200));
    // Saving in this state keeps the chain.
    juce::MemoryBlock again;
    reopened.getStateInformation(again);
    BesselProcessor third;
    third.setStateInformation(again.getData(), static_cast<int>(again.getSize()));
    order.clear();
    for (const auto &node : third.readEditorState().nodes) order.push_back(node.instanceId);
    CHECK(order == std::vector<std::string>({"g", "cab", "delay"}));
    // The first audio block applies it and editing opens.
    impulse(reopened);
    shown = reopened.readEditorState();
    CHECK(!shown.pending && shown.supportedGain && shown.editToken && shown.nodes.size() == 3);
    CHECK(editor.requestAddModule(7, "dynamics.gate")); waitEffects(reopened);
    reopened.releaseResources();
}

// Parallel routing from the editor: a second path beside a module, modules
// dropped onto it, summed at unity; the levels prove the wiring.
BESSEL_TEST(editor_parallel_path_add_fill_swap_save_and_collapse, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128);
    BesselEditor editor(p);
    const auto settle = [&] { waitEffects(p); impulse(p); editor.refreshFromProcessor(); };
    const auto level = [&] { return impulse(p)[0]; }; // Response to a unit impulse, Gain "g" at 1.
    CHECK(editor.requestAddModule(3, "utility.gain")); settle();
    CHECK(p.requestEditorParameter("gain", "gain", 3)); impulse(p);
    CHECK(std::abs(level() - 3) < 1e-5f);
    // Fork around the x3 module: x3 plus the direct path.
    CHECK(editor.requestGraphEdit({Kind::branch, "gain", {}, -1, {}, {}})); settle();
    CHECK(std::abs(level() - 4) < 1e-5f);
    auto shown = p.readEditorState();
    CHECK(shown.supportedGain && shown.junctions.size() == 2 && shown.nodes.size() == 2);
    CHECK(shown.junctions[0].split != shown.junctions[1].split);
    // The junctions sit in the gaps either side of the module, on its row.
    const auto fork = editor.pointOf("split", true), join = editor.pointOf("merge", false);
    CHECK(fork && join && fork->y == join->y && fork->x < join->x);
    CHECK(std::abs(fork->x - (cellPoint(3).x - cellStep / 2)) < 1 && std::abs(join->x - (cellPoint(3).x + cellStep / 2)) < 1);
    // The empty path is drawn along the row below; cell 11 lies on it.
    CHECK(editor.requestAddModule(11, "utility.gain")); settle();
    CHECK(p.requestEditorParameter("gain2", "gain", 5)); impulse(p);
    CHECK(std::abs(level() - 8) < 1e-5f); // 3 + 5: the new module is on the second path.
    // A further module on that path, placed left of the first, comes before it.
    CHECK(editor.requestAddModule(19, "drive.overdrive")); settle();
    CHECK(p.requestEditorParameter("drive", "bypass", 1)); impulse(p);
    shown = p.readEditorState();
    bool driveFeedsMerge = false, gain2FeedsMerge = false;
    for (const auto &wire : shown.connections) {
        driveFeedsMerge |= wire.sourceId == "drive" && wire.destinationId == "merge";
        gain2FeedsMerge |= wire.sourceId == "gain2" && wire.destinationId == "merge";
    }
    CHECK(gain2FeedsMerge != driveFeedsMerge); // Both on the second path, in series.
    CHECK(std::abs(level() - 8) < 1e-4f);
    // Every wire is drawn with right-angle segments and none crosses a module
    // it does not belong to.
    std::size_t drawn = 0;
    for (const auto &wire : editor.shownState().connections) {
        const auto points = editor.wirePoints(wire);
        if (points.empty()) continue;
        ++drawn;
        for (std::size_t i = 1; i < points.size(); ++i) {
            CHECK(points[i - 1].x == points[i].x || points[i - 1].y == points[i].y);
            for (const auto &node : editor.shownState().nodes) {
                if (node.instanceId == wire.sourceId || node.instanceId == wire.destinationId || node.slot < 0) continue;
                const auto c = cellPoint(node.slot);
                CHECK(juce::Line<float>(points[i - 1], points[i]).findNearestPointTo(c).getDistanceFrom(c) > 22);
            }
        }
    }
    // All but the one inside the IN marker (main input -> input level).
    CHECK(drawn + 1 == editor.shownState().connections.size());
    // Swapping across paths exchanges the two gain modules' places.
    CHECK(editor.requestGraphEdit({Kind::swap, "gain", "gain2", -1, {}, {}})); settle();
    CHECK(std::abs(level() - 8) < 1e-4f);
    // With modules on both paths the fork cannot be removed.
    CHECK(!editor.requestGraphEdit({Kind::unbranch, "gain", {}, -1, {}, {}}));
    CHECK(!p.lastError().empty());
    // The project reopens with both paths.
    juce::MemoryBlock saved; p.getStateInformation(saved);
    BesselProcessor reopened;
    reopened.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    reopened.prepareToPlay(48000, 128);
    CHECK(reopened.lastError().empty());
    const auto again = reopened.readEditorState();
    CHECK(again.supportedGain && again.junctions.size() == 2 && again.nodes.size() == 4);
    CHECK(std::abs(impulse(reopened)[0] - 8) < 1e-4f);
    reopened.releaseResources();
    // Empty one path, then collapse: the other path's modules stay in the chain.
    CHECK(editor.requestGraphEdit({Kind::remove, "gain", {}, -1, {}, {}})); settle();
    CHECK(std::abs(level() - (5 + 1)) < 1e-4f); // x5 plus the now direct path.
    CHECK(editor.requestGraphEdit({Kind::unbranch, "split", {}, -1, {}, {}})); settle();
    shown = p.readEditorState();
    CHECK(shown.junctions.empty() && shown.nodes.size() == 3 && shown.supportedGain);
    CHECK(std::abs(level() - 5) < 1e-4f);
    // Moving a module onto a cell outside its own path leaves the wiring alone.
    CHECK(editor.requestGraphEdit({Kind::branch, "gain2", {}, -1, {}, {}})); settle();
    const auto before = p.readEditorState().connections;
    CHECK(editor.requestGraphEdit({Kind::place, "gain2", {}, 30, {}, {}})); settle();
    CHECK(p.readEditorState().connections == before);
    p.releaseResources();
}

// Undo / redo of rig edits. Levels identify each rig: Gain "g" is 1, the
// added gain modules multiply by 3 and 5.
BESSEL_TEST(editor_undo_redo_steps_through_rig_edits_and_keeps_current_settings, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    for (const bool prepared : {true, false}) {
        BesselProcessor p;
        if (prepared) p.prepareToPlay(48000, 128);
        BesselEditor editor(p);
        const auto settle = [&] { waitEffects(p); if (prepared) impulse(p); editor.refreshFromProcessor(); };
        const auto order = [&] {
            std::vector<std::string> ids;
            for (const auto &node : p.readEditorState().nodes) ids.push_back(node.instanceId);
            return ids;
        };
        const auto button = [&](const char *id) -> juce::Button * {
            for (auto *child : editor.getChildren())
                if (child->getComponentID() == id) return dynamic_cast<juce::Button *>(child);
            return nullptr;
        };
        editor.refreshFromProcessor();
        CHECK(!p.readEditorState().canUndo && !p.readEditorState().canRedo);
        CHECK(button("undo") && !button("undo")->isEnabled() && !button("redo")->isEnabled());
        CHECK(!editor.requestUndo(false)); // Nothing yet.
        CHECK(editor.requestAddModule(3, "utility.gain")); settle();        // g, gain
        CHECK(p.requestEditorParameter("gain", "gain", 3)); settle();
        CHECK(editor.requestAddModule(5, "utility.gain")); settle();        // g, gain, gain2
        CHECK(p.requestEditorParameter("gain2", "gain", 5)); settle();
        CHECK(editor.requestGraphEdit({Kind::branch, "gain2", {}, -1, {}, {}})); settle();
        CHECK(order() == std::vector<std::string>({"g", "gain", "gain2"}) && p.readEditorState().junctions.size() == 2);
        if (prepared) CHECK(std::abs(impulse(p)[0] - 3 * (5 + 1)) < 1e-4f);
        CHECK(button("undo")->isEnabled() && !button("redo")->isEnabled());
        // Back over the parallel path.
        CHECK(editor.requestUndo(false)); settle();
        CHECK(p.readEditorState().junctions.empty() && order() == std::vector<std::string>({"g", "gain", "gain2"}));
        if (prepared) CHECK(std::abs(impulse(p)[0] - 15) < 1e-4f);
        CHECK(button("redo")->isEnabled());
        // A setting changed now is not an edit of the rig: it survives undo.
        CHECK(p.requestEditorParameter("gain", "gain", 2)); settle();
        CHECK(editor.requestUndo(false)); settle();                          // Back over adding gain2.
        CHECK(order() == std::vector<std::string>({"g", "gain"}));
        CHECK(shownValue(p, "gain", "gain") == 2);
        if (prepared) CHECK(std::abs(impulse(p)[0] - 2) < 1e-4f);
        // Forward again: the module returns with the settings it had.
        CHECK(editor.requestUndo(true)); settle();
        CHECK(order() == std::vector<std::string>({"g", "gain", "gain2"}));
        CHECK(shownValue(p, "gain2", "gain") == 5 && shownValue(p, "gain", "gain") == 2);
        if (prepared) CHECK(std::abs(impulse(p)[0] - 10) < 1e-4f);
        CHECK(editor.requestUndo(true)); settle();
        CHECK(p.readEditorState().junctions.size() == 2 && !p.readEditorState().canRedo);
        CHECK(!editor.requestUndo(true));
        // A new edit after stepping back discards the forward steps.
        CHECK(editor.requestUndo(false)); settle();
        CHECK(p.readEditorState().canRedo);
        CHECK(editor.requestGraphEdit({Kind::remove, "gain", {}, -1, {}, {}})); settle();
        CHECK(!p.readEditorState().canRedo && order() == std::vector<std::string>({"g", "gain2"}));
        CHECK(editor.requestUndo(false)); settle();
        CHECK(order() == std::vector<std::string>({"g", "gain", "gain2"}) && shownValue(p, "gain", "gain") == 2);
        // Moves and swaps are steps too.
        CHECK(editor.requestGraphEdit({Kind::swap, "gain", "gain2", -1, {}, {}})); settle();
        CHECK(order() == std::vector<std::string>({"g", "gain2", "gain"}));
        CHECK(editor.requestUndo(false)); settle();
        CHECK(order() == std::vector<std::string>({"g", "gain", "gain2"}));
        // All the way back, then the history ends.
        CHECK(editor.requestUndo(false)); settle();
        CHECK(editor.requestUndo(false)); settle();
        CHECK(order() == std::vector<std::string>({"g"}) && !p.readEditorState().canUndo);
        CHECK(!editor.requestUndo(false));
        // A stale token is refused, and a restored project starts a new history.
        CHECK(editor.requestUndo(true)); settle();
        CHECK(!p.requestEditorUndo(false, {}));
        juce::MemoryBlock saved; p.getStateInformation(saved);
        p.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        if (prepared) impulse(p);
        CHECK(!p.readEditorState().canUndo && !p.readEditorState().canRedo);
        CHECK(order() == std::vector<std::string>({"g", "gain"}));
        if (prepared) p.releaseResources();
    }
}

// The two levels of a parallel path, edited from the Merge. Gain modules of
// x3 and x5 on the two paths make each level's effect exact.
BESSEL_TEST(editor_parallel_mix_levels_set_polarity_automation_and_roundtrip, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128);
    BesselEditor editor(p);
    const auto settle = [&] { waitEffects(p); impulse(p); editor.refreshFromProcessor(); };
    const auto level = [&] { impulse(p); return impulse(p)[0]; };
    const auto mix = [&](const char *id) {
        const auto shown = p.readEditorState();
        for (const auto &junction : shown.junctions)
            for (const auto &parameter : junction.parameters)
                if (parameter.id == id) return parameter;
        CHECK(false); return EditorParameter{};
    };
    CHECK(editor.requestAddModule(3, "utility.gain")); settle();
    CHECK(p.requestEditorParameter("gain", "gain", 3)); settle();
    CHECK(editor.requestGraphEdit({Kind::branch, "gain", {}, -1, {}, {}})); settle();
    CHECK(editor.requestAddModule(11, "utility.gain")); settle();
    CHECK(p.requestEditorParameter("gain2", "gain", 5)); settle();
    // Only the Merge has settings; both start at unity.
    auto shown = p.readEditorState();
    for (const auto &junction : shown.junctions) CHECK(junction.parameters.size() == (junction.split ? 0u : 2u));
    CHECK(mix("level_a").value == 1 && mix("level_b").value == 1 && mix("level_a").minimum == -2 && mix("level_a").maximum == 2);
    CHECK(std::abs(level() - 8) < 1e-4f);
    CHECK(p.requestEditorParameter("merge", "level_a", .5f));
    CHECK(std::abs(level() - (1.5f + 5)) < 1e-4f);
    CHECK(p.requestEditorParameter("merge", "level_b", 0));          // Lower path muted.
    CHECK(std::abs(level() - 1.5f) < 1e-4f);
    CHECK(p.requestEditorParameter("merge", "level_b", -1));         // Inverted: 1.5 - 5.
    CHECK(std::abs(level() + 3.5f) < 1e-4f);
    CHECK(!p.requestEditorParameter("merge", "level_a", 2.5f) && !p.requestEditorParameter("split", "level_a", 1));
    // A level change is smoothed over 64 frames, never a step.
    CHECK(p.requestEditorParameter("merge", "level_a", 1) && p.requestEditorParameter("merge", "level_b", 1));
    level();
    CHECK(p.requestEditorParameter("merge", "level_b", 0));
    juce::AudioBuffer<float> block(2, 128); juce::MidiBuffer midi;
    for (int n = 0; n < 128; ++n) { block.setSample(0, n, .1f); block.setSample(1, n, .1f); }
    p.processBlock(block, midi);
    for (int n = 1; n < 128; ++n) {
        CHECK(std::abs(block.getSample(0, n) - block.getSample(0, n - 1)) < .1f * 5 / 64 + 1e-5f);
        if (n >= 64) CHECK(std::abs(block.getSample(0, n) - .3f) < 1e-5f);
    }
    CHECK(std::abs(block.getSample(0, 0) - .8f) < .1f * 5 / 64 + 1e-5f);
    // Clicking the join selects it; its two levels become the inspector knobs.
    const auto join = editor.pointOf("merge", false);
    CHECK(join.has_value());
    const auto find = [&](const juce::String &id) -> juce::Component * {
        for (auto *child : editor.getChildren()) if (child->getComponentID() == id) return child;
        return nullptr;
    };
    editor.refreshFromProcessor();
    CHECK(!find("param:level_a"));
    const juce::Point<float> at(join->x * editor.getWidth() / 1000.f, join->y * editor.getHeight() / 760.f);
    const auto now = juce::Time::getCurrentTime();
    editor.mouseUp(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier,
                                    0, 0, 0, 0, 0, &editor, &editor, now, at, now, 1, false));
    CHECK(find("param:level_a") && find("param:level_a")->isVisible() && find("param:level_b")->isVisible());
    auto *knob = dynamic_cast<juce::Slider *>(find("param:level_b"));
    CHECK(knob && knob->getValue() == 0 && knob->getMinimum() == -2 && knob->getMaximum() == 2);
    knob->setValue(1, juce::sendNotificationSync);
    CHECK(std::abs(level() - 8) < 1e-4f);
    // Host automation works on a level like on any module parameter.
    CHECK(p.requestEditorAutomation("merge", "level_a", true)); settle();
    CHECK(mix("level_a").hostSlot == 1 && p.readEditorState().supportedGain);
    p.getParameters()[1]->setValueNotifyingHost(.5f); // Mid-travel of -2..2 is 0.
    CHECK(std::abs(level() - 5) < 1e-3f);
    CHECK(p.requestEditorAutomation("merge", "level_a", false)); settle();
    CHECK(p.requestEditorParameter("merge", "level_a", .25f));
    CHECK(std::abs(level() - 5.75f) < 1e-4f);
    // The levels are part of the project.
    juce::MemoryBlock saved; p.getStateInformation(saved);
    BesselProcessor reopened;
    reopened.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    reopened.prepareToPlay(48000, 128);
    CHECK(reopened.lastError().empty());
    CHECK(std::abs(impulse(reopened)[0] - 5.75f) < 1e-4f);
    // A project saved before the levels existed reopens at unity.
    auto state = decodeHostState({static_cast<const char *>(saved.getData()), saved.getSize()});
    CHECK(state);
    auto &daw = std::get<DawState>(state.value->core);
    const auto mergeValue = [](const auto &value) { return value.address.instanceId == "merge"; };
    CHECK(std::erase_if(daw.applied.state.parameters, mergeValue) == 2);
    std::erase_if(daw.applied.document.baseValues, mergeValue);
    std::erase_if(daw.committed.controls.baseValues, mergeValue);
    const auto older = encodeHostState(*state.value);
    CHECK(older);
    BesselProcessor earlier;
    earlier.setStateInformation(older.value->data(), static_cast<int>(older.value->size()));
    earlier.prepareToPlay(48000, 128);
    CHECK(earlier.lastError().empty() && std::abs(impulse(earlier)[0] - 8) < 1e-4f);
    // Removing the path removes its levels with it; the rig stays valid.
    CHECK(editor.requestGraphEdit({Kind::remove, "gain2", {}, -1, {}, {}})); settle();
    CHECK(editor.requestGraphEdit({Kind::unbranch, "merge", {}, -1, {}, {}})); settle();
    CHECK(p.lastError().empty() && p.readEditorState().junctions.empty() && p.readEditorState().supportedGain);
    CHECK(std::abs(level() - 3) < 1e-4f);
    earlier.releaseResources(); reopened.releaseResources(); p.releaseResources();
}

// Dragging a module onto a wire of another path moves it there.
BESSEL_TEST(editor_move_module_between_parallel_paths_keeps_its_settings, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128);
    BesselEditor editor(p);
    const auto settle = [&] { waitEffects(p); impulse(p); editor.refreshFromProcessor(); };
    const auto level = [&] { impulse(p); return impulse(p)[0]; };
    CHECK(editor.requestAddModule(3, "utility.gain")); settle();
    CHECK(p.requestEditorParameter("gain", "gain", 3)); settle();
    CHECK(editor.requestGraphEdit({Kind::branch, "gain", {}, -1, {}, {}})); settle();
    CHECK(editor.requestAddModule(5, "utility.gain")); settle(); // In series, after the join.
    CHECK(p.requestEditorParameter("gain2", "gain", 5)); settle();
    CHECK(p.requestEditorAutomation("gain2", "gain", true)); settle();
    CHECK(std::abs(level() - (3 + 1) * 5) < 1e-3f);
    // Onto the empty second path (cell 11 lies on its wire): 3 + 5.
    CHECK(editor.requestGraphEdit({Kind::move, "gain2", "merge", 11, {}, {}, "split"})); settle();
    CHECK(std::abs(level() - 8) < 1e-3f);
    auto shown = p.readEditorState();
    CHECK(shownNode(shown, "gain2").slot == 11 && shown.supportedGain && shown.junctions.size() == 2);
    bool automated = false;
    for (const auto &parameter : shownNode(shown, "gain2").parameters) automated |= parameter.id == "gain" && parameter.hostSlot == 1;
    CHECK(automated && std::abs(shownValue(p, "gain2", "gain") - 5) < 1e-3f); // Settings and automation came along.
    // Back out, before the fork: 5 * (3 + 1).
    CHECK(editor.requestGraphEdit({Kind::move, "gain2", "split", 2, {}, {}, "g"})); settle();
    CHECK(std::abs(level() - 20) < 1e-3f);
    // Refused: a connection that does not exist, its own connection, an occupied cell.
    CHECK(!editor.requestGraphEdit({Kind::move, "gain2", "merge", 12, {}, {}, "g"}));
    CHECK(!editor.requestGraphEdit({Kind::move, "gain2", "split", 12, {}, {}, "gain2"}));
    CHECK(!editor.requestGraphEdit({Kind::move, "gain2", "merge", 3, {}, {}, "split"}));
    CHECK(std::abs(level() - 20) < 1e-3f);
    // It is one step of history.
    CHECK(editor.requestUndo(false)); settle();
    CHECK(std::abs(level() - 8) < 1e-3f);
    p.releaseResources();
}

// The tuner listens to the main input before any processing.
BESSEL_TEST(editor_tuner_reads_the_input_note_whatever_the_rig_does, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    for (const double rate : {44100.0, 48000.0}) {
        BesselProcessor p;
        CHECK(!p.readTuner()); // Unprepared: nothing to hear.
        p.prepareToPlay(rate, 256);
        BesselEditor editor(p);
        juce::AudioBuffer<float> block(2, 256); juce::MidiBuffer midi;
        std::uint64_t position = 0;
        const auto play = [&](double hz, float level, int blocks) {
            for (int b = 0; b < blocks; ++b) {
                for (int n = 0; n < 256; ++n, ++position) {
                    // Fundamental plus two partials, like a string.
                    const double t = 6.28318530717958647692 * hz * static_cast<double>(position) / rate;
                    const auto sample = static_cast<float>(level * (std::sin(t) + .5 * std::sin(2 * t) + .3 * std::sin(3 * t)));
                    block.setSample(0, n, sample); block.setSample(1, n, sample);
                }
                p.processBlock(block, midi);
            }
        };
        play(0, 0, 40);
        CHECK(!p.readTuner()); // Silence.
        // Low E, 12 cents flat.
        const double flatE = 82.4069 * std::pow(2.0, -12.0 / 1200);
        play(flatE, .1f, 60);
        auto reading = p.readTuner();
        CHECK(reading && reading->note == "E" && reading->octave == 2);
        if (reading) { CHECK_NEAR(reading->cents, -12, 1.5); CHECK_NEAR(reading->hz, flatE, .1); }
        // The rig does not matter: with the Gain at zero and a drive in the
        // chain the output is silent, the reading unchanged.
        p.getParameters()[0]->setValueNotifyingHost(.5f); // Gain 0.
        CHECK(editor.requestAddModule(3, "drive.fuzz")); waitEffects(p);
        play(110, .05f, 60);
        reading = p.readTuner();
        CHECK(reading && reading->note == "A" && reading->octave == 2);
        if (reading) CHECK(std::abs(reading->cents) < 1.5);
        // The editor shows it only while the Tuner button is on.
        juce::Button *tuner = nullptr;
        for (auto *child : editor.getChildren())
            if (child->getComponentID() == "tuner") tuner = dynamic_cast<juce::Button *>(child);
        CHECK(tuner && tuner->isEnabled() && !tuner->getToggleState());
        editor.refreshFromProcessor();
        CHECK(!editor.shownTuner());
        tuner->triggerClick(); tuner->setToggleState(true, juce::sendNotificationSync);
        editor.refreshFromProcessor();
        CHECK(editor.shownTuner() && editor.shownTuner()->note == "A");
        // When the note stops, so does the reading.
        play(0, 0, 60);
        editor.refreshFromProcessor();
        CHECK(!editor.shownTuner());
        tuner->setToggleState(false, juce::sendNotificationSync);
        play(196, .1f, 60);
        editor.refreshFromProcessor();
        CHECK(!editor.shownTuner() && p.readTuner() && p.readTuner()->note == "G");
        // A new sample rate starts from nothing.
        p.releaseResources();
        p.prepareToPlay(96000, 256);
        CHECK(!p.readTuner());
        p.releaseResources();
    }
}
// Reported from Logic: a module before the Cab could not be dragged past it.
// With the output level in the OUT marker, the move onto the Cab -> level
// connection was refused as an edit "of the level". Real drags (mouse events
// on the module button) onto the cells after the Cab, with and without it.
BESSEL_TEST(editor_a_module_drags_past_the_cab, "editor_effects") {
  juce::ScopedJuceInitialiser_GUI gui;
  IrFile ir;
  for (const bool outputLevel : {false, true}) {
    BesselProcessor p;
    p.prepareToPlay(48000, 128);
    BesselEditor editor(p);
    const auto step = [&] { waitEffects(p); settle(p); settle(p); editor.refreshFromProcessor(); };
    const auto audible = [&] {
        float energy = 0;
        for (const auto v : impulse(p, 8)) energy += v * v;
        return energy > 1e-6f;
    };
    CHECK(editor.requestAddModule(0, "drive.overdrive")); step();
    CHECK(editor.requestAddModule(2, "cab", ir.path.string())); step();
    if (outputLevel) { CHECK(p.requestEditorOutputLevel(*p.readEditorState().editToken)); step(); }
    const auto findc = [&](const juce::String &id) -> juce::Component * {
        for (auto *child : editor.getChildren()) if (child->getComponentID() == id) return child;
        throw std::runtime_error("no component " + id.toStdString());
    };
    const auto drag = [&](juce::Component &from, juce::Point<float> editorTarget) {
        const auto start = from.getLocalBounds().toFloat().getCentre();
        const auto end = editorTarget - from.getPosition().toFloat();
        const auto time = juce::Time::getCurrentTime();
        const auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto event = [&](juce::Point<float> at, bool down) {
            return juce::MouseEvent(source, at, down ? juce::ModifierKeys::leftButtonModifier : juce::ModifierKeys{},
                1.f, 0.f, 0.f, 0.f, 0.f, &from, &from, time, start, time, 1, at != start);
        };
        from.mouseDown(event(start, true));
        from.mouseDrag(event(end, true));
        from.mouseUp(event(end, false));
    };
    // Just right of the Cab's circle, still in its cell: the user's drop
    // ("Grid position is occupied") - now a swap that puts Drive after it.
    CHECK(audible());
    drag(*findc("module:drive"), cellPoint(2) + juce::Point<float>(30, 0));
    step();
    CHECK(p.readEditorState().error.empty());
    CHECK(audible());
    {
        bool afterCab = false;
        for (const auto &c : p.readEditorState().connections) afterCab = afterCab || (c.sourceId == "cab" && c.destinationId == "drive");
        CHECK(afterCab);
    }
    // Beside its own circle (now cell 2) a drop does nothing; beside the Cab
    // (now cell 0) it swaps them back.
    drag(*findc("module:drive"), cellPoint(2) - juce::Point<float>(30, 0));
    step();
    CHECK(p.readEditorState().error.empty());
    for (const auto &n : p.readEditorState().nodes) if (n.instanceId == "drive") CHECK(n.slot == 2);
    drag(*findc("module:drive"), cellPoint(0) + juce::Point<float>(30, 0));
    step();
    CHECK(p.readEditorState().error.empty());
    for (const auto &n : p.readEditorState().nodes) if (n.instanceId == "drive") CHECK(n.slot == 0);
    for (const int slot : {3, 5, 7, gridSlot(0, 11)}) { // Up to the last of the 12 columns.
        drag(*findc("module:drive"), cellPoint(slot));
        step();
        const auto state = p.readEditorState();
        CHECK(state.error.empty());
        bool afterCab = false;
        for (const auto &c : state.connections) afterCab = afterCab || (c.sourceId == "cab" && c.destinationId == "drive");
        CHECK(afterCab);
        for (const auto &n : state.nodes) if (n.instanceId == "drive") CHECK(n.slot == slot);
        CHECK(audible());
        // Back in front of the Cab for the next cell.
        drag(*findc("module:drive"), cellPoint(0));
        step();
        CHECK(p.readEditorState().error.empty());
    }
    p.releaseResources();
  }
}


// The NAM / IR library: numbered places for files picked once. Entries only
// refer to files; the two kinds are kept apart; a freed number is reused.
BESSEL_TEST(asset_library_numbers_files_and_keeps_kinds_apart, "editor_effects") {
    const auto directory = juce::File::createTempFile("bessel-library");
    CHECK(directory.createDirectory());
    const auto index = directory.getChildFile("Library.json");
    const auto file = [&](const char *name) {
        auto f = directory.getChildFile(name); CHECK(f.replaceWithText("x")); return f;
    };
    const auto a = file("Clean Head.nam"), b = file("Lead.nam"), c = file("4x12.wav");
    AssetLibrary library(index);
    using Kind = AssetLibrary::Kind;
    CHECK(library.entries(Kind::nam).empty());
    auto first = library.store(Kind::nam, a);
    CHECK(first && first->number == 1 && first->name == "Clean Head");
    CHECK(library.store(Kind::nam, b)->number == 2);
    CHECK(library.store(Kind::nam, a)->number == 1);     // Already there: same place.
    CHECK(library.store(Kind::ir, c)->number == 1);      // Its own list.
    CHECK(!library.store(Kind::ir, directory.getChildFile("none.wav"))); // No such file.
    // Another instance (another plug-in window) reads the same list.
    AssetLibrary again(index);
    auto nam = again.entries(Kind::nam);
    CHECK(nam.size() == 2 && nam[0].path == a.getFullPathName() && nam[1].name == "Lead");
    CHECK(again.find(Kind::ir, c.getFullPathName())->number == 1);
    CHECK(again.remove(Kind::nam, 1) && !again.remove(Kind::nam, 1));
    CHECK(library.entries(Kind::nam).size() == 1 && library.entries(Kind::ir).size() == 1);
    CHECK(library.store(Kind::nam, a)->number == 1);     // The free place is used again.
    CHECK(a.existsAsFile());                              // Removing an entry never touches the file.
    // A file that went away stays listed, shown as missing.
    CHECK(b.deleteFile());
    nam = library.entries(Kind::nam);
    CHECK(nam.size() == 2 && nam[0].exists() && !nam[1].exists());
    // An unreadable index lists nothing and is never overwritten: it may be a
    // whole library with one bad character.
    CHECK(index.replaceWithText("not json"));
    CHECK(library.entries(Kind::nam).empty());
    CHECK(!library.store(Kind::ir, c) && !library.remove(Kind::ir, 1));
    CHECK(index.loadFileAsString() == "not json");
    // Entries that are not absolute paths are left out.
    CHECK(index.replaceWithText(R"({"nam":[{"number":1,"name":"x","path":"relative.nam"}],"ir":[]})"));
    CHECK(library.entries(Kind::nam).empty());
    // The default index can be redirected (tests never touch the user's one).
    CHECK(ownLibraryIndex);
    const juce::String before = std::getenv("BESSEL_ASSET_LIBRARY");
    CHECK(setenv("BESSEL_ASSET_LIBRARY", index.getFullPathName().toRawUTF8(), 1) == 0);
    CHECK(AssetLibrary::defaultIndex() == index);
    CHECK(unsetenv("BESSEL_ASSET_LIBRARY") == 0);
    CHECK(AssetLibrary::defaultIndex() != index);
    CHECK(AssetLibrary::defaultIndex().getFullPathName().contains("/Library/Application Support/HANKEL DSP/BESSEL/"));
    CHECK(setenv("BESSEL_ASSET_LIBRARY", before.toRawUTF8(), 1) == 0);
    // The preset library folder is kept beside the lists, and keeps them.
    CHECK(library.presetLibrary().isEmpty());
    CHECK(index.replaceWithText("{}"));
    CHECK(library.store(Kind::ir, c)->number == 1);
    CHECK(!library.setPresetLibrary("relative/folder"));
    CHECK(library.setPresetLibrary(directory.getFullPathName()));
    CHECK(AssetLibrary(index).presetLibrary() == directory.getFullPathName());
    CHECK(library.entries(Kind::ir).size() == 1);
    directory.deleteRecursively();
}

// Picking another IR for a Cab module keeps the module: its identity, cell,
// settings, Scene values and automation stay; only the file changes.
BESSEL_TEST(editor_a_cab_module_takes_another_file_and_stays_itself, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    IrFile first, second;
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    BesselEditor editor(p);
    const auto step = [&] { waitEffects(p); settle(p); settle(p); editor.refreshFromProcessor(); };
    CHECK(editor.requestAddModule(2, "cab", first.path.string())); step();
    CHECK(editor.requestAddModule(4, "cab", first.path.string())); step();  // A second Cab: "cab2".
    CHECK(editor.requestAddModule(1, "delay.digital")); step();
    const auto node = [&](const char *id) {
        for (const auto &n : p.readEditorState().nodes) if (n.instanceId == id) return n;
        throw std::runtime_error(std::string("no node ") + id);
    };
    CHECK(node("cab2").assetPath == first.path.string());
    // A Cab has one setting so far, its bypass: off in Scene 1, on in Scene 2.
    CHECK(editor.requestScene(1)); step();
    CHECK(p.requestEditorParameter("cab2", "bypass", 1.f)); step();
    const auto slot = node("cab2").slot;
    auto token = p.readEditorState().editToken;
    CHECK(token && p.requestEditorModuleAsset("cab2", second.path.string(), *token)); step(); step();
    const auto after = node("cab2");
    CHECK(after.assetPath == second.path.string() && after.slot == slot && after.typeId == "cab.ir");
    CHECK(node("cab").assetPath == first.path.string());
    for (const auto &q : after.parameters)
        if (q.id == "bypass") CHECK(q.value == 1.f);              // Scene 2's value.
    CHECK(editor.requestScene(0)); step();
    for (const auto &q : node("cab2").parameters) if (q.id == "bypass") CHECK(q.value == 0.f);
    // Its host automation stays through another change of file.
    CHECK(p.requestEditorAutomation("cab2", "bypass", true)); step();
    token = p.readEditorState().editToken;
    CHECK(token && p.requestEditorModuleAsset("cab2", first.path.string(), *token)); step(); step();
    CHECK(node("cab2").assetPath == first.path.string());
    bool automated = false;
    for (auto *parameterObject : p.getParameters())
        automated = automated || parameterObject->getName(100).contains("Cab");
    CHECK(automated);
    // Only NAM and Cab modules take a file; a stale token is refused.
    token = p.readEditorState().editToken;
    CHECK(!p.requestEditorModuleAsset("delay", second.path.string(), *token));
    CHECK(!p.requestEditorModuleAsset("cab2", "", *token));
    NativeEditToken stale = *token; stale.requestId += 1;
    CHECK(!p.requestEditorModuleAsset("cab2", first.path.string(), stale));
    // A file that cannot be read keeps the current sound and file.
    token = p.readEditorState().editToken;
    CHECK(p.requestEditorModuleAsset("cab2", (second.directory / "missing.wav").string(), *token));
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(25);
    while (p.readEditorState().editorBusy && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    settle(p);
    CHECK(!p.lastError().empty());
    CHECK(node("cab2").assetPath == first.path.string());
    p.releaseResources();
}

// The preset library folder chosen last is remembered for this account and
// reopened by a new plug-in window that has none (a project does not record
// it). A refused preset load says why: busy now, or never for this rig.
PresetSlotToken state0Token(BesselProcessor &p) {
    const auto state = p.readEditorState();
    CHECK(state.bank && state.bank->slots[0]);
    return state.bank->slots[0]->token;
}
BESSEL_TEST(editor_reopens_the_preset_library_used_last, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto directory = juce::File::createTempFile("bessel-presets");
    CHECK(directory.createDirectory());
    const auto folder = directory.getChildFile("Library"), other = directory.getChildFile("Other");
    CHECK(folder.createDirectory() && other.createDirectory());
    const auto wait = [](BesselProcessor &p, BesselEditor &e) {
        for (int i = 0; i < 400 && (!p.readEditorState().bank || p.readEditorState().editorBusy); ++i) {
            e.refreshFromProcessor(); std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        waitEffects(p); e.refreshFromProcessor();
    };
    {
        BesselProcessor p; p.prepareToPlay(48000, 128);
        BesselEditor editor(p);
        editor.refreshFromProcessor();
        CHECK(!p.readEditorState().bank); // Nothing remembered yet.
        // A library opened without a choice in this window is not remembered.
        CHECK(p.requestEditorBank(other.getFullPathName().toStdString()));
        wait(p, editor);
        CHECK(AssetLibrary().presetLibrary().isEmpty());
        CHECK(editor.openLibrary(folder.getFullPathName()));
        for (int i = 0; i < 400 && p.readEditorState().bankRoot != folder.getFullPathName().toStdString(); ++i) {
            editor.refreshFromProcessor(); std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        wait(p, editor);
        CHECK(AssetLibrary().presetLibrary() == folder.getFullPathName());
        CHECK(p.requestEditorSavePreset(0, "Clean", {}, false)); waitEffects(p);
        // Busy now: refused, and says so.
        CHECK(p.requestEditorBank(folder.getFullPathName().toStdString()));
        std::string why; // The library job may already have finished.
        if (!p.requestEditorLoadPreset(0, state0Token(p), &why)) CHECK(juce::String(why).contains("busy"));
        waitEffects(p);
        p.releaseResources();
    }
    BesselProcessor p; p.prepareToPlay(48000, 128);
    BesselEditor editor(p);
    wait(p, editor);
    auto state = p.readEditorState();
    CHECK(state.bank && state.bankRoot == folder.getFullPathName().toStdString());
    CHECK(state.bank->slots[0] && state.bank->slots[0]->name == "Clean");
    // It loads into a rig with Scenes on.
    CHECK(editor.requestAddModule(0, "drive.overdrive")); waitEffects(p); settle(p);
    CHECK(p.requestEditorScene(1, *p.readEditorState().editToken)); waitEffects(p); settle(p);
    CHECK(p.requestEditorLoadPreset(0, p.readEditorState().bank->slots[0]->token));
    waitEffects(p); settle(p); settle(p);
    state = p.readEditorState();
    CHECK(state.activePresetSlot == 0u && state.activePresetName == "Clean");
    for (const auto &n : state.nodes) CHECK(n.instanceId != "drive");
    // A rig with a Stomp (not made in this editor) is never replaced; it says so.
    {
        RigPreset rig;
        rig.graph = {"stomp-rig", {{"in", "utility.input", 2}, {"g", "utility.gain", 2}, {"out", "utility.output", 2}},
                     {{"in", "out", "g", "in"}, {"g", "out", "out", "in"}}};
        rig.controls.baseValues = {{{"g", "gain"}, 1}};
        rig.controls.hostSlots = {{0, {"g", "gain"}, 0.53125f}};
        rig.controls.stomps = {{"mute", {{{"g", "bypass"}, 1}}, false}};
        auto bytes = encodeHostState(HostState{rig}); CHECK(bytes);
        p.setStateInformation(bytes.value->data(), static_cast<int>(bytes.value->size()));
        CHECK(p.lastError().empty());
        waitEffects(p); settle(p); settle(p);
        std::string why;
        const bool ok = p.requestEditorLoadPreset(0, p.readEditorState().bank->slots[0]->token, &why);
        CHECK(!ok);
        CHECK(juce::String(why).contains("not made in this editor"));
    }
    p.releaseResources();
    // A remembered folder that went away is not opened.
    CHECK(folder.deleteRecursively());
    {
        BesselProcessor again; again.prepareToPlay(48000, 128);
        BesselEditor shown(again);
        for (int i = 0; i < 20; ++i) shown.refreshFromProcessor();
        waitEffects(again);
        CHECK(!again.readEditorState().bank);
        again.releaseResources();
    }
    directory.deleteRecursively();
}

// Grid cables step 2, through the processor: cables are drawn and removed as
// undoable edits, the paths are summed, a module with several cables is
// removed or replaced keeping them, and a cable against the rules is refused
// with the reason. References follow from the wiring.
BESSEL_TEST(editor_cables_are_drawn_summed_undone_and_kept, "editor_effects") {
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    CHECK(insert(p, "utility.gain", "g", gridSlot(0, 1))); settle(p);
    CHECK(insert(p, "utility.gain", "gain", gridSlot(0, 3))); settle(p);
    CHECK(p.requestEditorParameter("gain", "gain", 2)); waitEffects(p);
    CHECK_NEAR(impulse(p)[0], 2, 1e-5);
    const auto edit = [&](EditorGraphEdit e) {
        const bool accepted = p.requestEditorGraphEdit(std::move(e), *p.readEditorState().editToken);
        if (accepted) { waitEffects(p); settle(p); }
        return accepted;
    };
    // gain (x2) also feeds a shunt in row B, column 3, which feeds gain2:
    // gain2 takes 2 + 2.
    CHECK(edit({Kind::connect, "gain", {}, gridSlot(1, 2), {}, {}}));
    auto state = p.readEditorState();
    CHECK(std::any_of(state.nodes.begin(), state.nodes.end(), [](const EditorNode &n) {
        return n.instanceId == "shunt" && n.typeId == "utility.shunt" && n.slot == gridSlot(1, 2);
    }));
    CHECK(edit({Kind::connect, "shunt", "gain2", -1, {}, {}}));
    CHECK_NEAR(impulse(p)[0], 4, 1e-5);
    // The shunt also goes straight to OUT (the output end): 4 + 2.
    CHECK(edit({Kind::connect, "shunt", "out", -1, {}, {}}));
    CHECK_NEAR(impulse(p)[0], 6, 1e-5);
    // Undo takes that cable away again; redo puts it back.
    CHECK(p.requestEditorUndo(false, *p.readEditorState().editToken)); waitEffects(p); settle(p);
    CHECK_NEAR(impulse(p)[0], 4, 1e-5);
    CHECK(p.requestEditorUndo(true, *p.readEditorState().editToken)); waitEffects(p); settle(p);
    CHECK_NEAR(impulse(p)[0], 6, 1e-5);
    CHECK(edit({Kind::disconnect, "shunt", "out", -1, {}, {}}));
    CHECK_NEAR(impulse(p)[0], 4, 1e-5);
    // Against the rules: gain2 back into gain on the same row (row A). Refused with the
    // reason, nothing changes.
    CHECK(!edit({Kind::connect, "gain2", "gain", -1, {}, {}}));
    CHECK(p.lastError().find("On one row") != std::string::npos);
    CHECK_NEAR(impulse(p)[0], 4, 1e-5);
    // Dragging gain2 left of its source on the same row is refused (signal runs left to
    // right along a row).
    CHECK(!edit({Kind::place, "gain2", {}, gridSlot(1, 1), {}, {}}));
    // Replacing gain (two cables out) keeps both cables: a unity gain in its
    // place gives 1 + 1.
    CHECK(edit({Kind::replace, "gain", {}, -1, "utility.gain", {}}));
    state = p.readEditorState();
    CHECK(std::none_of(state.nodes.begin(), state.nodes.end(), [](const EditorNode &n) { return n.instanceId == "gain"; }));
    CHECK_NEAR(impulse(p)[0], 2, 1e-5);
    // Removing it leaves a shunt carrying both paths: still 1 + 1.
    std::string replaced;
    for (const auto &n : p.readEditorState().nodes) if (n.slot == gridSlot(0, 1)) replaced = n.instanceId;
    CHECK(!replaced.empty());
    CHECK(edit({Kind::remove, replaced, {}, -1, {}, {}}));
    state = p.readEditorState();
    for (const auto &n : state.nodes) if (n.slot == gridSlot(0, 1)) CHECK(n.typeId == "utility.shunt");
    CHECK_NEAR(impulse(p)[0], 2, 1e-5);
    // A saved project keeps the cables and shunts.
    juce::MemoryBlock project; p.getStateInformation(project);
    BesselProcessor again;
    again.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
    again.prepareToPlay(48000, 128); CHECK(again.lastError().empty());
    CHECK_NEAR(impulse(again)[0], 2, 1e-5);
    again.releaseResources();
    p.releaseResources();
}

// Cables with the Cab picker and the level trims: the OUT level takes every
// cable into the output; the picker's remove keeps the Cab's cables (a shunt
// takes its place); a shunt is removed with its cables; a parallel path is
// drawn, not added as a Split / Merge. IR: a single 0.5 sample.
BESSEL_TEST(editor_cables_with_the_cab_picker_and_level_trims, "editor_effects") {
    IrFile ir;
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    CHECK(p.requestEditorAssets("", ir.path.string())); waitEffects(p); settle(p);
    CHECK_NEAR(impulse(p)[0], .5f, 1e-5);
    const auto edit = [&](EditorGraphEdit e) {
        const bool accepted = p.requestEditorGraphEdit(std::move(e), *p.readEditorState().editToken);
        if (accepted) { waitEffects(p); settle(p); }
        return accepted;
    };
    std::int32_t cab = -1;
    for (const auto &n : p.readEditorState().nodes) if (n.instanceId == "cab") cab = n.slot;
    CHECK(cab >= 0);
    // The Cab also feeds a shunt on row B, which goes to OUT: 0.5 + 0.5.
    CHECK(edit({Kind::connect, "cab", {}, gridSlot(1, gridColumn(cab) + 1), {}, {}}));
    CHECK(edit({Kind::connect, "shunt", "out", -1, {}, {}}));
    CHECK_NEAR(impulse(p)[0], 1, 1e-5);
    // The OUT level takes both cables (unity, so no change).
    CHECK(p.requestEditorOutputLevel(*p.readEditorState().editToken)); waitEffects(p); settle(p);
    CHECK(p.lastError().empty());
    auto state = p.readEditorState();
    CHECK(std::count_if(state.connections.begin(), state.connections.end(),
                        [](const Connection &c) { return c.destinationId == "out"; }) == 1);
    CHECK_NEAR(impulse(p)[0], 1, 1e-5);
    // No Split / Merge on a rig with drawn cables.
    CHECK(!edit({Kind::branch, "cab", {}, -1, {}, {}}));
    CHECK(p.lastError().find("cable") != std::string::npos);
    // The picker removes the Cab: a shunt keeps both its cables, 1 + 1.
    CHECK(p.requestEditorAssets("", "")); waitEffects(p); settle(p);
    state = p.readEditorState();
    CHECK(std::none_of(state.nodes.begin(), state.nodes.end(), [](const EditorNode &n) { return n.instanceId == "cab"; }));
    CHECK_NEAR(impulse(p)[0], 2, 1e-5);
    // Removing the row-B shunt takes its cables: one path left.
    CHECK(edit({Kind::remove, "shunt", {}, -1, {}, {}}));
    state = p.readEditorState();
    CHECK(std::none_of(state.nodes.begin(), state.nodes.end(), [](const EditorNode &n) { return n.instanceId == "shunt"; }));
    CHECK_NEAR(impulse(p)[0], 1, 1e-5);
    p.releaseResources();
}

// A blank preset (opened at an empty library position): the rig is replaced
// by the empty one as a preset recall would - no modules, no Scenes, no
// position bound - prepared or not. The input level stays where it is.
BESSEL_TEST(editor_blank_preset_replaces_the_rig, "editor_effects") {
    for (const bool prepared : {true, false}) {
        BesselProcessor p;
        if (prepared) { p.prepareToPlay(48000, 128); CHECK(p.lastError().empty()); }
        CHECK(insert(p, "utility.gain", "g")); if (prepared) settle(p);
        CHECK(p.requestEditorParameter("gain", "gain", 2)); waitEffects(p);
        CHECK(p.requestEditorScene(1, *p.readEditorState().editToken)); waitEffects(p); if (prepared) settle(p);
        p.getParameters()[0]->setValueNotifyingHost(.75f); // Input level away from 0 dB.
        if (prepared) settle(p);
        const auto level = p.readEditorState().requestedGain;
        CHECK(std::abs(level - 1) > .1f);
        CHECK(p.readEditorState().scenesEnabled);
        std::string why;
        CHECK(p.requestEditorBlankRig(&why));
        waitEffects(p); if (prepared) { settle(p); settle(p); }
        const auto state = p.readEditorState();
        CHECK(std::none_of(state.nodes.begin(), state.nodes.end(), [](const EditorNode &n) { return n.instanceId == "gain"; }));
        // As on the FM9: IN runs to OUT through a shunt in every cell of row A.
        for (std::int32_t column = 0; column < gridColumns; ++column)
            CHECK(std::any_of(state.nodes.begin(), state.nodes.end(), [&](const EditorNode &n) {
                return n.typeId == "utility.shunt" && n.slot == gridSlot(0, column);
            }));
        CHECK(!state.scenesEnabled && !state.activePresetSlot);
        CHECK_NEAR(state.requestedGain, level, 1e-5); // Kept.
        if (prepared) CHECK_NEAR(impulse(p)[0], level, 1e-4);
        // Undo has nothing from before the blank preset.
        CHECK(!state.canUndo);
        if (prepared) p.releaseResources();
    }
}

// Step 3: cables drawn with the + handles. Select a module, press its +,
// click the other end: an empty cell (a shunt goes there), a module or a
// marker. The same gesture over an existing cable removes it; Esc cancels.
// Cables across rows step in the gap just before their destination.
BESSEL_TEST(editor_plus_handles_draw_and_remove_cables, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    BesselEditor editor(p);
    const auto step = [&] { waitEffects(p); settle(p); settle(p); editor.refreshFromProcessor(); };
    CHECK(editor.requestAddModule(gridSlot(0, 1), "utility.gain")); step();
    CHECK(editor.requestAddModule(gridSlot(0, 3), "utility.gain")); step();
    CHECK(p.requestEditorParameter("gain", "gain", 2)); step();
    CHECK_NEAR(impulse(p)[0], 2, 1e-5);
    const auto child = [&](const juce::String &id) -> juce::Button & {
        for (auto *c : editor.getChildren())
            if (c->getComponentID() == id) return *dynamic_cast<juce::Button *>(c);
        throw std::runtime_error("no component " + id.toStdString());
    };
    // Waits without failing on the last refusal's message (checked below).
    const auto quiet = [&] {
        for (int i = 0; i < 25000 && p.readEditorState().editorBusy; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        settle(p); settle(p); editor.refreshFromProcessor();
    };
    const auto click = [&](const juce::String &id) { child(id).onClick(); quiet(); };
    click("module:gain");
    CHECK(child("cableOut").isVisible() && child("cableIn").isVisible());
    CHECK(editor.startCable(true) && editor.cableActive());
    CHECK(editor.finishCable({}, gridSlot(1, 2))); step(); // A shunt in row B, column 3.
    CHECK(!editor.cableActive());
    click("module:shunt");
    child("cableOut").onClick();
    CHECK(editor.cableActive());
    click("module:gain2"); // gain2 takes 2 + 2.
    CHECK_NEAR(impulse(p)[0], 4, 1e-5);
    CHECK(editor.cablesDrawn());
    // shunt -> gain2 steps from row B to row A in the gap before gain2.
    for (const auto &wire : editor.shownState().connections)
        if (wire.sourceId == "shunt" && wire.destinationId == "gain2") {
            const auto points = editor.wirePoints(wire);
            CHECK(points.size() == 4);
            CHECK(std::abs(points[1].x - (cellPoint(gridSlot(0, 3)).x - cellStep / 2)) < 1);
            CHECK(std::abs(points[1].y - cellPoint(gridSlot(1, 2)).y) < 1 && std::abs(points[2].y - cellTop) < 1);
        }
    // Again over the same cable: removed (the shunt keeps its input, 2 left).
    click("module:shunt");
    child("cableOut").onClick();
    click("module:gain2");
    CHECK_NEAR(impulse(p)[0], 2, 1e-5);
    // From IN into gain2: row A holds gain and row B a shunt carrying gain's
    // signal, so the run of shunts takes row C. gain2 takes 2 + 1.
    const auto shuntsOnRow = [&](std::int32_t row) {
        const auto nodes = p.readEditorState().nodes;
        return std::count_if(nodes.begin(), nodes.end(), [&](const EditorNode &n) {
            return n.typeId == "utility.shunt" && n.slot >= 0 && gridRow(n.slot) == row;
        });
    };
    click("module:gain2");
    child("cableIn").onClick();
    CHECK(editor.finishCable("in")); quiet();
    CHECK_NEAR(impulse(p)[0], 3, 1e-5);
    CHECK(shuntsOnRow(2) == 3);
    // The same gesture again takes the cable away with its shunts.
    click("module:gain2");
    child("cableIn").onClick();
    CHECK(editor.finishCable("in")); quiet();
    CHECK_NEAR(impulse(p)[0], 2, 1e-5);
    CHECK(shuntsOnRow(2) == 0);
    // Put shunt -> gain2 back (4), then IN also feeds the shunt along row B:
    // the shunt takes 2 + 1, gain2 takes 2 + 3.
    click("module:shunt");
    child("cableOut").onClick();
    click("module:gain2");
    CHECK_NEAR(impulse(p)[0], 4, 1e-5);
    click("module:shunt");
    child("cableIn").onClick();
    CHECK(editor.finishCable("in")); quiet();
    CHECK_NEAR(impulse(p)[0], 5, 1e-5);
    // Esc cancels; a cable into a module never starts at an empty cell.
    click("module:gain");
    CHECK(editor.startCable(true));
    CHECK(editor.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)) && !editor.cableActive());
    click("module:gain2");
    CHECK(editor.startCable(false));
    CHECK(!editor.finishCable({}, gridSlot(2, 0)));
    p.releaseResources();
}

// Cable mode through the editor's own mouse handling: an empty cell takes a
// shunt; anywhere in a module's cell (not only its circle) is that module;
// a click outside the grid cancels; a rig change (undo) ends cable mode, and
// a gesture begun on the old rig never edits the new one.
BESSEL_TEST(editor_cable_mode_follows_the_pointer_and_the_rig, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    BesselEditor editor(p);
    editor.setSize(1000, 760); // Design units are pixels.
    const auto quiet = [&] {
        for (int i = 0; i < 25000 && p.readEditorState().editorBusy; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        settle(p); settle(p); editor.refreshFromProcessor();
    };
    CHECK(editor.requestAddModule(gridSlot(0, 1), "utility.gain")); quiet();
    CHECK(editor.requestAddModule(gridSlot(0, 3), "utility.gain")); quiet();
    const auto child = [&](const juce::String &id) -> juce::Button & {
        for (auto *c : editor.getChildren())
            if (c->getComponentID() == id) return *dynamic_cast<juce::Button *>(c);
        throw std::runtime_error("no component " + id.toStdString());
    };
    const auto clickAt = [&](juce::Point<float> at) {
        const auto time = juce::Time::getCurrentTime();
        editor.mouseUp(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys{},
                                        1.f, 0.f, 0.f, 0.f, 0.f, &editor, &editor, time, at, time, 1, false));
        quiet();
    };
    const auto shunts = [&] {
        const auto nodes = p.readEditorState().nodes;
        return std::count_if(nodes.begin(), nodes.end(), [](const EditorNode &n) { return n.typeId == "utility.shunt"; });
    };
    // gain -> a shunt in row B, column 3 (a click on the empty cell).
    child("module:gain").onClick(); quiet();
    CHECK(editor.startCable(true));
    clickAt(cellPoint(gridSlot(1, 2)));
    CHECK(shunts() == 1 && !editor.cableActive());
    // shunt -> gain2, clicked off gain2's circle but in its cell (its input half: the
    // output half would join the shunt's output instead).
    child("module:shunt").onClick(); quiet();
    CHECK(editor.startCable(true));
    clickAt(cellPoint(gridSlot(0, 3)) + juce::Point<float>(-30, 28));
    {
        const auto wires = p.readEditorState().connections;
        CHECK(std::any_of(wires.begin(), wires.end(), [](const Connection &c) { return c.sourceId == "shunt" && c.destinationId == "gain2"; }));
    }
    // A click outside the grid cancels.
    child("module:gain").onClick(); quiet();
    CHECK(editor.startCable(true));
    clickAt({500, 700});
    CHECK(!editor.cableActive());
    // Undo while drawing: cable mode ends, and a later click on an empty
    // cell (which would have made a shunt) adds nothing.
    child("module:gain").onClick(); quiet();
    CHECK(editor.startCable(true));
    CHECK(editor.requestUndo(false)); quiet();
    CHECK(!editor.cableActive());
    const auto before = shunts();
    clickAt(cellPoint(gridSlot(2, 4)));
    CHECK(shunts() == before);
    p.releaseResources();
}

// The FM9 way of building a rig: a module placed on an empty cell off the
// wires has no cable; drawing from a module's output to it fills the empty
// cells between with shunts (only across columns, so every segment is
// horizontal or vertical); the same gesture again removes the run. On a
// blank preset a shunt takes a module by Replace, keeping its cables.
BESSEL_TEST(editor_cables_fill_shunts_and_modules_start_unconnected, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    BesselEditor editor(p);
    const auto step = [&] { waitEffects(p); settle(p); settle(p); editor.refreshFromProcessor(); };
    const auto shunts = [&] {
        const auto nodes = p.readEditorState().nodes;
        return std::count_if(nodes.begin(), nodes.end(), [](const EditorNode &n) { return n.typeId == "utility.shunt"; });
    };
    CHECK(editor.requestAddModule(gridSlot(0, 1), "utility.gain")); step(); // On the IN -> OUT wire.
    CHECK(p.requestEditorParameter("gain", "gain", 2)); step();
    CHECK_NEAR(impulse(p)[0], 2, 1e-5);
    // Below and to the right of it, off every wire: no cable, same sound.
    CHECK(editor.requestAddModule(gridSlot(1, 3), "utility.gain")); step();
    {
        const auto shown = p.readEditorState();
        CHECK(shownNode(shown, "gain2").slot == gridSlot(1, 3));
        CHECK(std::none_of(shown.connections.begin(), shown.connections.end(), [](const Connection &c) {
            return c.sourceId == "gain2" || c.destinationId == "gain2";
        }));
    }
    CHECK(p.requestEditorParameter("gain2", "gain", 3)); step();
    CHECK_NEAR(impulse(p)[0], 2, 1e-5);
    // gain's output to gain2's input: one shunt in the empty cell between.
    CHECK(editor.requestGraphEdit({EditorGraphEdit::Kind::connect, "gain", "gain2", -1, {}, {}})); step();
    CHECK(shunts() == 1);
    // gain2's output to OUT: shunts across the rest of row B. 2 + 2 * 3.
    CHECK(editor.requestGraphEdit({EditorGraphEdit::Kind::connect, "gain2", "out", -1, {}, {}})); step();
    CHECK(shunts() == 1 + (gridColumns - 4));
    CHECK_NEAR(impulse(p)[0], 8, 1e-5);
    for (const auto &wire : editor.shownState().connections) {
        const auto points = editor.wirePoints(wire);
        for (std::size_t i = 1; i < points.size(); ++i)
            CHECK(points[i - 1].x == points[i].x || points[i - 1].y == points[i].y);
    }
    // The same gesture again: the cable and its shunt go.
    CHECK(editor.requestGraphEdit({EditorGraphEdit::Kind::connect, "gain", "gain2", -1, {}, {}})); step();
    CHECK(shunts() == gridColumns - 4);
    CHECK_NEAR(impulse(p)[0], 2, 1e-5);
    // With the output level in place (OUT clicked once), an off-wire add is
    // still placed with no cable, an IR cab too.
    CHECK(p.requestEditorOutputLevel(*p.readEditorState().editToken)); step();
    IrFile ir;
    CHECK(editor.requestAddModule(gridSlot(3, 8), "cab", ir.path.string())); step();
    {
        const auto shown = p.readEditorState();
        const auto cab = std::find_if(shown.nodes.begin(), shown.nodes.end(), [](const EditorNode &n) {
            return n.typeId == "cab.ir" && n.slot == gridSlot(3, 8);
        });
        CHECK(cab != shown.nodes.end());
    }
    // Back to an earlier column on another row: one cable, drawn out to the right, along the
    // lane between the two rows and in from the left.
    CHECK(editor.requestGraphEdit({EditorGraphEdit::Kind::connect, "gain2", "gain", -1, {}, {}})); step();
    {
        const auto wires = editor.shownState().connections;
        const auto back = std::find_if(wires.begin(), wires.end(), [](const Connection &c) {
            return c.sourceId == "gain2" && c.destinationId == "gain";
        });
        CHECK(back != wires.end());
        const auto points = editor.wirePoints(*back);
        CHECK(points.size() == 6);
        if (points.size() == 6) {
            CHECK(points[1].x > points[0].x && points[4].x < points[5].x);
            CHECK(points[2].y > points[5].y && points[2].y < points[0].y); // Between rows A and B.
            for (std::size_t i = 1; i < points.size(); ++i)
                CHECK(points[i - 1].x == points[i].x || points[i - 1].y == points[i].y);
        }
    }
    // Now gain is fed by gain2: gain's output into gain2 would loop, and is refused.
    CHECK(!editor.requestGraphEdit({EditorGraphEdit::Kind::connect, "gain", "gain2", -1, {}, {}}));
    // Blank preset: Replace on a shunt of row A puts a module on the path.
    std::string why;
    CHECK(p.requestEditorBlankRig(&why)); step();
    std::string middle;
    for (const auto &n : p.readEditorState().nodes)
        if (n.typeId == "utility.shunt" && n.slot == gridSlot(0, 5)) middle = n.instanceId;
    CHECK(!middle.empty());
    CHECK(editor.requestReplaceModule(middle, "utility.gain")); step();
    {
        const auto shown = p.readEditorState();
        const auto added = std::find_if(shown.nodes.begin(), shown.nodes.end(), [](const EditorNode &n) {
            return n.typeId == "utility.gain" && n.slot == gridSlot(0, 5);
        });
        CHECK(added != shown.nodes.end());
        CHECK(p.requestEditorParameter(added->instanceId, "gain", 4)); step();
    }
    CHECK_NEAR(impulse(p)[0] / p.readEditorState().requestedGain, 4, 1e-4);
    p.releaseResources();
}

// IN1-4 / OUT1-4 beside the grid rows. In a plug-in IN2 is the side-chain
// input: a cable from it adds its endpoint and level trim, the side chain is
// heard through it, and removing the cable takes them away again. The other
// pairs carry no audio here: no new cable reaches them, but a rig that uses
// them (made where they exist) still opens, with the main sound unchanged.
BESSEL_TEST(editor_extra_inputs_and_outputs_follow_the_rows, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    {
        auto buses = p.getBusesLayout();
        buses.inputBuses.set(1, juce::AudioChannelSet::stereo());
        CHECK(p.setBusesLayout(buses));
    }
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    // Main channels 0-1 carry `main`, the side chain (2-3) carries `side`.
    const auto run = [&](float main, float side) {
        juce::AudioBuffer<float> audio(4, 128); juce::MidiBuffer midi;
        for (int block = 0; block < 6; ++block) { audio.clear(); p.processBlock(audio, midi); }
        audio.clear();
        for (int c = 0; c < 4; ++c) audio.setSample(c, 0, c < 2 ? main : side);
        p.processBlock(audio, midi);
        return audio.getSample(0, 0);
    };
    const auto step = [&] {
        for (int i = 0; i < 400 && p.readEditorState().editorBusy; ++i) {
            run(0, 0);
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        for (int i = 0; i < 3; ++i) run(0, 0);
    };
    BesselEditor editor(p);
    auto state = p.readEditorState();
    CHECK(state.inputs[0].available && state.outputs[0].available && state.inputs[1].available);
    CHECK(!state.inputs[2].available && !state.outputs[1].available);
    CHECK(state.inputs[1].endpointId.empty());
    CHECK_NEAR(run(1, 1), 1, 1e-5); // The side chain is not heard yet.
    // A module in row B, off every wire; IN2 -> it -> OUT.
    CHECK(editor.requestAddModule(gridSlot(1, 3), "utility.gain")); step();
    CHECK(p.requestEditorParameter("gain", "gain", 2)); step();
    CHECK(editor.requestGraphEdit({EditorGraphEdit::Kind::connect, "in2", "gain", -1, {}, {}})); step();
    state = p.readEditorState();
    CHECK(state.inputs[1].endpointId == "in2" && state.inputs[1].levelId == "level_in2");
    CHECK(editor.requestGraphEdit({EditorGraphEdit::Kind::connect, "gain", "out", -1, {}, {}})); step();
    CHECK_NEAR(run(1, 0), 1, 1e-5);
    CHECK_NEAR(run(0, .5f), 1, 1e-5);   // Side chain x 2 into OUT1.
    CHECK_NEAR(run(1, .25f), 1.5, 1e-5); // Summed with the main path.
    // IN2's own level.
    CHECK(p.requestEditorParameter("level_in2", "gain", .5f)); step();
    CHECK_NEAR(run(0, .5f), .5, 1e-5);
    // IN2's cable runs along row B, straight lines only, and starts at its marker.
    editor.refreshFromProcessor();
    for (const auto &wire : editor.shownState().connections) {
        const auto points = editor.wirePoints(wire);
        for (std::size_t i = 1; i < points.size(); ++i)
            CHECK(points[i - 1].x == points[i].x || points[i - 1].y == points[i].y);
        if (wire.sourceId == "level_in2")
            CHECK(!points.empty() && points.front() == juce::Point<float>(46, BesselEditor::gridTop + BesselEditor::gridStepY));
    }
    // Saved and restored with the project.
    {
        juce::MemoryBlock saved;
        p.getStateInformation(saved);
        BesselProcessor again;
        auto buses = again.getBusesLayout();
        buses.inputBuses.set(1, juce::AudioChannelSet::stereo());
        CHECK(again.setBusesLayout(buses));
        again.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        again.prepareToPlay(48000, 128); CHECK(again.lastError().empty());
        CHECK(again.readEditorState().inputs[1].endpointId == "in2");
        again.releaseResources();
    }
    // No cable to a pair that carries no audio here.
    CHECK(!editor.requestGraphEdit({EditorGraphEdit::Kind::connect, "gain", "out2", -1, {}, {}}));
    CHECK(!editor.requestGraphEdit({EditorGraphEdit::Kind::connect, "in3", "gain", -1, {}, {}}));
    // The same gesture again removes the cable; IN2 goes with it.
    CHECK(editor.requestGraphEdit({EditorGraphEdit::Kind::connect, "in2", "gain", -1, {}, {}})); step();
    state = p.readEditorState();
    CHECK(state.inputs[1].endpointId.empty() && state.supportedGain);
    for (const auto &n : state.nodes) CHECK(n.instanceId != "level_in2");
    CHECK_NEAR(run(1, 1), 1, 1e-5);
    // A rig using OUT2 and IN3 (as Standalone may) opens: OUT1 sounds as before.
    {
        auto applied = p.readAppliedState(); CHECK(applied);
        auto rig = applied->committed;
        NodeSpec out2{"out2", "utility.output", 2}; out2.interfaceChannel = 2;
        NodeSpec in3{"in3", "utility.input", 2}; in3.interfaceChannel = 4;
        rig.graph.nodes.push_back(out2);
        rig.graph.nodes.push_back(in3);
        rig.graph.connections.push_back({"in3", "out", "out2", "in", PortKind::audio});
        rig.graph.connections.push_back({"g", "out", "out2", "in", PortKind::audio});
        if (!rig.modules.empty()) {
            rig.modules.push_back({"out2", "utility.output"});
            rig.modules.push_back({"in3", "utility.input"});
        }
        auto bytes = encodeHostState(HostState{rig}); CHECK(bytes);
        p.setStateInformation(bytes.value->data(), static_cast<int>(bytes.value->size()));
        step();
        CHECK(p.lastError().empty());
        state = p.readEditorState();
        CHECK(state.supportedGain);
        CHECK(state.outputs[1].endpointId == "out2" && !state.outputs[1].available);
        CHECK(state.inputs[2].endpointId == "in3");
        CHECK_NEAR(run(1, 0), 1, 1e-5);
        // Its IN3 came without a level trim: a cable from it gets one first.
        CHECK(editor.requestGraphEdit({EditorGraphEdit::Kind::connect, "in3", "gain", -1, {}, {}})); step();
        state = p.readEditorState();
        CHECK(p.lastError().empty() && state.inputs[2].levelId == "level_in3");
        CHECK(state.outputs[1].endpointId == "out2"); // Still fed by IN3's trim and g.
    }
    // Without the side chain enabled, a rig using IN2 still prepares (silent).
    {
        auto applied = p.readAppliedState(); CHECK(applied);
        p.releaseResources();
        auto buses = p.getBusesLayout();
        buses.inputBuses.set(1, juce::AudioChannelSet::disabled());
        CHECK(p.setBusesLayout(buses));
        auto rig = applied->committed;
        NodeSpec in2{"in2", "utility.input", 2}; in2.interfaceChannel = 2;
        rig.graph.nodes.push_back(in2);
        rig.graph.connections.push_back({"in2", "out", "out", "in", PortKind::audio});
        if (!rig.modules.empty()) rig.modules.push_back({"in2", "utility.input"});
        auto bytes = encodeHostState(HostState{rig}); CHECK(bytes);
        p.setStateInformation(bytes.value->data(), static_cast<int>(bytes.value->size()));
        p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
        juce::AudioBuffer<float> audio(2, 128); juce::MidiBuffer midi;
        for (int block = 0; block < 8; ++block) { audio.clear(); p.processBlock(audio, midi); }
        audio.clear(); audio.setSample(0, 0, 1); audio.setSample(1, 0, 1);
        p.processBlock(audio, midi);
        CHECK_NEAR(audio.getSample(0, 0), 1, 1e-5);
    }
    p.releaseResources();
}

// A count (Chorus voices) is a stepped knob of whole numbers.
BESSEL_TEST(editor_chorus_voices_is_a_stepped_knob, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    BesselEditor editor(p);
    CHECK(insert(p, "modulation.chorus", "g"));
    impulse(p);
    const auto find = [&](const juce::String &id) -> juce::Component * {
        for (auto *child : editor.getChildren()) if (child->getComponentID() == id) return child;
        return nullptr;
    };
    editor.refreshFromProcessor();
    dynamic_cast<juce::Button *>(find("module:chorus"))->onClick(); editor.refreshFromProcessor();
    auto *voices = dynamic_cast<juce::Slider *>(find("param:voices"));
    CHECK(voices && voices->isVisible() && voices->getInterval() == 1);
    CHECK(voices->getMinimum() == 1 && voices->getMaximum() == 4 && voices->getValue() == 2);
    voices->setValue(3, juce::sendNotificationSync); impulse(p);
    CHECK(shownValue(p, "chorus", "voices") == 3);
    p.releaseResources();
}

// 01 Input: the IN marker shows its level and, beside it, the input
// endpoint's Channel and Threshold, sent to the endpoint like any module
// parameter. Reference: Left takes the left channel to both sides.
BESSEL_TEST(editor_input_marker_sets_channel_mode_and_threshold, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    BesselEditor editor(p);
    const auto find = [&](const juce::String &id) -> juce::Component * {
        for (auto *child : editor.getChildren()) if (child->getComponentID() == id) return child;
        return nullptr;
    };
    const auto step = [&] { waitEffects(p); settle(p); settle(p); editor.refreshFromProcessor(); };
    const auto play = [&] {
        juce::AudioBuffer<float> audio(2, 128); juce::MidiBuffer midi;
        for (int block = 0; block < 3; ++block) {
            std::fill_n(audio.getWritePointer(0), 128, .5f);
            std::fill_n(audio.getWritePointer(1), 128, -.25f);
            p.processBlock(audio, midi);
        }
        return std::pair{audio.getSample(0, 127), audio.getSample(1, 127)};
    };
    step();
    auto *in = dynamic_cast<juce::Button *>(find("moduleGain"));
    CHECK(in && in->getToggleState());
    auto *channel = dynamic_cast<juce::Slider *>(find("param:channel"));
    auto *threshold = dynamic_cast<juce::Slider *>(find("param:threshold"));
    CHECK(channel && threshold && channel->isVisible() && threshold->isVisible());
    CHECK(find("gain")->isVisible()); // The level stays beside them.
    CHECK(!channel->getBounds().intersects(find("gain")->getBounds()));
    CHECK(channel->getValue() == 3 && channel->getTextFromValue(3) == "Stereo");
    CHECK(channel->getTextFromValue(0) == "Left");
    CHECK(threshold->getMinimum() == -90 && threshold->getMaximum() == -20 && threshold->getValue() == -90);
    auto [left, right] = play();
    CHECK_NEAR(left, .5f, 1e-6); CHECK_NEAR(right, -.25f, 1e-6);
    channel->setValue(0, juce::sendNotificationSync); step();
    std::tie(left, right) = play();
    CHECK_NEAR(left, .5f, 1e-6); CHECK_NEAR(right, .5f, 1e-6);
    const auto marker = p.readEditorState().inputs[0];
    CHECK(marker.endpointId == "in" && marker.parameters.size() == 2);
    CHECK(marker.parameters[0].id == "channel" && marker.parameters[0].value == 0);
    // The output marker has no such controls.
    p.releaseResources();
}

// The endpoint's values are saved with the project and restored, shown at the
// marker even while the host sends no audio, and heard once it does; Channel
// can be assigned to a host slot like any module parameter.
BESSEL_TEST(editor_input_channel_and_threshold_survive_save_and_restore, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    CHECK(insert(p, "delay.digital", "g")); // An edited rig (the built-in one keeps slot 001 only).
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    settle(p);
    CHECK(p.requestEditorParameter("in", "channel", 0)); settle(p);
    CHECK(p.requestEditorParameter("in", "threshold", -40)); settle(p);
    const auto value = [](const EditorState &state, std::string_view id) {
        for (const auto &parameter : state.inputs[0].parameters) if (parameter.id == id) return parameter.value;
        CHECK(false); return 0.f;
    };
    CHECK(value(p.readEditorState(), "channel") == 0 && value(p.readEditorState(), "threshold") == -40);
    // Each Scene keeps its own Channel.
    CHECK(scene(p, 0));
    CHECK(scene(p, 1));
    CHECK(p.requestEditorParameter("in", "channel", 1)); settle(p);
    CHECK(value(p.readEditorState(), "channel") == 1);
    CHECK(scene(p, 0));
    CHECK(value(p.readEditorState(), "channel") == 0);
    CHECK(p.requestEditorAutomation("in", "channel", true));
    std::int32_t slot = -1;
    for (int i = 0; i < 20 && slot < 0; ++i) {
        settle(p);
        const auto state = p.readEditorState();
        for (const auto &parameter : state.inputs[0].parameters)
            if (parameter.id == "channel") slot = parameter.hostSlot;
    }
    CHECK(slot > 0);
    CHECK(value(p.readEditorState(), "channel") == 0); // Assigning keeps the value.
    p.getParameters()[static_cast<std::size_t>(slot)]->setValue(0); // Host drives it: Left.
    settle(p);
    CHECK(value(p.readEditorState(), "channel") == 0);
    juce::MemoryBlock saved;
    p.getStateInformation(saved);
    p.releaseResources();
    // Restored and never sent audio.
    BesselProcessor q;
    q.prepareToPlay(48000, 128); CHECK(q.lastError().empty());
    q.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(q.lastError().empty());
    const auto waiting = q.readEditorState();
    CHECK(value(waiting, "channel") == 0 && value(waiting, "threshold") == -40);
    juce::MemoryBlock again;
    q.getStateInformation(again);
    BesselProcessor r;
    r.setStateInformation(again.getData(), static_cast<int>(again.getSize()));
    CHECK(value(r.readEditorState(), "channel") == 0 && value(r.readEditorState(), "threshold") == -40);
    // Then audio: Left to both sides, loud enough to pass the gate.
    juce::AudioBuffer<float> audio(2, 128); juce::MidiBuffer midi;
    for (int block = 0; block < 6; ++block) {
        std::fill_n(audio.getWritePointer(0), 128, .5f);
        std::fill_n(audio.getWritePointer(1), 128, -.25f);
        q.processBlock(audio, midi);
    }
    CHECK_NEAR(audio.getSample(0, 127), .5f, 1e-6);
    CHECK_NEAR(audio.getSample(1, 127), .5f, 1e-6);
    q.releaseResources();
}

// The Control Map from the processor's side. MIDI CC 11 on channel 1 is mapped
// to Delay Mix (0-100 %): CC value v sets Mix to v / 127 x 100 once it has
// picked the stored value up (pickup, as the manual's takeover table says).
namespace {
void sendCc(BesselProcessor &p, int channel, int controller, int value, int blocks = 2) {
    juce::AudioBuffer<float> audio(2, 128);
    for (int block = 0; block < blocks; ++block) {
        juce::MidiBuffer midi;
        if (block == 0) midi.addEvent(juce::MidiMessage::controllerEvent(channel, controller, value), 0);
        audio.clear();
        p.processBlock(audio, midi);
        p.readEditorState();
    }
}
bool midiMap(BesselProcessor &p, const char *instance, const char *parameter, std::uint32_t channel,
             std::uint32_t controller) {
    const auto shown = p.readEditorState();
    if (!shown.editToken || !p.requestEditorMidiMap(instance, parameter, channel, controller, *shown.editToken))
        return false;
    waitEffects(p); settle(p); settle(p);
    return true;
}
const EditorParameter &shownParameter(const EditorState &state, std::string_view node, std::string_view id) {
    for (const auto &parameter : shownNode(state, node).parameters) if (parameter.id == id) return parameter;
    CHECK(false); return state.nodes.front().parameters.front();
}
}
BESSEL_TEST(processor_midi_cc_moves_a_mapped_parameter, "editor_effects") {
    BesselProcessor p(BesselProcessor::Interfaces::plugin, true);
    CHECK(p.acceptsMidi());
    CHECK(insert(p, "delay.digital", "g"));
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    settle(p);
    setDelay(p, 2, 0, .2f); settle(p); // Mix 20 %.
    CHECK(p.lastMidiCc() == 0);
    // Learn sees each CC: channel and controller, with a count that moves on.
    sendCc(p, 1, 11, 0);
    const auto heard = p.lastMidiCc();
    CHECK((heard & 0xffffffffu) == midiCcKey(1, 11) && (heard >> 32) == 1);
    CHECK(midiMap(p, "delay", "mix", 1, 11));
    auto state = p.readEditorState();
    CHECK(state.canUndo);
    CHECK(shownParameter(state, "delay", "mix").midiChannel == 1 &&
          shownParameter(state, "delay", "mix").midiController == 11);
    CHECK(!shownParameter(state, "delay", "mix").midiOwns);
    sendCc(p, 1, 11, 10);  // 7.9 %: below the stored 20 %, waiting.
    CHECK_NEAR(shownValue(p, "delay", "mix"), 20, 1e-4);
    sendCc(p, 1, 11, 64);  // 50.4 %: crossed 20 %, takes over.
    state = p.readEditorState();
    CHECK(shownParameter(state, "delay", "mix").midiOwns);
    CHECK_NEAR(shownParameter(state, "delay", "mix").value, 64.f / 127 * 100, 1e-3);
    CHECK_NEAR(impulse(p)[96], 64.f / 127, 1e-4); // The echo at 2 ms is at the new Mix.
    sendCc(p, 2, 11, 127);  // Another channel: not this map.
    CHECK_NEAR(shownParameter(p.readEditorState(), "delay", "mix").value, 64.f / 127 * 100, 1e-3);
    // Turning the knob takes Mix back from the CC: it stays at 80 % until the
    // CC reaches 80 % again (pickup), then follows it.
    CHECK(p.requestEditorParameter("delay", "mix", 80)); settle(p);
    state = p.readEditorState();
    CHECK(!shownParameter(state, "delay", "mix").midiOwns);
    CHECK_NEAR(shownParameter(state, "delay", "mix").value, 80, 1e-4);
    sendCc(p, 1, 11, 70); // 55 %: below 80, coming from 50: no crossing.
    CHECK_NEAR(shownValue(p, "delay", "mix"), 80, 1e-4);
    sendCc(p, 1, 11, 127); // Crossed 80.
    CHECK_NEAR(shownValue(p, "delay", "mix"), 100, 1e-3);
    sendCc(p, 1, 11, 64);
    // A long SysEx in the same buffer as a CC: the CC still applies; Bank
    // Select and channel-mode CCs are no controls (Learn does not see them).
    {
        juce::AudioBuffer<float> audio(2, 128);
        juce::MidiBuffer midi;
        std::array<std::uint8_t, 24> sysex{};
        sysex.fill(0x11);
        midi.addEvent(juce::MidiMessage::createSysExMessage(sysex.data(), static_cast<int>(sysex.size())), 0);
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 11, 127), 1);
        const auto before = p.lastMidiCc() >> 32;
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 0, 5), 2);
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 121, 0), 3);
        p.processBlock(audio, midi);
        settle(p);
        CHECK((p.lastMidiCc() >> 32) == before + 1); // Only CC 11 counted.
        CHECK_NEAR(shownValue(p, "delay", "mix"), 100, 1e-3);
    }
    sendCc(p, 1, 11, 64);
    // Saved and restored with the project, shown before any audio.
    juce::MemoryBlock project; p.getStateInformation(project);
    BesselProcessor restored(BesselProcessor::Interfaces::plugin, true);
    restored.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
    CHECK(restored.lastError().empty());
    CHECK(shownParameter(restored.readEditorState(), "delay", "mix").midiController == 11);
    // A preset saved to the library keeps its map; recalling it brings the map back.
    {
        EffectsBank bank;
        CHECK(p.requestEditorBank((bank.root / "library").string())); waitEffects(p);
        CHECK(p.requestEditorSavePreset(4, "Mapped", {}, false)); waitEffects(p);
        const auto saved = PresetBank(bank.root / "library").readSlot(4); CHECK(saved);
        CHECK(saved.value->preset.controls.bindings.size() == 1);
        BesselProcessor recalled(BesselProcessor::Interfaces::plugin, true);
        CHECK(recalled.requestEditorBank((bank.root / "library").string())); waitEffects(recalled);
        CHECK(recalled.requestEditorLoadPreset(4, saved.value->token)); waitEffects(recalled);
        CHECK(recalled.lastError().empty());
        CHECK(shownParameter(recalled.readEditorState(), "delay", "mix").midiController == 11);
    }
    // Undo takes the map away again; removing the map gives Mix its stored value back.
    const auto shown = p.readEditorState();
    CHECK(p.requestEditorUndo(false, *shown.editToken)); waitEffects(p); settle(p); settle(p);
    CHECK(shownParameter(p.readEditorState(), "delay", "mix").midiChannel == -1);
    CHECK_NEAR(shownValue(p, "delay", "mix"), 80, 1e-4); // The knob's 80 % (stored above).
    sendCc(p, 1, 11, 127);
    CHECK_NEAR(shownValue(p, "delay", "mix"), 80, 1e-4);
    // Mapped again, then the module goes: its map goes with it and the rig still plays.
    CHECK(midiMap(p, "delay", "mix", 1, 11));
    const auto again = p.readEditorState();
    CHECK(p.requestEditorGraphEdit({Kind::remove, "delay", {}, -1, {}, {}}, *again.editToken));
    waitEffects(p); settle(p);
    CHECK(p.lastError().empty());
    const auto removed = p.readEditorState();
    CHECK(std::none_of(removed.nodes.begin(), removed.nodes.end(),
                       [](const EditorNode &n) { return n.instanceId == "delay"; }));
    // Removing a map that is not there, or a parameter that is not there: nothing to do / refused.
    const auto now = p.readEditorState();
    CHECK(p.requestEditorMidiMap("g", "gain", 1, 11, *now.editToken) == false);
    CHECK(!p.requestEditorMidiMap("nope", "mix", 1, 11, *now.editToken));
    CHECK(!p.requestEditorMidiMap("level", "gain", 17, 1, *now.editToken));
    p.releaseResources();
}
BESSEL_TEST(processor_without_midi_input_ignores_cc, "editor_effects") {
    BesselProcessor p; // The aufx AU: no MIDI.
    CHECK(!p.acceptsMidi());
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    sendCc(p, 1, 11, 64);
    CHECK(p.lastMidiCc() == 0);
    p.releaseResources();
}

// MIDI Learn and the Control Map in the editor: M beside a knob waits for the
// next CC and maps it; clicking M again or Esc cancels and keeps what was
// there; a mapped M removes its map; MIDI lists the maps with Remove.
BESSEL_TEST(editor_midi_learn_and_control_map, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p(BesselProcessor::Interfaces::plugin, true);
    CHECK(insert(p, "delay.digital", "g"));
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    settle(p);
    BesselEditor editor(p);
    const auto find = [&](const juce::String &id) -> juce::Component * {
        std::function<juce::Component *(juce::Component &)> search = [&](juce::Component &root) -> juce::Component * {
            if (root.getComponentID() == id) return &root;
            for (auto *child : root.getChildren()) if (auto *found = search(*child)) return found;
            return nullptr;
        };
        return search(editor);
    };
    const auto step = [&] { waitEffects(p); settle(p); settle(p); editor.refreshFromProcessor(); };
    editor.refreshFromProcessor();
    dynamic_cast<juce::Button *>(find("module:delay"))->onClick();
    editor.refreshFromProcessor();
    auto *learn = dynamic_cast<juce::TextButton *>(find("learn:mix"));
    CHECK(learn && learn->isVisible() && learn->getButtonText() == "M" && !learn->getToggleState());
    // Learn, then cancel: no map.
    learn->onClick(); editor.refreshFromProcessor();
    CHECK(learn->getButtonText() == "..." && learn->getToggleState());
    CHECK(editor.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    sendCc(p, 1, 7, 100); step();
    CHECK(shownParameter(p.readEditorState(), "delay", "mix").midiChannel == -1);
    // Learn, move CC 7 on channel 3: mapped.
    learn->onClick(); editor.refreshFromProcessor();
    sendCc(p, 3, 7, 0);
    editor.refreshFromProcessor(); step();
    const auto mix = shownParameter(p.readEditorState(), "delay", "mix");
    CHECK(mix.midiChannel == 3 && mix.midiController == 7);
    CHECK(learn->getButtonText() == "M7" && learn->getToggleState());
    // Learning another knob and cancelling leaves this map as it is.
    auto *timeLearn = dynamic_cast<juce::TextButton *>(find("learn:time"));
    CHECK(timeLearn);
    timeLearn->onClick(); editor.refreshFromProcessor();
    CHECK(timeLearn->getButtonText() == "...");
    CHECK(editor.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    sendCc(p, 3, 9, 50); step();
    CHECK(shownParameter(p.readEditorState(), "delay", "time").midiChannel == -1);
    CHECK(shownParameter(p.readEditorState(), "delay", "mix").midiController == 7);
    // The Control Map lists it; its takeover can be changed; Remove takes it away.
    dynamic_cast<juce::Button *>(find("midi"))->onClick();
    CHECK(find("controlMap")->isVisible());
    auto *takeover = dynamic_cast<juce::ComboBox *>(find("takeover:delay:mix"));
    CHECK(takeover && takeover->getSelectedId() == static_cast<int>(TakeoverPolicy::pickup) + 1);
    CHECK(takeover->getText() == "Pickup");
    takeover->setSelectedId(static_cast<int>(TakeoverPolicy::immediate) + 1, juce::sendNotificationSync); step();
    CHECK(shownParameter(p.readEditorState(), "delay", "mix").midiTakeover == TakeoverPolicy::immediate);
    CHECK(shownParameter(p.readEditorState(), "delay", "mix").midiController == 7);
    sendCc(p, 3, 7, 127); step(); // Immediate: the knob jumps to the control.
    CHECK_NEAR(shownValue(p, "delay", "mix"), 100, 1e-3);
    // Min, Max and Curve: the whole range and straight at first; typed values go in on Return
    // (Min above Max reverses the control); refused text gives way to the applied range.
    auto *low = dynamic_cast<juce::TextEditor *>(find("mapMin:delay:mix"));
    auto *high = dynamic_cast<juce::TextEditor *>(find("mapMax:delay:mix"));
    auto *curve = dynamic_cast<juce::TextEditor *>(find("mapCurve:delay:mix"));
    CHECK(low && high && curve && low->isEnabled());
    CHECK(low->getText() == "0" && high->getText() == "100" && curve->getText() == "1");
    const auto type = [&](juce::TextEditor *field, const juce::String &text) {
        field->setText(text, false);
        field->onReturnKey();
        step();
    };
    type(low, "80");
    type(high, "20");
    type(curve, "2");
    auto ranged = shownParameter(p.readEditorState(), "delay", "mix");
    CHECK(ranged.midiMinimum == 80 && ranged.midiMaximum == 20 && ranged.midiCurve == 2);
    CHECK(ranged.midiController == 7 && ranged.midiTakeover == TakeoverPolicy::immediate);
    CHECK(low->getText() == "80" && high->getText() == "20" && curve->getText() == "2");
    sendCc(p, 3, 7, 127); step();
    CHECK_NEAR(shownValue(p, "delay", "mix"), 20, 1e-3);
    sendCc(p, 3, 7, 0); step();
    CHECK_NEAR(shownValue(p, "delay", "mix"), 80, 1e-3);
    type(curve, "abc"); // Not a number.
    type(high, "80");   // Min = Max.
    type(low, "150");   // Outside the parameter.
    type(curve, "100"); // Curve above 64.
    type(low, "--3");   // Not one number.
    type(low, ".");
    type(high, "1.2.3");
    ranged = shownParameter(p.readEditorState(), "delay", "mix");
    CHECK(ranged.midiMinimum == 80 && ranged.midiMaximum == 20 && ranged.midiCurve == 2);
    CHECK(low->getText() == "80" && high->getText() == "20" && curve->getText() == "2");
    // Both ends typed, then Return: reversed through what would be Min = Max one at a time.
    low->setText("20", false);
    high->setText("80", false);
    high->onReturnKey(); step();
    ranged = shownParameter(p.readEditorState(), "delay", "mix");
    CHECK(ranged.midiMinimum == 20 && ranged.midiMaximum == 80 && ranged.midiCurve == 2);
    // Undo takes the last range edit back.
    CHECK(p.requestEditorUndo(false, *p.readEditorState().editToken)); step();
    ranged = shownParameter(p.readEditorState(), "delay", "mix");
    CHECK(ranged.midiMinimum == 80 && ranged.midiMaximum == 20);
    CHECK(low->getText() == "80" && high->getText() == "20");
    // A discrete parameter's ends are whole numbers.
    CHECK(p.requestEditorMidiMap("delay", "mode", 1, 20, *p.readEditorState().editToken)); step();
    CHECK(!p.requestEditorMidiRange("delay", "mode", .5f, 1, 1, *p.readEditorState().editToken));
    CHECK(p.requestEditorMidiRange("delay", "mode", 1, 0, 1, *p.readEditorState().editToken)); step();
    CHECK(shownParameter(p.readEditorState(), "delay", "mode").midiMinimum == 1);
    CHECK(p.requestEditorMidiMap("delay", "mode", 0, 0, *p.readEditorState().editToken)); step();
    // The rows are not rebuilt when only "(moving it)" changes: a pickup map on Time starts
    // moving it once its CC crosses the knob's value. (Text kept while typed needs keyboard
    // focus: tests/host/standalone.md.)
    CHECK(p.requestEditorMidiMap("delay", "time", 3, 9, *p.readEditorState().editToken)); step();
    low = dynamic_cast<juce::TextEditor *>(find("mapMin:delay:mix"));
    auto *timeRow = dynamic_cast<juce::Label *>(find("mapRow:delay:time"));
    CHECK(low && timeRow && !timeRow->getText().endsWith("(moving it)"));
    sendCc(p, 3, 9, 0); step();
    sendCc(p, 3, 9, 127); step();
    CHECK(timeRow->getText().endsWith("(moving it)"));
    CHECK(find("mapMin:delay:mix") == low && find("mapRow:delay:time") == timeRow);
    CHECK(p.requestEditorMidiMap("delay", "time", 0, 0, *p.readEditorState().editToken)); step();
    auto *remove = dynamic_cast<juce::Button *>(find("unmap:delay:mix"));
    CHECK(remove && remove->isEnabled());
    remove->onClick(); step();
    CHECK(shownParameter(p.readEditorState(), "delay", "mix").midiChannel == -1);
    CHECK(find("unmap:delay:mix") == nullptr);
    dynamic_cast<juce::Button *>(find("controlMapClose"))->onClick();
    CHECK(!find("controlMap")->isVisible());
    // A mapped M removes its map too.
    learn->onClick(); editor.refreshFromProcessor();
    sendCc(p, 1, 11, 5); editor.refreshFromProcessor(); step();
    CHECK(shownParameter(p.readEditorState(), "delay", "mix").midiController == 11);
    learn->onClick(); step();
    CHECK(shownParameter(p.readEditorState(), "delay", "mix").midiChannel == -1);
    p.releaseResources();
}
// Macros from the processor's side: one control moves the delay's mix up and its feedback
// down, by its knob or a MIDI CC in every Scene; refused targets; an automated target refuses
// the whole move; undo; a removed module's targets go; a project restored with no audio shows,
// moves and saves its macro without processBlock.
BESSEL_TEST(processor_macros_move_several_parameters, "editor_effects") {
    BesselProcessor p(BesselProcessor::Interfaces::plugin, true);
    CHECK(insert(p, "delay.digital", "g"));
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    settle(p);
    const auto token = [&] { return *p.readEditorState().editToken; };
    const auto step = [&] { waitEffects(p); settle(p); settle(p); };
    const std::vector<BindingTarget> both{{{"delay", "mix"}, 0, 100, 1}, {{"delay", "feedback"}, 50, 0, 1}};
    // Refused: a button or unknown parameter, ends outside or equal, a duplicate target.
    CHECK(!p.requestEditorMacro("macro1", {{{"delay", "nope"}, 0, 1, 1}}, token()));
    CHECK(!p.requestEditorMacro("macro1", {{{"delay", "mix"}, 0, 150, 1}}, token()));
    CHECK(!p.requestEditorMacro("macro1", {{{"delay", "mix"}, 20, 20, 1}}, token()));
    CHECK(!p.requestEditorMacro("macro1", {{{"delay", "mix"}, 0, 100, 1}, {{"delay", "mix"}, 100, 0, 1}}, token()));
    CHECK(!p.requestEditorMacro("macro1", {{{"delay", "mode"}, 0, .5f, 1}}, token())); // Discrete: whole ends.
    CHECK(p.requestEditorMacro("macro1", both, token())); step();
    auto state = p.readEditorState();
    CHECK(state.macros.size() == 1 && state.macros[0].id == "macro1" && state.macros[0].targets == both);
    CHECK(state.macros[0].midiChannel == -1 && !state.macros[0].hasPosition);
    // Its knob: both at once.
    CHECK(p.requestEditorMacroPosition("macro1", .5f)); settle(p); settle(p);
    CHECK_NEAR(shownValue(p, "delay", "mix"), 50, 1e-3);
    CHECK_NEAR(shownValue(p, "delay", "feedback"), 25, 1e-3);
    CHECK(p.readEditorState().macros[0].hasPosition && p.readEditorState().macros[0].position == .5f);
    // Mapped to CC 11 (immediate) and moved in another Scene.
    CHECK(p.requestEditorMacroMidi("macro1", 1, 11, token(), TakeoverPolicy::immediate)); step();
    state = p.readEditorState();
    CHECK(state.macros[0].midiChannel == 1 && state.macros[0].midiController == 11 &&
          state.macros[0].midiTakeover == TakeoverPolicy::immediate);
    CHECK(scene(p, 1));
    sendCc(p, 1, 11, 127); settle(p);
    CHECK_NEAR(shownValue(p, "delay", "mix"), 100, 1e-3);
    CHECK_NEAR(shownValue(p, "delay", "feedback"), 0, 1e-3);
    CHECK(shownParameter(p.readEditorState(), "delay", "mix").midiOwns);
    // A target cannot also be mapped on its own, nor be in a second macro.
    CHECK(!p.requestEditorMidiMap("delay", "mix", 1, 12, token()));
    CHECK(!p.requestEditorMacro("macro2", {{{"delay", "mix"}, 0, 100, 1}}, token()));
    // An automated target refuses the knob's whole move.
    CHECK(p.requestEditorMacroMidi("macro1", 0, 0, token())); step();
    CHECK(p.readEditorState().macros[0].midiChannel == -1);
    CHECK(p.requestEditorAutomation("delay", "feedback", true)); settle(p); settle(p);
    const auto mix = shownValue(p, "delay", "mix");
    CHECK(!p.requestEditorMacroPosition("macro1", .2f));
    CHECK(shownValue(p, "delay", "mix") == mix);
    CHECK(p.requestEditorAutomation("delay", "feedback", false)); settle(p); settle(p);
    // Undo takes the MIDI removal back; removing the delay takes its targets.
    CHECK(p.requestEditorUndo(false, token())); step();
    CHECK(p.readEditorState().macros[0].midiController == 11);
    // Saved and reopened with no audio: shown, moved and saved without processBlock.
    juce::MemoryBlock project; p.getStateInformation(project);
    {
        BesselProcessor cold(BesselProcessor::Interfaces::plugin, true);
        cold.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
        CHECK(cold.lastError().empty());
        CHECK(cold.readEditorState().macros.size() == 1 && cold.readEditorState().macros[0].targets == both);
        CHECK(cold.requestEditorMacroPosition("macro1", .25f));
        CHECK_NEAR(shownValue(cold, "delay", "mix"), 25, 1e-3);
        CHECK_NEAR(shownValue(cold, "delay", "feedback"), 37.5f, 1e-3);
        juce::MemoryBlock saved; cold.getStateInformation(saved);
        BesselProcessor again(BesselProcessor::Interfaces::plugin, true);
        again.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        CHECK(again.lastError().empty() && again.readEditorState().macros[0].midiController == 11);
        CHECK_NEAR(shownValue(again, "delay", "mix"), 25, 1e-3);
    }
    CHECK(p.requestEditorMacro("macro1", {}, token())); step();
    CHECK(p.readEditorState().macros.empty());
    CHECK(p.requestEditorUndo(false, token())); step();
    CHECK(p.readEditorState().macros.size() == 1 && p.readEditorState().macros[0].midiController == 11);
    // The Gain (Host Slot 001's) is never a target.
    CHECK(!p.requestEditorMacro("macro2", {{{"g", "gain"}, 0, 2, 1}}, token()));
    // Removing the delay takes its targets, and the macro left with none and its map.
    CHECK(p.requestEditorGraphEdit({Kind::remove, "delay", {}, -1, {}, {}}, token())); step();
    CHECK(p.lastError().empty() && p.readEditorState().macros.empty());
    CHECK(p.requestEditorUndo(false, token())); step();
    CHECK(p.readEditorState().macros.size() == 1);
    p.releaseResources();
}
// More MIDI-mapped targets than the control program takes (a Control Map entry counts once
// in each of the four Scenes) are refused up front, never failing in the job.
BESSEL_TEST(processor_macro_maps_are_refused_past_the_binding_budget, "editor_effects") {
    BesselProcessor p(BesselProcessor::Interfaces::plugin, true);
    for (int i = 0; i < 10; ++i) CHECK(insert(p, "delay.digital", "g")); // Four numbers each.
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    settle(p);
    const auto token = [&] { return *p.readEditorState().editToken; };
    const auto step = [&] { waitEffects(p); settle(p); settle(p); };
    std::vector<BindingTarget> targets;
    for (const auto &node : p.readEditorState().nodes)
        if (node.typeId == "delay.digital")
            for (const auto &parameter : node.parameters)
                if (parameter.unit != "button" && parameter.unit != "curve" && !parameter.discrete)
                    targets.push_back({{node.instanceId, parameter.id}, parameter.minimum, parameter.maximum, 1});
    CHECK(targets.size() > 32 && targets.size() <= 128);
    CHECK(scene(p, 1));
    CHECK(p.requestEditorMacro("macro1", targets, token())); step();
    CHECK(p.lastError().empty() && p.readEditorState().macros.size() == 1);
    CHECK(!p.requestEditorMacroMidi("macro1", 1, 11, token())); // Four Scenes: over 128.
    targets.resize(30);
    CHECK(p.requestEditorMacro("macro1", targets, token())); step();
    CHECK(p.requestEditorMacroMidi("macro1", 1, 11, token())); step();
    CHECK(p.lastError().empty() && p.readEditorState().macros[0].midiController == 11);
    p.releaseResources();
}
// Macros in the Control Map window: a new macro from its first parameter, a second one added,
// its knob moving both, a target's range, MIDI Learn on its M, then a target and the macro
// removed.
BESSEL_TEST(editor_control_map_macros, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p(BesselProcessor::Interfaces::plugin, true);
    CHECK(insert(p, "delay.digital", "g"));
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    settle(p);
    BesselEditor editor(p);
    const auto find = [&](const juce::String &id) -> juce::Component * {
        std::function<juce::Component *(juce::Component &)> search = [&](juce::Component &root) -> juce::Component * {
            if (root.getComponentID() == id) return &root;
            for (auto *child : root.getChildren()) if (auto *found = search(*child)) return found;
            return nullptr;
        };
        return search(editor);
    };
    const auto step = [&] { waitEffects(p); settle(p); settle(p); editor.refreshFromProcessor(); };
    const auto pick = [&](const juce::String &box, const juce::String &item) {
        auto *combo = dynamic_cast<juce::ComboBox *>(find(box));
        CHECK(combo && combo->isEnabled());
        for (int i = 0; i < combo->getNumItems(); ++i)
            if (combo->getItemText(i).endsWith(item)) {
                combo->setSelectedItemIndex(i, juce::sendNotificationSync);
                return;
            }
        CHECK(false);
    };
    editor.refreshFromProcessor();
    dynamic_cast<juce::Button *>(find("midi"))->onClick();
    CHECK(find("controlMap")->isVisible());
    pick("macroNew", "Mix"); step();
    CHECK(p.readEditorState().macros.size() == 1 && p.readEditorState().macros[0].id == "macro1");
    pick("macroAdd:macro1", "Feedback"); step();
    const auto macro = [&] { return p.readEditorState().macros.at(0); };
    CHECK(macro().targets.size() == 2);
    // Feedback reversed and only up to 50 through its fields.
    auto *low = dynamic_cast<juce::TextEditor *>(find("mapMin:macro1:delay:feedback"));
    auto *high = dynamic_cast<juce::TextEditor *>(find("mapMax:macro1:delay:feedback"));
    CHECK(low && high);
    low->setText("50", false);
    high->setText("0", false);
    high->onReturnKey(); step();
    CHECK(macro().targets[1].minimum == 50 && macro().targets[1].maximum == 0);
    // The knob moves both.
    auto *knob = dynamic_cast<juce::Slider *>(find("macroKnob:macro1"));
    CHECK(knob);
    knob->setValue(.5, juce::sendNotificationSync); settle(p); settle(p); editor.refreshFromProcessor();
    CHECK_NEAR(shownValue(p, "delay", "mix"), 50, 1e-3);
    CHECK_NEAR(shownValue(p, "delay", "feedback"), 25, 1e-3);
    // A parameter in the macro is offered to no other one.
    auto *fresh = dynamic_cast<juce::ComboBox *>(find("macroNew"));
    for (int i = 0; i < fresh->getNumItems(); ++i) CHECK(!fresh->getItemText(i).endsWith("Mix"));
    // M learns a CC for the macro.
    auto *learn = dynamic_cast<juce::TextButton *>(find("macroLearn:macro1"));
    CHECK(learn && learn->isVisible() && learn->getButtonText() == "M");
    learn->onClick(); editor.refreshFromProcessor();
    CHECK(dynamic_cast<juce::TextButton *>(find("macroLearn:macro1"))->getButtonText() == "...");
    sendCc(p, 2, 21, 0); editor.refreshFromProcessor(); step();
    CHECK(macro().midiChannel == 2 && macro().midiController == 21);
    CHECK(dynamic_cast<juce::TextButton *>(find("macroLearn:macro1"))->getButtonText() == "M21");
    // Its takeover, chosen in the row (learned as Pickup).
    CHECK(macro().midiTakeover == TakeoverPolicy::pickup);
    dynamic_cast<juce::ComboBox *>(find("macroTakeover:macro1"))
        ->setSelectedId(static_cast<int>(TakeoverPolicy::hold) + 1, juce::sendNotificationSync);
    step();
    CHECK(macro().midiTakeover == TakeoverPolicy::hold && macro().midiController == 21);
    // Remove one target, then the macro.
    dynamic_cast<juce::Button *>(find("macroTargetRemove:macro1:delay:mix"))->onClick(); step();
    CHECK(macro().targets.size() == 1 && macro().targets[0].address.parameterId == "feedback");
    dynamic_cast<juce::Button *>(find("macroRemove:macro1"))->onClick(); step();
    CHECK(p.readEditorState().macros.empty() && !find("macroKnob:macro1"));
    p.releaseResources();
}
// Modifiers from the processor's side: an LFO on the delay's mix moves what is heard, not what
// is stored (a saved project reopened with no audio still holds the stored mix); refused
// settings and targets; one owner per parameter (no MIDI map, macro or host slot on a
// modulated parameter); removing the delay takes the Modifier.
BESSEL_TEST(processor_modifiers_move_what_is_heard, "editor_effects") {
    BesselProcessor p(BesselProcessor::Interfaces::plugin, true);
    CHECK(insert(p, "delay.digital", "g"));
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    settle(p);
    const auto token = [&] { return *p.readEditorState().editToken; };
    const auto step = [&] { waitEffects(p); settle(p); settle(p); };
    setDelay(p, 2, 0, .3f); impulse(p, 40); settle(p);
    ModifierDefinition lfo;
    lfo.id = "lfo1";
    lfo.rateHz = 2;
    lfo.targets = {{{"delay", "mix"}, 0, 100, 1}};
    const auto refused = [&](auto change) {
        auto bad = lfo;
        change(bad);
        return !p.requestEditorModifier(bad, token());
    };
    CHECK(refused([](auto &m) { m.rateHz = 0; }));
    CHECK(refused([](auto &m) { m.division = 7; }));
    CHECK(refused([](auto &m) { m.kind = ModifierKind::sequencer; }));                   // No steps.
    CHECK(refused([](auto &m) { m.targets = {{{"delay", "mode"}, 0, 1, 1}}; }));          // A choice.
    CHECK(refused([](auto &m) { m.targets = {{{"g", "gain"}, 0, 2, 1}}; }));              // Host Slot 001's.
    CHECK(refused([](auto &m) { m.targets.push_back(m.targets[0]); }));                   // Twice.
    CHECK(refused([](auto &m) { m.targets[0].maximum = 150; }));
    CHECK(p.requestEditorModifier(lfo, token())); step();
    CHECK(p.readEditorState().modifiers.size() == 1 && p.readEditorState().modifiers[0] == lfo);
    // Heard moving (the echo at frame 96 of a 2 ms delay is the mix); stored 30 throughout.
    std::set<float> values;
    for (int i = 0; i < 20; ++i) values.insert(std::round(impulse(p, 4)[96] * 1000));
    CHECK(values.size() > 10);
    CHECK_NEAR(shownValue(p, "delay", "mix"), 30, 1e-3);
    // One owner: no MIDI map, macro or host slot on it.
    CHECK(!p.requestEditorMidiMap("delay", "mix", 1, 11, token()));
    CHECK(!p.requestEditorMacro("macro1", {{{"delay", "mix"}, 0, 100, 1}}, token()));
    CHECK(!p.requestEditorAutomation("delay", "mix", true));
    // A second Modifier cannot take it; feedback it can.
    auto other = lfo;
    other.id = "lfo2";
    CHECK(!p.requestEditorModifier(other, token()));
    other.targets = {{{"delay", "feedback"}, 0, 50, 1}};
    CHECK(p.requestEditorModifier(other, token())); step();
    CHECK(p.readEditorState().modifiers.size() == 2);
    // Saved and reopened with no audio: the stored mix, both Modifiers.
    juce::MemoryBlock project; p.getStateInformation(project);
    {
        BesselProcessor cold(BesselProcessor::Interfaces::plugin, true);
        cold.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
        CHECK(cold.lastError().empty());
        CHECK(cold.readEditorState().modifiers.size() == 2);
        CHECK_NEAR(shownValue(cold, "delay", "mix"), 30, 1e-3);
        juce::MemoryBlock again; cold.getStateInformation(again);
        BesselProcessor reopened;
        reopened.setStateInformation(again.getData(), static_cast<int>(again.getSize()));
        CHECK(reopened.readEditorState().modifiers.size() == 2);
        CHECK_NEAR(shownValue(reopened, "delay", "mix"), 30, 1e-3);
    }
    // A native preset carries them.
    {
        EffectsBank bank;
        CHECK(p.requestEditorBank((bank.root / "library").string())); waitEffects(p);
        CHECK(p.requestEditorSavePreset(4, "Modulated", {}, false)); waitEffects(p);
        CHECK(p.lastError().empty());
        const auto saved = PresetBank(bank.root / "library").readSlot(4); CHECK(saved);
        CHECK(saved.value->preset.controls.modifiers.size() == 2);
        BesselProcessor recalled;
        recalled.prepareToPlay(48000, 128);
        CHECK(recalled.requestEditorBank((bank.root / "library").string())); waitEffects(recalled);
        CHECK(recalled.requestEditorLoadPreset(4, saved.value->token)); waitEffects(recalled);
        settle(recalled); settle(recalled);
        CHECK(recalled.lastError().empty() && recalled.readEditorState().modifiers.size() == 2);
        recalled.releaseResources();
    }
    // Removed by giving it no targets; removing the delay takes the other.
    auto none = lfo;
    none.targets.clear();
    CHECK(p.requestEditorModifier(none, token())); step();
    CHECK(p.readEditorState().modifiers.size() == 1);
    CHECK(p.requestEditorGraphEdit({Kind::remove, "delay", {}, -1, {}, {}}, token())); step();
    CHECK(p.lastError().empty() && p.readEditorState().modifiers.empty());
    CHECK(p.requestEditorUndo(false, token())); step();
    CHECK(p.readEditorState().modifiers.size() == 1);
    p.releaseResources();
}
// Modifiers in the Control Map window: a new LFO from its first parameter; its shape, rate and
// division; turned into a sequencer with typed steps; a second target with its range; then
// removed. A modulated parameter is offered to no macro.
BESSEL_TEST(editor_control_map_modifiers, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p(BesselProcessor::Interfaces::plugin, true);
    CHECK(insert(p, "delay.digital", "g"));
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    settle(p);
    BesselEditor editor(p);
    const auto find = [&](const juce::String &id) -> juce::Component * {
        std::function<juce::Component *(juce::Component &)> search = [&](juce::Component &root) -> juce::Component * {
            if (root.getComponentID() == id) return &root;
            for (auto *child : root.getChildren()) if (auto *found = search(*child)) return found;
            return nullptr;
        };
        return search(editor);
    };
    const auto step = [&] { waitEffects(p); settle(p); settle(p); editor.refreshFromProcessor(); };
    const auto pick = [&](const juce::String &box, const juce::String &item) {
        auto *combo = dynamic_cast<juce::ComboBox *>(find(box));
        CHECK(combo && combo->isEnabled());
        for (int i = 0; i < combo->getNumItems(); ++i)
            if (combo->getItemText(i).endsWith(item)) {
                combo->setSelectedItemIndex(i, juce::sendNotificationSync);
                return;
            }
        CHECK(false);
    };
    const auto type = [&](const juce::String &id, const juce::String &text) {
        auto *field = dynamic_cast<juce::TextEditor *>(find(id));
        CHECK(field && field->isEnabled());
        field->setText(text, false);
        field->onReturnKey();
        step();
    };
    const auto modifier = [&] { return p.readEditorState().modifiers.at(0); };
    editor.refreshFromProcessor();
    dynamic_cast<juce::Button *>(find("midi"))->onClick();
    // Only ramped numbers are offered: Mix, not Mode or Bypass.
    auto *fresh = dynamic_cast<juce::ComboBox *>(find("modifierNew"));
    CHECK(fresh);
    bool mode = false;
    for (int i = 0; i < fresh->getNumItems(); ++i) mode |= fresh->getItemText(i).endsWith("Mode");
    CHECK(!mode);
    pick("modifierNew", "Mix"); step();
    CHECK(p.readEditorState().modifiers.size() == 1 && modifier().id == "modifier1" && modifier().kind == ModifierKind::lfo);
    pick("modifierShape:modifier1", "Triangle"); step();
    CHECK(modifier().shape == 1);
    type("modifierSetting0:modifier1", "3");
    CHECK(modifier().rateHz == 3);
    type("modifierSetting0:modifier1", "500"); // Refused: the applied 3 shows again.
    CHECK(modifier().rateHz == 3);
    CHECK(dynamic_cast<juce::TextEditor *>(find("modifierSetting0:modifier1"))->getText() == "3");
    auto *division = dynamic_cast<juce::ComboBox *>(find("modifierDivision:modifier1"));
    division->setSelectedId(3, juce::sendNotificationSync); step(); // The second division.
    CHECK(modifier().division == 2);
    // A sequencer with its steps typed.
    dynamic_cast<juce::ComboBox *>(find("modifierKind:modifier1"))->setSelectedId(3, juce::sendNotificationSync); step();
    CHECK(modifier().kind == ModifierKind::sequencer && !modifier().steps.empty());
    type("modifierSetting6:modifier1", "0, 1, 0.25");
    CHECK(modifier().steps == std::vector<float>({0, 1, .25f}));
    // A second target, reversed through its range fields.
    pick("modifierAdd:modifier1", "Feedback"); step();
    CHECK(modifier().targets.size() == 2);
    auto *low = dynamic_cast<juce::TextEditor *>(find("mapMin:modifier1:delay:feedback"));
    auto *high = dynamic_cast<juce::TextEditor *>(find("mapMax:modifier1:delay:feedback"));
    CHECK(low && high);
    low->setText("50", false);
    high->setText("0", false);
    high->onReturnKey(); step();
    CHECK(modifier().targets[1].minimum == 50 && modifier().targets[1].maximum == 0);
    // A modulated parameter is offered to no macro.
    auto *macro = dynamic_cast<juce::ComboBox *>(find("macroNew"));
    for (int i = 0; i < macro->getNumItems(); ++i) CHECK(!macro->getItemText(i).endsWith("Mix"));
    dynamic_cast<juce::Button *>(find("modifierTargetRemove:modifier1:delay:mix"))->onClick(); step();
    CHECK(modifier().targets.size() == 1);
    dynamic_cast<juce::Button *>(find("modifierRemove:modifier1"))->onClick(); step();
    CHECK(p.readEditorState().modifiers.empty() && !find("modifierKind:modifier1"));
    p.releaseResources();
}
// Scene MIDI through the plug-in: entering a Scene puts its messages, in order, at the start
// of the next host block's MIDI output; reselecting it sends nothing (unless resend is on); a
// Scene entered while the host sends no audio sends nothing, then or later; a plug-in without
// MIDI output (the aufx AU) sends nothing.
BESSEL_TEST(processor_scene_midi_goes_out_on_entering_a_scene, "editor_effects") {
    BesselProcessor p(BesselProcessor::Interfaces::plugin, true);
    CHECK(p.producesMidi());
    CHECK(insert(p, "delay.digital", "g"));
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    settle(p);
    const auto token = [&] { return *p.readEditorState().editToken; };
    // Blocks of host audio; the MIDI each one sent.
    const auto blocks = [&](int n) {
        std::vector<juce::MidiMessage> sent;
        juce::AudioBuffer<float> audio(2, 128);
        for (int i = 0; i < n; ++i) {
            juce::MidiBuffer midi;
            audio.clear();
            p.processBlock(audio, midi);
            for (const auto metadata : midi) sent.push_back(metadata.getMessage());
            p.readEditorState();
        }
        return sent;
    };
    const auto select = [&](std::uint32_t scene) {
        CHECK(p.requestEditorScene(scene, token()));
        return blocks(3);
    };
    CHECK(scene(p, 1)); // Scenes on.
    CHECK(!p.requestEditorSceneMidi(9, {}, token()));
    CHECK(!p.requestEditorSceneMidi(2, {{SceneMidiKind::programChange, 17, 1, 0}}, token()));
    const std::vector<SceneMidiMessage> third{{SceneMidiKind::programChange, 2, 12, 0},
                                              {SceneMidiKind::controlChange, 2, 11, 100}};
    CHECK(p.requestEditorSceneMidi(2, third, token())); waitEffects(p); blocks(3);
    CHECK(p.readEditorState().sceneMidi.size() == 4 && p.readEditorState().sceneMidi[2] == third);
    auto sent = select(2);
    CHECK(sent.size() == 2);
    CHECK(sent[0].isProgramChange() && sent[0].getChannel() == 2 && sent[0].getProgramChangeNumber() == 12);
    CHECK(sent[1].isController() && sent[1].getChannel() == 2 && sent[1].getControllerNumber() == 11 &&
          sent[1].getControllerValue() == 100);
    CHECK(select(2).empty()); // The Scene in force.
    CHECK(p.requestEditorSceneMidiResend(true, token())); waitEffects(p); blocks(3);
    CHECK(p.readEditorState().sceneMidiResend);
    CHECK(select(2).size() == 2);
    CHECK(select(0).empty()); // Scene 1 has none.
    // Entered while the host sends no audio: applied by the editor's idle blocks, never sent.
    {
        struct Idle {
            Idle() { BesselProcessor::idleApplyMilliseconds.store(0); }
            ~Idle() { BesselProcessor::idleApplyMilliseconds.store(-1); }
        } idle;
        CHECK(p.requestEditorScene(2, token()));
        for (int i = 0; i < 5; ++i) (void)p.readEditorState();
        CHECK(p.readEditorState().scene == 2);
    }
    CHECK(blocks(3).empty());
    // Incoming MIDI is never passed on: an empty block, a bypassed one.
    {
        juce::AudioBuffer<float> none(2, 0);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 7, 64), 0);
        p.processBlock(none, midi);
        CHECK(midi.isEmpty());
        juce::AudioBuffer<float> audio(2, 128);
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 7, 64), 0);
        p.processBlockBypassed(audio, midi);
        CHECK(midi.isEmpty());
    }
    // Saved with the project.
    juce::MemoryBlock project; p.getStateInformation(project);
    BesselProcessor reopened(BesselProcessor::Interfaces::plugin, true);
    reopened.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
    CHECK(reopened.readEditorState().sceneMidi.size() == 4 && reopened.readEditorState().sceneMidi[2] == third);
    p.releaseResources();
    // No MIDI output: nothing goes out.
    BesselProcessor plain;
    CHECK(!plain.producesMidi());
    plain.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
    plain.prepareToPlay(48000, 128); CHECK(plain.lastError().empty());
    settle(plain);
    CHECK(plain.requestEditorScene(0, *plain.readEditorState().editToken)); waitEffects(plain); settle(plain);
    CHECK(plain.requestEditorScene(2, *plain.readEditorState().editToken));
    juce::AudioBuffer<float> audio(2, 128);
    for (int i = 0; i < 3; ++i) {
        juce::MidiBuffer midi;
        plain.processBlock(audio, midi);
        CHECK(midi.isEmpty());
        plain.readEditorState();
    }
    plain.releaseResources();
}
// Scene MIDI in the Control Map window: messages of the shown Scene added, typed, removed;
// resend toggled. Off until Scenes are on.
BESSEL_TEST(editor_control_map_scene_midi, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p(BesselProcessor::Interfaces::plugin, true);
    CHECK(insert(p, "delay.digital", "g"));
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    settle(p);
    BesselEditor editor(p);
    const auto find = [&](const juce::String &id) -> juce::Component * {
        std::function<juce::Component *(juce::Component &)> search = [&](juce::Component &root) -> juce::Component * {
            if (root.getComponentID() == id) return &root;
            for (auto *child : root.getChildren()) if (auto *found = search(*child)) return found;
            return nullptr;
        };
        return search(editor);
    };
    const auto step = [&] { waitEffects(p); settle(p); settle(p); editor.refreshFromProcessor(); };
    const auto type = [&](const juce::String &id, const juce::String &text) {
        auto *field = dynamic_cast<juce::TextEditor *>(find(id));
        CHECK(field && field->isEnabled());
        field->setText(text, false);
        field->onReturnKey();
        step();
    };
    editor.refreshFromProcessor();
    dynamic_cast<juce::Button *>(find("midi"))->onClick();
    CHECK(!find("sceneMidiAddPc")->isEnabled()); // Scenes off.
    CHECK(scene(p, 1)); editor.refreshFromProcessor();
    const auto messages = [&] { return p.readEditorState().sceneMidi.at(1); };
    dynamic_cast<juce::Button *>(find("sceneMidiAddPc"))->onClick(); step();
    type("sceneMidiChannel:0", "2");
    type("sceneMidiNumber:0", "12");
    type("sceneMidiNumber:0", "200"); // Refused.
    dynamic_cast<juce::Button *>(find("sceneMidiAddCc"))->onClick(); step();
    type("sceneMidiChannel:1", "2");
    type("sceneMidiNumber:1", "11");
    type("sceneMidiValue:1", "100");
    CHECK(messages() == std::vector<SceneMidiMessage>({{SceneMidiKind::programChange, 2, 12, 0},
                                                       {SceneMidiKind::controlChange, 2, 11, 100}}));
    CHECK(!find("sceneMidiValue:0")->isVisible() && find("sceneMidiValue:1")->isVisible());
    auto *resend = dynamic_cast<juce::ToggleButton *>(find("sceneMidiResend"));
    resend->setToggleState(true, juce::dontSendNotification);
    resend->onClick(); step();
    CHECK(p.readEditorState().sceneMidiResend);
    dynamic_cast<juce::Button *>(find("sceneMidiRemove:0"))->onClick(); step();
    CHECK(messages().size() == 1 && messages()[0].kind == SceneMidiKind::controlChange);
    // Scene Revert: off by default; on, an edit in Scene 2 is gone after a trip to Scene 1.
    auto *revert = dynamic_cast<juce::ToggleButton *>(find("sceneRevert"));
    CHECK(revert && revert->isEnabled() && !revert->getToggleState() && !p.readEditorState().sceneRevert);
    revert->setToggleState(true, juce::dontSendNotification);
    revert->onClick(); step();
    CHECK(p.readEditorState().sceneRevert);
    const auto mix = shownValue(p, "delay", "mix");
    CHECK(p.requestEditorParameter("delay", "mix", mix + 30)); settle(p); settle(p);
    CHECK_NEAR(shownValue(p, "delay", "mix"), mix + 30, 1e-3);
    CHECK(scene(p, 0));
    CHECK(scene(p, 1));
    CHECK_NEAR(shownValue(p, "delay", "mix"), mix, 1e-3);
    // Selecting the Scene in force again reverts it too.
    CHECK(p.requestEditorParameter("delay", "mix", mix + 20)); settle(p); settle(p);
    CHECK(scene(p, 1));
    CHECK_NEAR(shownValue(p, "delay", "mix"), mix, 1e-3);
    p.releaseResources();
}
BESSEL_TEST(editor_without_midi_input_has_no_learn, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    CHECK(insert(p, "delay.digital", "g"));
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    BesselEditor editor(p);
    editor.refreshFromProcessor();
    juce::Component *learn = nullptr, *delay = nullptr;
    for (auto *child : editor.getChildren()) {
        if (child->getComponentID() == "module:delay") delay = child;
    }
    dynamic_cast<juce::Button *>(delay)->onClick();
    editor.refreshFromProcessor();
    for (auto *child : editor.getChildren())
        if (child->getComponentID() == "learn:mix") learn = child;
    CHECK(!learn || !learn->isVisible());
    p.releaseResources();
}

// Program Change n recalls library position n + 1 with no editor open; past
// 120 or onto an empty position nothing happens (no wrap to 001).
BESSEL_TEST(processor_program_change_recalls_a_library_position, "editor_effects") {
    EffectsBank bank;
    BesselProcessor p(BesselProcessor::Interfaces::plugin, true);
    CHECK(p.requestEditorBank((bank.root / "library").string())); waitEffects(p);
    CHECK(insert(p, "delay.digital", "g"));
    CHECK(p.requestEditorSavePreset(1, "With delay", {}, false)); waitEffects(p);
    const auto token = p.readEditorState().editToken; CHECK(token);
    CHECK(p.requestEditorGraphEdit({Kind::remove, "delay", {}, -1, {}, {}}, *token)); waitEffects(p);
    CHECK(p.requestEditorSavePreset(0, "Plain", {}, false)); waitEffects(p);
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    const auto program = [&](int number) {
        juce::AudioBuffer<float> audio(2, 128);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::programChange(1, number), 0);
        p.processBlock(audio, midi);
        // The worker looks every 20 ms; wait for it to act (or, for a PC it
        // ignores, long enough for it to have looked several times).
        const bool acts = number < 2;
        for (int i = 0; i < 1000 && (acts ? p.lastProgramChange() != number : i < 60); ++i) {
            juce::MidiBuffer none;
            audio.clear();
            p.processBlock(audio, none);
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        waitEffects(p); settle(p); settle(p);
    };
    const auto hasDelay = [&] {
        const auto state = p.readEditorState();
        return std::any_of(state.nodes.begin(), state.nodes.end(),
                           [](const EditorNode &n) { return n.instanceId == "delay"; });
    };
    CHECK(!hasDelay());
    program(1); // Position 002.
    CHECK(hasDelay() && p.lastProgramChange() == 1);
    CHECK(p.readEditorState().activePresetSlot == 1u);
    program(0); // Position 001.
    CHECK(!hasDelay() && p.lastProgramChange() == 0);
    program(5);   // Empty position: nothing.
    program(127); // Past 120: nothing, not 001 again.
    CHECK(!hasDelay() && p.lastProgramChange() == 0 && p.readEditorState().activePresetSlot == 0u);
    p.releaseResources();
}

// The IR Player (16) from the add menu: its own module ("ir"), the file played as recorded
// (0.5, not raised to unit energy as the Cab does), Channel and Level on its panel, kept as an IR
// Player through a new file and a project restore.
BESSEL_TEST(editor_add_ir_player_plays_file_as_recorded, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    IrFile ir, other;
    BesselProcessor p;
    p.prepareToPlay(48000, 128);
    BesselEditor editor(p);
    CHECK(editor.requestAddModule(4, "ir.player", ir.path.string())); waitEffects(p);
    impulse(p);
    const auto shown = p.readEditorState();
    const auto &player = shownNode(shown, "ir");
    CHECK(player.typeId == "ir.player" && player.slot == 4);
    CHECK(player.parameters.size() == 3 && player.parameters[0].id == "channel" &&
          player.parameters[0].choices.size() == 3 && player.parameters[0].value == 2);
    CHECK(player.parameters[1].id == "level" && player.parameters[2].id == "bypass");
    CHECK_NEAR(impulse(p)[0], .5f, 1e-6);
    CHECK(p.requestEditorParameter("ir", "level", -6.0206f)); waitEffects(p);
    impulse(p);
    CHECK_NEAR(impulse(p)[0], .25f, 1e-5);
    auto token = p.readEditorState().editToken;
    CHECK(token && p.requestEditorModuleAsset("ir", other.path.string(), *token)); waitEffects(p);
    impulse(p);
    CHECK(shownNode(p.readEditorState(), "ir").typeId == "ir.player");
    CHECK(shownNode(p.readEditorState(), "ir").assetPath == std::filesystem::absolute(other.path).lexically_normal().string());
    juce::MemoryBlock project; p.getStateInformation(project);
    BesselProcessor restored;
    restored.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
    CHECK(restored.lastError().empty());
    restored.prepareToPlay(48000, 128); CHECK(restored.lastError().empty());
    CHECK(shownNode(restored.readEditorState(), "ir").typeId == "ir.player");
    CHECK_NEAR(impulse(restored)[0], .25f, 1e-5);
    p.releaseResources(); restored.releaseResources();
}

// An amp head (02) from the add menu is an ordinary module named "head": its whole panel with
// the style's defaults, its choices named, and it is not taken for the rig's NAM "amp".
BESSEL_TEST(editor_add_amp_head_shows_its_panel, "editor_effects") {
    BesselProcessor p;
    CHECK(insert(p, "head.high_gain", "g"));
    CHECK(insert(p, "head.clean", "head"));
    const auto shown = p.readEditorState();
    const auto &head = shownNode(shown, "head");
    CHECK(head.typeId == "head.high_gain" && shownNode(shown, "head2").typeId == "head.clean");
    CHECK(head.parameters.size() == 16 && head.parameters.back().id == "bypass");
    std::vector<std::string> ids;
    for (const auto &q : head.parameters) ids.push_back(q.id);
    CHECK((ids == std::vector<std::string>{"input", "gain", "bass", "mid", "treble", "bright", "power", "master", "presence",
                                           "depth", "feedback", "bias", "sag", "speaker", "level", "bypass"}));
    CHECK(head.parameters[1].value == 6 && head.parameters[7].value == 3 && head.parameters[12].value == 20);
    CHECK(head.parameters[13].choices.size() == 3 && head.parameters[13].value == 2);
    CHECK(head.parameters[6].choices.size() == 2 && head.parameters[6].value == 1);
    CHECK(shown.ampPath.empty() && shown.cabPath.empty());
    CHECK(p.requestEditorParameter("head", "gain", 9)); waitEffects(p);
    CHECK(shownValue(p, "head", "gain") == 9);
}

// The Standalone's editor (no audio, as on launch): refreshing it stays quick. Each refresh
// well under 50 ms, 50 times over. (The editor only; the Standalone window's own settings panel
// is not covered.)
BESSEL_TEST(editor_standalone_refresh_stays_quick, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p(BesselProcessor::Interfaces::standalone);
    BesselEditor editor(p);
    editor.setSize(1000, 760);
    double worst = 0;
    for (int i = 0; i < 50; ++i) {
        const auto start = juce::Time::getMillisecondCounterHiRes();
        editor.refreshFromProcessor();
        worst = std::max(worst, juce::Time::getMillisecondCounterHiRes() - start);
    }
    std::fprintf(stderr, "standalone refresh worst %.2f ms\n", worst);
    CHECK(worst < 50);
}

// The Standalone as it starts (default rig, IN and OUT at their defaults): a tone on input 1
// comes out at its own level (unity).
BESSEL_TEST(standalone_default_rig_is_unity, "editor_effects") {
    BesselProcessor p(BesselProcessor::Interfaces::standalone);
    p.prepareToPlay(48000, 128);
    CHECK(p.lastError().empty());
    juce::AudioBuffer<float> audio(p.getTotalNumInputChannels(), 128);
    juce::MidiBuffer midi;
    std::fprintf(stderr, "standalone: %d in, %d out, buses %d / %d\n", p.getTotalNumInputChannels(),
                 p.getTotalNumOutputChannels(), p.getBusCount(true), p.getBusCount(false));
    float inPeak = 0, outPeak = 0;
    for (int block = 0; block < 200; ++block) {
        audio.clear();
        for (int f = 0; f < 128; ++f) audio.setSample(0, f, .1f * std::sin(2 * 3.14159265f * 220 * float(block * 128 + f) / 48000));
        if (block > 100) inPeak = std::max(inPeak, audio.getMagnitude(0, 0, 128));
        p.processBlock(audio, midi);
        if (block > 100)
            for (int c = 0; c < std::min(2, audio.getNumChannels()); ++c) outPeak = std::max(outPeak, audio.getMagnitude(c, 0, 128));
    }
    std::fprintf(stderr, "standalone default rig: in %.4f out %.4f (%.1f dB)\n", inPeak, outPeak,
                 20 * std::log10(std::max(outPeak, 1e-9f) / inPeak));
    for (const auto &node : p.readEditorState().nodes) {
        std::fprintf(stderr, "  node %s %s:", node.instanceId.c_str(), node.typeId.c_str());
        for (const auto &q : node.parameters) std::fprintf(stderr, " %s=%g", q.id.c_str(), q.value);
        std::fprintf(stderr, "\n");
    }
    CHECK(std::abs(20 * std::log10(outPeak / inPeak)) < .5);
    p.releaseResources();
}

// A Cab's microphone B (03, dual pickup): chosen for the selected Cab, shown on it, heard in
// Dual (the same IR on both at 0 dB: twice the response), kept when A's file changes, undone
// and redone, cleared; a project with it restores and is shown before any audio; only a Cab
// takes one.
BESSEL_TEST(editor_cab_microphone_b, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    IrFile ir, other;
    const auto absolute = [](const std::filesystem::path &path) { return std::filesystem::absolute(path).lexically_normal().string(); };
    BesselProcessor p;
    p.prepareToPlay(48000, 128);
    BesselEditor editor(p);
    const auto step = [&] { waitEffects(p); impulse(p); };
    CHECK(editor.requestAddModule(4, "cab", ir.path.string())); step();
    CHECK(editor.requestAddModule(6, "ir.player", ir.path.string())); step();
    const float single = impulse(p)[0];
    auto token = p.readEditorState().editToken;
    CHECK(token && p.requestEditorModuleAsset("cab", other.path.string(), *token, true)); step();
    CHECK(shownNode(p.readEditorState(), "cab").assetPathB == absolute(other.path));
    CHECK(shownNode(p.readEditorState(), "cab").assetPath == absolute(ir.path));
    CHECK_NEAR(impulse(p)[0], single, 1e-6); // Single: B is silent.
    CHECK(p.requestEditorParameter("cab", "mode", 1)); waitEffects(p); impulse(p);
    CHECK(p.requestEditorParameter("cab", "b_level", 0)); waitEffects(p);
    for (int i = 0; i < 20; ++i) impulse(p); // Past the mode fade.
    CHECK_NEAR(impulse(p)[0], 2 * single, 1e-5);
    // A new file for A keeps B.
    token = p.readEditorState().editToken;
    CHECK(token && p.requestEditorModuleAsset("cab", other.path.string(), *token)); step();
    CHECK(shownNode(p.readEditorState(), "cab").assetPathB == absolute(other.path));
    CHECK(shownNode(p.readEditorState(), "cab").assetPath == absolute(other.path));
    // Undo goes back to A's first file, with B still there; redo again.
    token = p.readEditorState().editToken;
    CHECK(token && p.requestEditorUndo(false, *token)); step();
    CHECK(shownNode(p.readEditorState(), "cab").assetPath == absolute(ir.path));
    CHECK(shownNode(p.readEditorState(), "cab").assetPathB == absolute(other.path));
    token = p.readEditorState().editToken;
    CHECK(token && p.requestEditorUndo(true, *token)); step();
    CHECK(shownNode(p.readEditorState(), "cab").assetPath == absolute(other.path));
    token = p.readEditorState().editToken;
    CHECK(token && p.requestEditorUndo(false, *token)); step(); // A's first file again.
    // The project restores with B, shown before the host runs audio.
    juce::MemoryBlock saved;
    p.getStateInformation(saved);
    {
        BesselProcessor reopened;
        reopened.prepareToPlay(48000, 128);
        reopened.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        CHECK(reopened.lastError().empty());
        CHECK(shownNode(reopened.readEditorState(), "cab").assetPathB == absolute(other.path));
        for (int i = 0; i < 20; ++i) impulse(reopened);
        CHECK_NEAR(impulse(reopened)[0], 2 * single, 1e-5);
        reopened.releaseResources();
    }
    // Clearing B: back to A alone; an IR Player takes no B file.
    token = p.readEditorState().editToken;
    CHECK(token && p.requestEditorModuleAsset("cab", "", *token, true)); step();
    CHECK(shownNode(p.readEditorState(), "cab").assetPathB.empty());
    for (int i = 0; i < 20; ++i) impulse(p);
    CHECK_NEAR(impulse(p)[0], single, 1e-6);
    token = p.readEditorState().editToken;
    CHECK(token && !p.requestEditorModuleAsset("ir", other.path.string(), *token, true));
    CHECK(p.lastError() == "Only a Cab takes a microphone B file");
    // Undo of choosing B: B goes, and redo brings it back.
    token = p.readEditorState().editToken;
    CHECK(token && p.requestEditorModuleAsset("cab", other.path.string(), *token, true)); step();
    token = p.readEditorState().editToken;
    CHECK(token && p.requestEditorUndo(false, *token)); step();
    CHECK(shownNode(p.readEditorState(), "cab").assetPathB.empty());
    token = p.readEditorState().editToken;
    CHECK(token && p.requestEditorUndo(true, *token)); step();
    CHECK(shownNode(p.readEditorState(), "cab").assetPathB == absolute(other.path));
    p.releaseResources();
}

// A crossover from the add menu goes on the grid with no cable (it has two outputs) and is
// wired port by port: IN -> crossover, Low -> OUT, High -> OUT. The two summed at the output
// are the input (flat), heard while the default chain to OUT is cut. Its Low and High cables
// are shown with their ports.
BESSEL_TEST(editor_crossover_wired_by_port, "editor_effects") {
    BesselProcessor p;
    p.prepareToPlay(48000, 128);
    const auto edit = [&](EditorGraphEdit e) {
        const auto token = p.readEditorState().editToken;
        CHECK(token);
        const bool accepted = p.requestEditorGraphEdit(std::move(e), *token);
        if (!accepted) std::fprintf(stderr, "edit refused: %s\n", p.lastError().c_str());
        CHECK(accepted);
        waitEffects(p);
        impulse(p);
    };
    using Kind = EditorGraphEdit::Kind;
    edit({Kind::insert, "g", "", gridSlot(1, 2), "routing.crossover", {}});
    const auto shown = p.readEditorState();
    CHECK(shownNode(shown, "xover").typeId == "routing.crossover" && shownNode(shown, "xover").slot == gridSlot(1, 2));
    EditorGraphEdit in{Kind::connect, "g", "xover", -1, {}, {}};
    edit(in);
    for (const char *port : {"low", "high"}) {
        EditorGraphEdit cable{Kind::connect, "xover", "out", -1, {}, {}};
        cable.firstPort = port;
        edit(cable);
    }
    // The default A-row chain (g -> OUT) is cut, so only the crossover's two paths remain.
    edit({Kind::connect, "g", "out", -1, {}, {}});
    const auto now = p.readEditorState();
    int low = 0, high = 0;
    for (const auto &c : now.connections) {
        if (c.sourceId == "xover" && c.sourcePort == "low") ++low;
        if (c.sourceId == "xover" && c.sourcePort == "high") ++high;
    }
    CHECK(low == 1 && high == 1);
    // Steady tones well below and above the crossover (180 Hz) come out at their own level:
    // each goes its own way and low + high is flat. Energy, not peaks (the phase moves).
    const auto level = [&](float hz) {
        juce::AudioBuffer<float> audio(2, 128);
        juce::MidiBuffer midi;
        double in = 0, out = 0;
        for (int block = 0; block < 300; ++block) {
            audio.clear();
            for (int f = 0; f < 128; ++f) {
                const float v = .1f * std::sin(2 * 3.14159265f * hz * float(block * 128 + f) / 48000);
                audio.setSample(0, f, v); audio.setSample(1, f, v);
                if (block > 200) in += double(v) * v;
            }
            p.processBlock(audio, midi);
            if (block > 200) for (int f = 0; f < 128; ++f) out += double(audio.getSample(0, f)) * audio.getSample(0, f);
        }
        return 10 * std::log10(out / in);
    };
    CHECK(std::abs(level(40)) < .1 && std::abs(level(3000)) < .1);
    // High's cable cut: the high tone is gone, the low one stays.
    EditorGraphEdit cut{Kind::disconnect, "xover", "out", -1, {}, {}};
    cut.firstPort = "high";
    edit(cut);
    CHECK(level(3000) < -20 && std::abs(level(40)) < .3);
    p.releaseResources();
}

// Port by port into a mixer: crossover Low -> Mixer A, High -> Mixer B, Mixer -> OUT. With the
// default chain to OUT cut, the mixer's sum of the two is the input (flat), and its B level
// at the bottom leaves the low side only.
BESSEL_TEST(editor_crossover_into_mixer_by_port, "editor_effects") {
    BesselProcessor p;
    p.prepareToPlay(48000, 128);
    const auto edit = [&](EditorGraphEdit e) {
        const auto token = p.readEditorState().editToken;
        CHECK(token);
        const bool accepted = p.requestEditorGraphEdit(std::move(e), *token);
        if (!accepted) std::fprintf(stderr, "edit refused: %s\n", p.lastError().c_str());
        CHECK(accepted);
        waitEffects(p);
        impulse(p);
    };
    using Kind = EditorGraphEdit::Kind;
    edit({Kind::insert, "g", "", gridSlot(1, 1), "routing.crossover", {}});
    edit({Kind::insert, "g", "", gridSlot(1, 4), "routing.mixer", {}});
    edit({Kind::connect, "g", "out", -1, {}, {}}); // Cut the default A-row chain first: row A is its.
    edit({Kind::connect, "g", "xover", -1, {}, {}});
    for (auto [out, in] : std::vector<std::pair<const char *, const char *>>{{"low", "a"}, {"high", "b"}}) {
        EditorGraphEdit cable{Kind::connect, "xover", "mixer", -1, {}, {}};
        cable.firstPort = out;
        cable.secondPort = in;
        edit(cable);
    }
    edit({Kind::connect, "mixer", "out", -1, {}, {}});
    const auto level = [&](float hz) {
        juce::AudioBuffer<float> audio(2, 128);
        juce::MidiBuffer midi;
        double in = 0, out = 0; // Energy (RMS): the crossover shifts the phase, so sampled peaks would mislead.
        for (int block = 0; block < 300; ++block) {
            audio.clear();
            for (int f = 0; f < 128; ++f) {
                const float v = .1f * std::sin(2 * 3.14159265f * hz * float(block * 128 + f) / 48000);
                audio.setSample(0, f, v); audio.setSample(1, f, v);
                if (block > 200) in += double(v) * v;
            }
            p.processBlock(audio, midi);
            if (block > 200) for (int f = 0; f < 128; ++f) out += double(audio.getSample(0, f)) * audio.getSample(0, f);
        }
        return static_cast<float>(10 * std::log10(out / in));
    };
    const float l180 = level(180), l3000 = level(3000);
    CHECK(std::abs(l180) < .1 && std::abs(l3000) < .1);
    CHECK(p.requestEditorParameter("mixer", "b_level", mixerMuteDb)); waitEffects(p);
    CHECK(level(3000) < -20 && std::abs(level(40)) < .3);
    p.releaseResources();
}

// An analyser on the chain: the processor hands its latest frames to the editor (never the
// DSP object), its spectrum peaks at the tone (440 Hz at 0.1, about -20 dBFS), its display
// settings leave the sound as it was, and an edit elsewhere keeps its tap.
BESSEL_TEST(editor_analyser_reads_its_module, "editor_effects") {
    BesselProcessor p;
    p.prepareToPlay(48000, 128);
    CHECK(insert(p, "analysis.rta", "g"));
    const auto run = [&](float hz, int blocks) {
        juce::AudioBuffer<float> audio(2, 128);
        juce::MidiBuffer midi;
        std::vector<float> out;
        for (int block = 0; block < blocks; ++block) {
            for (int f = 0; f < 128; ++f) {
                const float v = .1f * std::sin(2 * 3.14159265f * hz * float(block * 128 + f) / 48000);
                audio.setSample(0, f, v); audio.setSample(1, f, v);
            }
            p.processBlock(audio, midi);
            for (int f = 0; f < 128; ++f) out.push_back(audio.getSample(0, f));
        }
        return out;
    };
    const auto before = run(440, 100);
    std::vector<float> left, right;
    CHECK(p.readAnalyser("rta", left, right, 8192));
    const auto db = spectrumDb(left);
    std::size_t peak = 1;
    for (std::size_t k = 1; k < db.size(); ++k) if (db[k] > db[peak]) peak = k;
    CHECK(std::abs(static_cast<double>(peak) * 48000 / 8192 - 440) < 6);
    CHECK(std::abs(db[peak] - -20) < 1.5);
    CHECK(p.requestEditorParameter("rta", "floor", -60)); waitEffects(p);
    CHECK(p.requestEditorParameter("rta", "axis", 1)); waitEffects(p);
    run(440, 20);
    const auto after = run(440, 100);
    for (std::size_t n = 0; n < before.size(); n += 31) CHECK_NEAR(after[n], before[n], 1e-6);
    CHECK(insert(p, "dynamics.gate", "rta")); // An edit: the analyser is built again, on the same tap.
    run(1000, 100);
    CHECK(p.readAnalyser("rta", left, right, 8192));
    const auto again = spectrumDb(left);
    peak = 1;
    for (std::size_t k = 1; k < again.size(); ++k) if (again[k] > again[peak]) peak = k;
    CHECK(std::abs(static_cast<double>(peak) * 48000 / 8192 - 1000) < 6);
    CHECK(!p.readAnalyser("missing", left, right, 8192));
    p.releaseResources();
}

// The looper's buttons through the editor's path (1, then 0 a block later): Record, Play, Stop
// move its transport, which the processor reads back for the editor.
BESSEL_TEST(editor_looper_transport, "editor_effects") {
    BesselProcessor p;
    p.prepareToPlay(48000, 128);
    CHECK(insert(p, "tool.looper", "g"));
    const auto blocks = [&](int count) {
        juce::AudioBuffer<float> audio(2, 128);
        juce::MidiBuffer midi;
        for (int block = 0; block < count; ++block) {
            for (int f = 0; f < 128; ++f) { audio.setSample(0, f, .1f); audio.setSample(1, f, .1f); }
            p.processBlock(audio, midi);
        }
    };
    const auto press = [&](const char *button) { // As the editor: 1, a block or more, then 0.
        CHECK(p.requestEditorParameter("loop", button, 1));
        blocks(2);
        CHECK(p.requestEditorParameter("loop", button, 0));
        blocks(2);
    };
    blocks(4);
    auto reading = p.readLooper("loop");
    CHECK(reading && reading->state == 0);
    press("record");
    blocks(100);
    reading = p.readLooper("loop");
    CHECK(reading && reading->state == 1);
    press("play");
    reading = p.readLooper("loop");
    CHECK(reading && reading->state == 2 && reading->length > 100 * 128);
    press("stop");
    reading = p.readLooper("loop");
    CHECK(reading && reading->state == 4);
    p.releaseResources();
}

// Looper buttons are presses, not settings: no Scene holds one, so recalling a Scene presses
// nothing (a Stop held while the Scene changed did). The editor's own click path (1, then 0
// once the processor has run a block) records; the analyser view stays above the grid.
BESSEL_TEST(editor_looper_buttons_and_scenes, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128);
    BesselEditor editor(p);
    const auto blocks = [&](int count) {
        juce::AudioBuffer<float> audio(2, 128);
        juce::MidiBuffer midi;
        for (int block = 0; block < count; ++block) {
            for (int f = 0; f < 128; ++f) { audio.setSample(0, f, .1f); audio.setSample(1, f, .1f); }
            p.processBlock(audio, midi);
        }
    };
    CHECK(editor.requestAddModule(2, "tool.looper")); waitEffects(p); blocks(4);
    // Scenes on, and each chosen once, first: that rebuilds the rig, which empties a looper
    // (not done yet: a loop does not survive a rebuild).
    CHECK(editor.requestScene(1)); waitEffects(p); blocks(4); // Each Scene chosen once already.
    CHECK(editor.requestScene(0)); waitEffects(p); blocks(4);
    editor.refreshFromProcessor();
    // The editor's click: Record (the looper selected by its grid button).
    auto *moduleButton = dynamic_cast<juce::Button *>(editor.findChildWithID("module:loop"));
    CHECK(moduleButton);
    moduleButton->onClick();
    editor.refreshFromProcessor();
    auto *record = dynamic_cast<juce::Button *>(editor.findChildWithID("looper_record"));
    CHECK(record && record->isVisible());
    record->onClick();
    editor.refreshFromProcessor(); // No block yet: the release waits.
    blocks(4);
    editor.refreshFromProcessor(); // Released now.
    blocks(50);
    auto reading = p.readLooper("loop");
    CHECK(reading && reading->state == 1);
    // Play in Scene 1, Stop held while Scene 2 is chosen, released, Play again: recalling
    // Scene 1 leaves it playing.
    const auto press = [&](const char *button) {
        CHECK(p.requestEditorParameter("loop", button, 1)); blocks(2);
        CHECK(p.requestEditorParameter("loop", button, 0)); blocks(2);
    };
    press("play");
    reading = p.readLooper("loop");
    CHECK(reading && reading->state == 2);
    CHECK(p.requestEditorParameter("loop", "stop", 1)); blocks(2);
    CHECK(editor.requestScene(1)); waitEffects(p); blocks(2);
    CHECK(p.requestEditorParameter("loop", "stop", 0)); blocks(2);
    press("play");
    reading = p.readLooper("loop");
    CHECK(reading && reading->state == 2);
    CHECK(editor.requestScene(0)); waitEffects(p); blocks(4);
    reading = p.readLooper("loop");
    CHECK(reading && reading->state == 2);
    auto *view = editor.findChildWithID("analyserView");
    CHECK(view && view->isAlwaysOnTop());
    p.releaseResources();
}

// In a plug-in, the vocoder's modulator comes from IN2 (the side chain), drawn to its "mod"
// input: the main input (a saw) carries the carrier, the side chain (noise) the modulator.
// The output has the carrier's pitch, and is silent once the side chain stops.
BESSEL_TEST(editor_vocoder_modulator_from_the_side_chain, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    {
        auto buses = p.getBusesLayout();
        buses.inputBuses.set(1, juce::AudioChannelSet::stereo());
        CHECK(p.setBusesLayout(buses));
    }
    p.prepareToPlay(48000, 128);
    CHECK(p.lastError().empty());
    std::uint32_t seed = 5;
    std::uint64_t at = 0;
    const auto run = [&](int blocks, bool side) {
        juce::AudioBuffer<float> audio(4, 128);
        juce::MidiBuffer midi;
        std::vector<float> out;
        for (int block = 0; block < blocks; ++block) {
            for (int f = 0; f < 128; ++f, ++at) {
                const float carrier = .2f * static_cast<float>(2 * std::fmod(110.0 * double(at) / 48000, 1.0) - 1);
                seed = 1664525 * seed + 1013904223;
                const float noise = side ? (static_cast<float>(seed >> 8) / 8388608.f - 1) * .2f : 0.f;
                for (int c = 0; c < 4; ++c) audio.setSample(c, f, c < 2 ? carrier : noise);
            }
            p.processBlock(audio, midi);
            for (int f = 0; f < 128; ++f) out.push_back(audio.getSample(0, f));
        }
        return out;
    };
    BesselEditor editor(p);
    const auto step = [&] {
        for (int i = 0; i < 400 && p.readEditorState().editorBusy; ++i) run(1, true);
        run(3, true);
        editor.refreshFromProcessor();
    };
    // An edit can be refused while the processor's locks are briefly held (the editor tries
    // again): an edit expected to succeed is retried.
    const auto edit = [&](const EditorGraphEdit &e) {
        for (int i = 0; i < 200; ++i) {
            if (editor.requestGraphEdit(e)) return true;
            run(1, true);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return false;
    };
    const auto add = [&](std::int32_t slot, const char *type) {
        for (int i = 0; i < 200; ++i) {
            if (editor.requestAddModule(slot, type)) return true;
            run(1, true);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return false;
    };
    // The default chain is cut first (its row is the IN -> OUT cable's), then: IN -> vocoder
    // (carrier), IN2 -> vocoder "mod", vocoder -> OUT.
    CHECK(edit({EditorGraphEdit::Kind::connect, "g", "out", -1, {}, {}})); step();
    CHECK(add(gridSlot(1, 3), "pitch.vocoder")); step();
    CHECK(edit({EditorGraphEdit::Kind::connect, "g", "vocode", -1, {}, {}})); step();
    EditorGraphEdit mod{EditorGraphEdit::Kind::connect, "in2", "vocode", -1, {}, {}};
    mod.secondPort = "mod";
    CHECK(edit(mod)); step();
    CHECK(edit({EditorGraphEdit::Kind::connect, "vocode", "out", -1, {}, {}})); step();
    bool modCable = false;
    for (const auto &c : p.readEditorState().connections) modCable = modCable || (c.destinationId == "vocode" && c.destinationPort == "mod");
    CHECK(modCable);
    const auto y = run(400, true);
    const auto reading = detectPitch(std::span<const float>(y.data(), y.size()), 48000);
    CHECK(reading && std::abs(1200 * std::log2(reading->hz / 110)) < 10);
    run(400, false); // The side chain stops: the release runs out.
    const auto quiet = run(40, false);
    double energy = 0;
    for (const float v : quiet) energy += double(v) * v;
    CHECK(std::sqrt(energy / static_cast<double>(quiet.size())) < 1e-5);
    p.releaseResources();
}

// Tone Match end to end in a plug-in: the main input (noise) is the local sound, the side
// chain (the same noise with more treble) the reference, drawn to "ref". Both captured, the
// curve is made and stored: high bands lifted against low ones. It stays when another Scene
// is chosen (no Scene holds it) and when the project is restored without an editor.
BESSEL_TEST(editor_tone_match_capture_generate_and_keep, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    {
        auto buses = p.getBusesLayout();
        buses.inputBuses.set(1, juce::AudioChannelSet::stereo());
        CHECK(p.setBusesLayout(buses));
    }
    p.prepareToPlay(48000, 128);
    std::uint32_t seed = 3;
    float previous = 0;
    const auto run = [&](int blocks) {
        juce::AudioBuffer<float> audio(4, 128);
        juce::MidiBuffer midi;
        for (int block = 0; block < blocks; ++block) {
            for (int f = 0; f < 128; ++f) {
                seed = 1664525 * seed + 1013904223;
                const float x = (static_cast<float>(seed >> 8) / 8388608.f - 1) * .1f;
                const float bright = x + 1.5f * (x - previous); // More treble (a rising first difference).
                previous = x;
                for (int c = 0; c < 4; ++c) audio.setSample(c, f, c < 2 ? x : bright);
            }
            p.processBlock(audio, midi);
        }
    };
    BesselEditor editor(p);
    const auto step = [&] {
        for (int i = 0; i < 400 && p.readEditorState().editorBusy; ++i) run(1);
        run(3);
        editor.refreshFromProcessor();
    };
    // An edit can be refused while the processor's locks are briefly held (the editor tries
    // again): an edit expected to succeed is retried.
    const auto edit = [&](const EditorGraphEdit &e) {
        for (int i = 0; i < 200; ++i) {
            if (editor.requestGraphEdit(e)) return true;
            run(1);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return false;
    };
    const auto add = [&](std::int32_t slot, const char *type) {
        for (int i = 0; i < 200; ++i) {
            if (editor.requestAddModule(slot, type)) return true;
            run(1);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return false;
    };
    CHECK(edit({EditorGraphEdit::Kind::connect, "g", "out", -1, {}, {}})); step();
    CHECK(editor.requestScene(1)); step();
    CHECK(editor.requestScene(0)); step();
    CHECK(add(gridSlot(1, 3), "eq.tonematch")); step();
    CHECK(edit({EditorGraphEdit::Kind::connect, "g", "match", -1, {}, {}})); step();
    EditorGraphEdit ref{EditorGraphEdit::Kind::connect, "in2", "match", -1, {}, {}};
    ref.secondPort = "ref";
    CHECK(edit(ref)); step();
    CHECK(edit({EditorGraphEdit::Kind::connect, "match", "out", -1, {}, {}})); step();
    const auto press = [&](const char *button) {
        CHECK(p.requestEditorParameter("match", button, 1)); run(2);
        CHECK(p.requestEditorParameter("match", button, 0)); run(2);
    };
    press("capture_ref");
    press("capture_local");
    run(750); // 2 s.
    press("capture_ref");
    press("capture_local");
    const auto reading = p.readToneMatch("match");
    CHECK(reading && reading->referenceSeconds > 1.5 && reading->localSeconds > 1.5 && !reading->capturingReference);
    CHECK(p.requestToneMatch("match")); step();
    const auto curveOf = [](BesselProcessor &q) {
        std::map<std::string, float> values;
        for (const auto &node : q.readEditorState().nodes)
            if (node.instanceId == "match")
                for (const auto &parameter : node.parameters) values[parameter.id] = parameter.value;
        return values;
    };
    auto curve = curveOf(p);
    CHECK(curve["c_28"] > curve["c_8"] + 5); // 12.5 kHz against 125 Hz (the treble lift rises with frequency).
    CHECK(std::abs(curve["c_8"]) < 1);       // The overall level difference is left out (the median band's).
    CHECK(editor.requestScene(1)); step();
    CHECK(curveOf(p)["c_28"] == curve["c_28"]);
    juce::MemoryBlock saved;
    p.getStateInformation(saved);
    BesselProcessor reopened;
    reopened.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(reopened.lastError().empty());
    CHECK(curveOf(reopened)["c_28"] == curve["c_28"]);
    p.releaseResources();
}

// Tone Match with nothing drawn to "ref": both sides captured for 2 s, the reference is
// silent, so no curve is made, the curve stays flat and the reason is reported.
BESSEL_TEST(editor_tone_match_refuses_a_silent_reference, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128);
    std::uint32_t seed = 5;
    const auto run = [&](int blocks) {
        juce::AudioBuffer<float> audio(2, 128);
        juce::MidiBuffer midi;
        for (int block = 0; block < blocks; ++block) {
            for (int f = 0; f < 128; ++f) {
                seed = 1664525 * seed + 1013904223;
                const float x = (static_cast<float>(seed >> 8) / 8388608.f - 1) * .1f;
                for (int c = 0; c < 2; ++c) audio.setSample(c, f, x);
            }
            p.processBlock(audio, midi);
        }
    };
    BesselEditor editor(p);
    const auto step = [&] {
        for (int i = 0; i < 400 && p.readEditorState().editorBusy; ++i) run(1);
        run(3);
        editor.refreshFromProcessor();
    };
    // An edit can be refused while the processor's locks are briefly held (the editor tries
    // again): an edit expected to succeed is retried.
    const auto edit = [&](const EditorGraphEdit &e) {
        for (int i = 0; i < 200; ++i) {
            if (editor.requestGraphEdit(e)) return true;
            run(1);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return false;
    };
    const auto add = [&](std::int32_t slot, const char *type) {
        for (int i = 0; i < 200; ++i) {
            if (editor.requestAddModule(slot, type)) return true;
            run(1);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return false;
    };
    CHECK(edit({EditorGraphEdit::Kind::connect, "g", "out", -1, {}, {}})); step();
    CHECK(add(gridSlot(1, 3), "eq.tonematch")); step();
    CHECK(edit({EditorGraphEdit::Kind::connect, "g", "match", -1, {}, {}})); step();
    CHECK(edit({EditorGraphEdit::Kind::connect, "match", "out", -1, {}, {}})); step();
    for (const char *button : {"capture_ref", "capture_local"}) {
        CHECK(p.requestEditorParameter("match", button, 1)); run(2);
        CHECK(p.requestEditorParameter("match", button, 0)); run(2);
    }
    run(750);
    CHECK(!p.requestToneMatch("match"));
    CHECK(p.lastError().find("silent") != std::string::npos);
    step();
    for (const auto &node : p.readEditorState().nodes)
        if (node.instanceId == "match")
            for (const auto &parameter : node.parameters)
                if (parameter.id.rfind("c_", 0) == 0) CHECK(parameter.value == 0);
    p.releaseResources();
}

// Who keeps a capture: an edit that keeps the Tone Match (here adding another module) keeps
// its capture going; removing it and adding one again (on the same instance ID) starts empty;
// restoring a project starts empty.
BESSEL_TEST(editor_tone_match_captures_end_with_the_module_or_document, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(44100, 128);
    std::uint32_t seed = 9;
    const auto run = [&](int blocks) {
        juce::AudioBuffer<float> audio(2, 128);
        juce::MidiBuffer midi;
        for (int block = 0; block < blocks; ++block) {
            for (int f = 0; f < 128; ++f) {
                seed = 1664525 * seed + 1013904223;
                const float x = (static_cast<float>(seed >> 8) / 8388608.f - 1) * .1f;
                for (int c = 0; c < 2; ++c) audio.setSample(c, f, x);
            }
            p.processBlock(audio, midi);
        }
    };
    BesselEditor editor(p);
    const auto step = [&] {
        for (int i = 0; i < 400 && p.readEditorState().editorBusy; ++i) run(1);
        run(3);
        editor.refreshFromProcessor();
    };
    const auto edit = [&](const EditorGraphEdit &e) {
        for (int i = 0; i < 200; ++i) {
            if (editor.requestGraphEdit(e)) return true;
            run(1);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return false;
    };
    const auto add = [&](std::int32_t slot, const char *type) {
        for (int i = 0; i < 200; ++i) {
            if (editor.requestAddModule(slot, type)) return true;
            run(1);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return false;
    };
    const auto idOf = [&](const char *type) {
        for (const auto &node : p.readEditorState().nodes) if (node.typeId == type) return node.instanceId;
        return std::string{};
    };
    CHECK(edit({EditorGraphEdit::Kind::connect, "g", "out", -1, {}, {}})); step();
    CHECK(add(gridSlot(1, 3), "eq.tonematch")); step();
    const auto match = idOf("eq.tonematch");
    CHECK(!match.empty());
    CHECK(edit({EditorGraphEdit::Kind::connect, "g", match, -1, {}, {}})); step();
    CHECK(edit({EditorGraphEdit::Kind::connect, match, "out", -1, {}, {}})); step();
    CHECK(p.requestEditorParameter(match, "capture_local", 1)); run(2);
    CHECK(p.requestEditorParameter(match, "capture_local", 0)); run(2);
    run(400);
    auto reading = p.readToneMatch(match);
    CHECK(reading && reading->capturingLocal && reading->localSeconds > 1);
    const double before = reading->localSeconds;
    CHECK(add(gridSlot(3, 1), "utility.gain")); step(); // Another module: the rig is rebuilt.
    reading = p.readToneMatch(match);
    CHECK(reading && reading->capturingLocal && reading->localSeconds > before);
    CHECK(edit({EditorGraphEdit::Kind::remove, match, {}, -1, {}, {}})); step();
    CHECK(add(gridSlot(2, 3), "eq.tonematch")); step(); // (Its old wires are shunts now.)
    CHECK(idOf("eq.tonematch") == match); // The same instance ID again.
    CHECK(edit({EditorGraphEdit::Kind::connect, "g", match, -1, {}, {}})); step();
    CHECK(edit({EditorGraphEdit::Kind::connect, match, "out", -1, {}, {}})); step();
    reading = p.readToneMatch(match);
    CHECK(!reading || (!reading->capturingLocal && reading->localSeconds == 0));
    // Capturing again, then the project restored: empty.
    CHECK(p.requestEditorParameter(match, "capture_local", 1)); run(2);
    CHECK(p.requestEditorParameter(match, "capture_local", 0)); run(2);
    run(400);
    juce::MemoryBlock saved;
    p.getStateInformation(saved);
    p.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    step();
    reading = p.readToneMatch(match);
    CHECK(!reading || (!reading->capturingLocal && reading->localSeconds == 0));
    // Capturing again; re-prepared at the same rate, the capture goes on.
    CHECK(p.requestEditorParameter(match, "capture_local", 1)); run(2);
    CHECK(p.requestEditorParameter(match, "capture_local", 0)); run(2);
    run(400);
    p.releaseResources();
    p.prepareToPlay(44100, 128);
    run(4);
    reading = p.readToneMatch(match);
    CHECK(reading && reading->capturingLocal && reading->localSeconds > 1);
    // Released, an edit (no audio), prepared at the same rate again: still there.
    p.releaseResources();
    CHECK(editor.requestAddModule(gridSlot(3, 4), "utility.gain"));
    for (int i = 0; i < 2000 && p.readEditorState().editorBusy; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    p.prepareToPlay(44100, 128);
    run(4);
    reading = p.readToneMatch(match);
    CHECK(reading && reading->capturingLocal && reading->localSeconds > 1);
    // Another rate: the captures end.
    p.releaseResources();
    p.prepareToPlay(48000, 128);
    run(4);
    reading = p.readToneMatch(match);
    CHECK(!reading || (!reading->capturingLocal && reading->localSeconds == 0));
    p.releaseResources();
}

// Channels and Scene Ignore through the plug-in, read off the delay's echo (= mix). Turning
// Channels on changes nothing (Channel k is Scene k as it was); a Scene then selects a Channel
// and shares its values with every Scene on it; turning them off keeps each Scene's sound.
// Scene Ignore keeps a module the same in every Scene. Selecting a Channel never rebuilds the
// rig. A project restored without audio shows and edits Channels.
BESSEL_TEST(editor_channels_and_scene_ignore, "editor_effects") {
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    CHECK(insert(p, "delay.digital", "g")); impulse(p);
    setDelay(p, 2, 0, .25f); impulse(p, 40);
    CHECK(scene(p, 1));
    CHECK(p.requestEditorParameter("delay", "mix", 50)); settle(p);
    CHECK(scene(p, 2));
    CHECK(p.requestEditorParameter("delay", "mix", 75)); settle(p);
    CHECK(scene(p, 0));
    const auto node = [&](BesselProcessor &q) {
        for (const auto &n : q.readEditorState().nodes) if (n.instanceId == "delay") return n;
        CHECK(false);
        return EditorNode{};
    };
    CHECK(node(p).channels == 0 && node(p).channel == -1);
    CHECK(!p.requestEditorChannels("g", true, *p.readEditorState().editToken)); // Not Gain.
    CHECK(p.requestEditorChannels("delay", true, *p.readEditorState().editToken)); waitEffects(p); settle(p);
    CHECK(node(p).channels == 4 && node(p).channel == 0);
    CHECK_NEAR(echo(p), .25f, 1e-5);
    CHECK(scene(p, 1)); CHECK(node(p).channel == 1); CHECK_NEAR(echo(p), .5f, 1e-5);
    CHECK(scene(p, 2)); CHECK(node(p).channel == 2); CHECK_NEAR(echo(p), .75f, 1e-5);
    // Scene 3 (index 2) takes Channel A; an edit there is heard in Scene 1 (also A).
    const auto generation = p.readAppliedState()->applied.generation;
    CHECK(p.requestEditorChannel("delay", 0, *p.readEditorState().editToken)); settle(p);
    CHECK(node(p).channel == 0);
    CHECK_NEAR(echo(p), .25f, 1e-5);
    CHECK(p.requestEditorParameter("delay", "mix", 40)); settle(p);
    CHECK(scene(p, 0)); CHECK_NEAR(echo(p), .4f, 1e-5);
    CHECK(scene(p, 1)); CHECK_NEAR(echo(p), .5f, 1e-5);
    CHECK(p.readAppliedState()->applied.generation == generation);
    CHECK(!p.requestEditorChannel("delay", 4, *p.readEditorState().editToken));
    // Saved and reopened without audio: shown, selected and edited there.
    juce::MemoryBlock project; p.getStateInformation(project);
    {
        BesselProcessor cold;
        cold.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
        CHECK(cold.lastError().empty());
        CHECK(node(cold).channels == 4 && node(cold).channel == 1 && shownValue(cold, "delay", "mix") == 50);
        CHECK(cold.requestEditorChannel("delay", 0, *cold.readEditorState().editToken));
        CHECK(node(cold).channel == 0 && shownValue(cold, "delay", "mix") == 40);
        CHECK(cold.requestEditorParameter("delay", "mix", 30));
        CHECK(cold.requestEditorScene(0, *cold.readEditorState().editToken));
        CHECK(shownValue(cold, "delay", "mix") == 30); // Scene 1 is on Channel A too.
        cold.prepareToPlay(48000, 128); CHECK(cold.lastError().empty());
        CHECK_NEAR(echo(cold), .3f, 1e-5);
        cold.releaseResources();
        // Not running, the document is the sound. Scene Ignore made in Scene 4 (D, .25) keeps
        // .25 in every Scene; off again, Scene 1 is back on A (.3).
        const auto token = [&] { return *cold.readEditorState().editToken; };
        CHECK(cold.requestEditorScene(3, token()) && shownValue(cold, "delay", "mix") == 25);
        CHECK(cold.requestEditorSceneIgnore("delay", true, token())); waitEffects(cold);
        CHECK(shownValue(cold, "delay", "mix") == 25);
        CHECK(cold.requestEditorScene(0, token()) && shownValue(cold, "delay", "mix") == 25);
        CHECK(cold.requestEditorSceneIgnore("delay", false, token())); waitEffects(cold);
        CHECK(shownValue(cold, "delay", "mix") == 30);
        // Channels off keeps each Scene's Channel values, the edits made on them included.
        CHECK(cold.requestEditorChannels("delay", false, token())); waitEffects(cold);
        CHECK(node(cold).channels == 0 && shownValue(cold, "delay", "mix") == 30);
        CHECK(cold.requestEditorScene(3, token()) && shownValue(cold, "delay", "mix") == 25);
        CHECK(cold.requestEditorScene(2, token()) && shownValue(cold, "delay", "mix") == 30);
    }
    // Off: each Scene keeps its Channel's values (1 and 3 on A: .4, 2 on B: .5).
    CHECK(p.requestEditorChannels("delay", false, *p.readEditorState().editToken)); waitEffects(p); settle(p);
    CHECK(node(p).channels == 0);
    CHECK_NEAR(echo(p), .5f, 1e-5);
    CHECK(scene(p, 2)); CHECK_NEAR(echo(p), .4f, 1e-5);
    CHECK(scene(p, 0)); CHECK_NEAR(echo(p), .4f, 1e-5);
    // Scene Ignore: the delay keeps .4 in every Scene and an edit is heard in all.
    CHECK(p.requestEditorSceneIgnore("delay", true, *p.readEditorState().editToken)); waitEffects(p); settle(p);
    CHECK(node(p).sceneIgnore);
    CHECK(scene(p, 1)); CHECK_NEAR(echo(p), .4f, 1e-5);
    CHECK(p.requestEditorParameter("delay", "mix", 60)); settle(p);
    CHECK(scene(p, 3)); CHECK_NEAR(echo(p), .6f, 1e-5);
    // Off: Scene 4 has its own stored value back (as it was: .25).
    CHECK(p.requestEditorSceneIgnore("delay", false, *p.readEditorState().editToken)); waitEffects(p); settle(p);
    CHECK(!node(p).sceneIgnore);
    CHECK_NEAR(echo(p), .25f, 1e-5);
    p.releaseResources();
}
// Undo past turning Scenes on keeps the Scenes, but not their choice of Channels the undo
// point has not got: Channels on (no Scenes), an edit, Scenes on, a Channel chosen, then Undo
// goes back to before the Channels without an error.
BESSEL_TEST(editor_undo_before_channels_keeps_the_scenes, "editor_effects") {
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    CHECK(insert(p, "delay.digital", "g")); impulse(p);
    const auto token = [&] { return *p.readEditorState().editToken; };
    CHECK(p.requestEditorChannels("delay", true, token())); waitEffects(p); settle(p);
    CHECK(p.requestEditorParameter("delay", "mix", 40)); settle(p);
    CHECK(scene(p, 1));
    CHECK(p.requestEditorChannel("delay", 2, token())); settle(p);
    CHECK(p.requestEditorUndo(false, token())); waitEffects(p); settle(p);
    CHECK(p.lastError().empty());
    CHECK(p.readEditorState().scenesEnabled);
    bool delay = false;
    for (const auto &n : p.readEditorState().nodes)
        if (n.instanceId == "delay") {
            delay = true;
            CHECK(n.channels == 0);
        }
    CHECK(delay);
    p.releaseResources();
}

// The Performance page: named controls of the rig's parameters, moved only within their limits;
// an undoable edit; a removed module takes its controls with it.
BESSEL_TEST(processor_performance_page_controls_stay_within_limits, "editor_effects") {
    BesselProcessor p;
    CHECK(insert(p, "delay.digital", "g"));
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    settle(p);
    const auto token = [&] { return *p.readEditorState().editToken; };
    const auto step = [&] { waitEffects(p); settle(p); settle(p); };
    const std::vector<PerformanceControl> page{{{"delay", "mix"}, "Echo", 10, 40}, {{"delay", "feedback"}, "Repeats", 0, 60}};
    // Refused: unknown, outside the range, inverted, twice, too long a label.
    CHECK(!p.requestEditorPerformanceControls({{{"delay", "nope"}, "x", 0, 1}}, token()));
    CHECK(!p.requestEditorPerformanceControls({{{"delay", "mix"}, "x", 0, 150}}, token()));
    CHECK(!p.requestEditorPerformanceControls({{{"delay", "mix"}, "x", 40, 10}}, token()));
    CHECK(!p.requestEditorPerformanceControls({page[0], page[0]}, token()));
    CHECK(!p.requestEditorPerformanceControls({{{"delay", "mix"}, std::string(40, 'x'), 0, 1}}, token()));
    CHECK(p.requestEditorPerformanceControls(page, token())); step();
    CHECK(p.readEditorState().performanceControls == page);
    CHECK(p.requestEditorPerformanceValue(0, 90)); settle(p); settle(p);
    CHECK_NEAR(shownValue(p, "delay", "mix"), 40, 1e-3); // Held to its top.
    CHECK(p.requestEditorPerformanceValue(0, 25)); settle(p); settle(p);
    CHECK_NEAR(shownValue(p, "delay", "mix"), 25, 1e-3);
    CHECK(!p.requestEditorPerformanceValue(5, 1));
    // Undo takes the page back.
    CHECK(p.requestEditorUndo(false, token())); step();
    CHECK(p.readEditorState().performanceControls.empty());
    CHECK(p.requestEditorUndo(true, token())); step();
    CHECK(p.readEditorState().performanceControls == page);
    // Removing the module removes its controls.
    CHECK(p.requestEditorGraphEdit({Kind::remove, "delay", {}, -1, {}, {}}, token())); step();
    CHECK(p.readEditorState().performanceControls.empty());
    p.releaseResources();
}

// Settings > Global Setup... opens the tuner and display page: A4, Mute / Thru, the window
// size (the next window opens at it) and the small tuner in the top bar; Restore defaults.
BESSEL_TEST(editor_global_setup_page_tuner_and_display, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    GlobalSetup().file().deleteFile();
    BesselProcessor p;
    auto editor = std::make_unique<BesselEditor>(p);
    const auto find = [&](const juce::String &id) -> juce::Component * {
        std::function<juce::Component *(juce::Component *)> walk = [&](juce::Component *c) -> juce::Component * {
            if (c->getComponentID() == id) return c;
            for (auto *child : c->getChildren()) if (auto *f = walk(child)) return f;
            return nullptr;
        };
        auto *found = walk(editor.get());
        if (!found) throw std::runtime_error("no component " + id.toStdString());
        return found;
    };
    CHECK(editor->getWidth() == 1000 && editor->getHeight() == 760);
    CHECK(editor->runMenuCommand(BesselEditor::menuGlobalSetup));
    CHECK(find("globalPanel")->isVisible());
    dynamic_cast<juce::ComboBox *>(find("globalReference"))->setSelectedId(443, juce::sendNotificationSync);
    CHECK(p.tunerReference() == 443.0 && GlobalSetup().read().tunerReference == 443.0);
    auto *mutes = dynamic_cast<juce::ToggleButton *>(find("globalMutes"));
    mutes->setToggleState(false, juce::dontSendNotification);
    mutes->onClick();
    CHECK(!p.tunerMutes() && !GlobalSetup().read().tunerMutes);
    dynamic_cast<juce::ComboBox *>(find("globalScale"))->setSelectedId(125, juce::sendNotificationSync);
    CHECK(editor->getWidth() == 1250 && editor->getHeight() == 950);
    editor->setSize(1100, 800); // Resized by hand: another setting leaves that size.
    dynamic_cast<juce::ComboBox *>(find("globalReference"))->setSelectedId(441, juce::sendNotificationSync);
    CHECK(editor->getWidth() == 1100 && editor->getHeight() == 800);
    auto *small = dynamic_cast<juce::ToggleButton *>(find("globalSmallTuner"));
    small->setToggleState(true, juce::dontSendNotification);
    small->onClick();
    editor->refreshFromProcessor();
    CHECK(find("smallTuner")->isVisible());
    editor.reset();
    {
        BesselEditor again(p); // The next window: as chosen.
        CHECK(again.getWidth() == 1250 && again.getHeight() == 950);
    }
    editor = std::make_unique<BesselEditor>(p);
    CHECK(editor->runMenuCommand(BesselEditor::menuGlobalSetup));
    dynamic_cast<juce::Button *>(find("globalPanelDefaults"))->onClick();
    CHECK(GlobalSetup().read() == GlobalSettings{} || GlobalSetup().read().device.has_value());
    CHECK(p.tunerReference() == 440.0 && p.tunerMutes());
    CHECK(editor->getWidth() == 1000 && !find("smallTuner")->isVisible());
    editor.reset();
    GlobalSetup().file().deleteFile();
}

// Appearance in Global Setup's file: read back as written; unknown or out-of-range values read
// as the defaults or brought into range.
BESSEL_TEST(global_setup_appearance_round_trips_and_clamps, "editor_effects") {
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("bessel-appearance-" + juce::String(getpid()));
    folder.deleteRecursively();
    GlobalSetup setup(folder.getChildFile("Global Setup.json"));
    GlobalSettings s;
    s.appearance = Appearance::custom;
    s.customLight = true;
    s.customAccent = 0xff8e7ce0;
    s.customTintHue = 30;
    s.customTint = 45;
    CHECK(setup.write(s));
    CHECK(setup.read() == s);
    for (const auto a : {Appearance::night, Appearance::day, Appearance::system}) {
        s.appearance = a;
        CHECK(setup.write(s) && setup.read().appearance == a);
    }
    CHECK(setup.file().replaceWithText(R"({"appearance": "sepia",
        "customAppearance": {"base": "pink", "accent": "#12345", "tintHue": 900, "tint": -5}})"));
    const auto read = setup.read();
    CHECK(read.appearance == Appearance::night && !read.customLight && read.customAccent == GlobalSettings{}.customAccent);
    CHECK(read.customTintHue == 359 && read.customTint == 0);
    CHECK(setup.file().replaceWithText(R"({"customAppearance": {"accent": "#ff00AA"}})"));
    CHECK(setup.read().customAccent == 0xffff00aau);
    folder.deleteRecursively();
}

// Every palette reads: body text and labels on the window and panels, the accent on the panels,
// text on the accent and on a bypassed module, errors and the tuner's green. Night, Day and
// custom ones over the whole hue circle, both bases and every tint (WCAG AA for text: 4.5:1;
// the green is a shape and a large note: 3:1).
BESSEL_TEST(appearance_palettes_keep_text_readable, "editor_effects") {
    std::vector<Palette> palettes{nightPalette(), dayPalette()};
    for (const bool light : {false, true})
        for (int hue = 0; hue < 360; hue += 15)
            for (const float l : {0.15f, 0.5f, 0.85f})
                for (const int tint : {0, 50, 100}) {
                    GlobalSettings g;
                    g.appearance = Appearance::custom;
                    g.customLight = light;
                    g.customAccent = juce::Colour::fromHSL(static_cast<float>(hue) / 360.0f, 0.75f, l, 1.0f).getARGB();
                    g.customTintHue = (hue * 7) % 360;
                    g.customTint = tint;
                    palettes.push_back(customPalette(g));
                }
    for (const auto &p : palettes) {
        for (const auto back : {p.background, p.panel, p.field}) {
            CHECK(contrastRatio(p.text, back) >= 7.0f);
            CHECK(contrastRatio(p.muted, back) >= 4.5f);
        }
        CHECK(contrastRatio(p.accent, p.panel) >= 4.5f && contrastRatio(p.accent, p.background) >= 4.5f);
        CHECK(contrastRatio(p.onAccent, p.accent) >= 4.5f);
        // Typing: caret and selected text (text on the accent's tint over a field).
        juce::LookAndFeel_V4 look;
        applyPalette(look, p);
        const auto selection = p.field.overlaidWith(look.findColour(juce::TextEditor::highlightColourId));
        CHECK(contrastRatio(look.findColour(juce::CaretComponent::caretColourId), p.field) >= 4.5f);
        CHECK(contrastRatio(look.findColour(juce::TextEditor::highlightedTextColourId), selection) >= 4.5f);
        CHECK(look.findColour(juce::TextEditor::focusedOutlineColourId) == p.accent);
        CHECK(contrastRatio(p.onBypassed, p.bypassed) >= 4.5f);
        CHECK(contrastRatio(p.danger, p.panel) >= 4.5f);
        CHECK(contrastRatio(p.ok, p.panel) >= 3.0f);
    }
    // Follow system: Night when the system is dark, else Day.
    GlobalSettings system;
    system.appearance = Appearance::system;
    CHECK(paletteFor(system, true) == nightPalette() && paletteFor(system, false) == dayPalette());
}

// Global Setup > Display > Appearance: the editor and its menus take the palette at once; Custom
// shows its own controls; the next window opens as chosen; Restore defaults goes back to Night.
BESSEL_TEST(editor_global_setup_appearance, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    GlobalSetup().file().deleteFile();
    useAppearance(GlobalSettings{});
    BesselProcessor p;
    auto editor = std::make_unique<BesselEditor>(p);
    const auto find = [&](const juce::String &id) -> juce::Component * {
        std::function<juce::Component *(juce::Component *)> walk = [&](juce::Component *c) -> juce::Component * {
            if (c->getComponentID() == id) return c;
            for (auto *child : c->getChildren()) if (auto *f = walk(child)) return f;
            return nullptr;
        };
        auto *found = walk(editor.get());
        if (!found) throw std::runtime_error("no component " + id.toStdString());
        return found;
    };
    const auto shows = [&](const Palette &palette) {
        auto &look = editor->getLookAndFeel();
        return currentPalette() == palette && look.findColour(juce::TextButton::buttonColourId) == palette.raised &&
               look.findColour(juce::PopupMenu::backgroundColourId) == palette.panel &&
               find("gain")->findColour(juce::Slider::textBoxBackgroundColourId) == palette.field;
    };
    CHECK(shows(nightPalette()));
    CHECK(editor->runMenuCommand(BesselEditor::menuGlobalSetup));
    auto *appearance = dynamic_cast<juce::ComboBox *>(find("globalAppearance"));
    CHECK(appearance->getSelectedId() == 1 && !find("globalCustomBase")->isVisible());
    appearance->setSelectedId(2, juce::sendNotificationSync);
    CHECK(GlobalSetup().read().appearance == Appearance::day && shows(dayPalette()));
    appearance->setSelectedId(4, juce::sendNotificationSync);
    CHECK(find("globalCustomBase")->isVisible() && find("globalAccent3")->isVisible());
    dynamic_cast<juce::Button *>(find("globalAccent1"))->onClick(); // Blue.
    dynamic_cast<juce::ComboBox *>(find("globalCustomTint"))->setSelectedId(2, juce::sendNotificationSync); // Warm.
    const auto custom = GlobalSetup().read();
    CHECK(custom.appearance == Appearance::custom && custom.customAccent == 0xff4f9de0u && custom.customTintHue == 30 &&
          custom.customTint == 45);
    CHECK(shows(customPalette(custom)));
    editor.reset();
    useAppearance(GlobalSettings{});
    editor = std::make_unique<BesselEditor>(p); // The next window: as chosen.
    CHECK(shows(customPalette(custom)));
    CHECK(editor->runMenuCommand(BesselEditor::menuGlobalSetup));
    dynamic_cast<juce::Button *>(find("globalPanelDefaults"))->onClick();
    CHECK(GlobalSetup().read().appearance == Appearance::night && shows(nightPalette()));
    appearance = dynamic_cast<juce::ComboBox *>(find("globalAppearance")); // This window's.
    // Text typed before a switch takes the new colour (a text field keeps the colour text was typed in).
    juce::TextEditor typed;
    editor->addAndMakeVisible(typed);
    typed.setBounds(0, 0, 220, 30);
    typed.setText("WWWWWWWWWW", false); // Light text on Night.
    appearance->setSelectedId(2, juce::sendNotificationSync); // Day: a white field.
    const auto image = typed.createComponentSnapshot(typed.getLocalBounds());
    int dark = 0;
    for (int y = 0; y < image.getHeight(); ++y)
        for (int x = 0; x < image.getWidth(); ++x)
            if (image.getPixelAt(x, y).getPerceivedBrightness() < .35f) ++dark;
    CHECK(dark > 100);
    editor->removeChildComponent(&typed);
    editor.reset();
    GlobalSetup().file().deleteFile();
    useAppearance(GlobalSettings{});
}

// The accent picker is a window of its own: closing the editor while it is open, then moving the
// colour, must not reach the closed editor (it is closed with the panel).
BESSEL_TEST(editor_accent_picker_outlives_nothing, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    GlobalSetup().file().deleteFile();
    GlobalSettings custom;
    custom.appearance = Appearance::custom;
    CHECK(GlobalSetup().write(custom));
    BesselProcessor p;
    auto editor = std::make_unique<BesselEditor>(p);
    std::function<juce::Component *(juce::Component *, const juce::String &)> walk =
        [&](juce::Component *c, const juce::String &id) -> juce::Component * {
        if (c->getComponentID() == id) return c;
        for (auto *child : c->getChildren()) if (auto *f = walk(child, id)) return f;
        return nullptr;
    };
    // Inside the editor (a host need not serve a window of the plug-in's own), on the panel.
    const auto picker = [&] {
        std::function<juce::CallOutBox *(juce::Component *)> box = [&](juce::Component *c) -> juce::CallOutBox * {
            if (auto *b = dynamic_cast<juce::CallOutBox *>(c)) return b;
            for (auto *child : c->getChildren()) if (auto *f = box(child)) return f;
            return nullptr;
        };
        return box(editor.get());
    };
    CHECK(editor->runMenuCommand(BesselEditor::menuGlobalSetup));
    dynamic_cast<juce::Button *>(walk(editor.get(), "globalAccentMore"))->onClick();
    juce::Component::SafePointer<juce::CallOutBox> box = picker();
    CHECK(box != nullptr);
    juce::ColourSelector *selector = nullptr;
    for (auto *child : box->getChildren())
        if (auto *s = dynamic_cast<juce::ColourSelector *>(child)) selector = s;
    CHECK(selector != nullptr);
    selector->setCurrentColour(juce::Colour(0xffd46fa8)); // Previewed, not yet saved.
    selector->dispatchPendingMessages();
    CHECK(currentPalette() == customPalette([] { GlobalSettings g; g.appearance = Appearance::custom; g.customAccent = 0xffd46fa8; return g; }()));
    CHECK(GlobalSetup().read().customAccent == GlobalSettings{}.customAccent);
    editor.reset(); // The picker is asked to close; until it does, moving it reaches nothing.
    if (box != nullptr) {
        selector->setCurrentColour(juce::Colour(0xff7dbf5a));
        selector->dispatchPendingMessages();
    }
    // Let JUCE's messages run: the box closes (and saves nothing, its panel being gone).
    for (int i = 0; i < 20 && box != nullptr; ++i) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, false);
    CHECK(box == nullptr);
    CHECK(GlobalSetup().read().customAccent == GlobalSettings{}.customAccent);
    GlobalSetup().file().deleteFile();
    useAppearance(GlobalSettings{});
}
BESSEL_TEST(editor_menu_bar, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    GlobalSetup().file().deleteFile();
    useAppearance(GlobalSettings{});
    BesselProcessor p;
    BesselEditor editor(p);
    editor.setSize(1000, 760);
    const auto find = [&](const juce::String &id) -> juce::Component * {
        std::function<juce::Component *(juce::Component *)> walk = [&](juce::Component *c) -> juce::Component * {
            if (c->getComponentID() == id) return c;
            for (auto *child : c->getChildren()) if (auto *f = walk(child)) return f;
            return nullptr;
        };
        return walk(&editor);
    };
    const auto entry = [&](std::size_t menu, int id) {
        for (const auto &e : editor.menuEntries(menu))
            if (e.kind == BesselEditor::MenuEntry::Kind::item && e.id == id) return std::optional(e);
        return std::optional<BesselEditor::MenuEntry>{};
    };
    const auto step = [&] { waitEffects(p); settle(p); settle(p); editor.refreshFromProcessor(); };
    editor.refreshFromProcessor();
    // The four menus, flat: no item opens a submenu (Logic did not deliver one's choice).
    for (const auto *name : BesselEditor::menuNames) CHECK(find("menu" + juce::String(name)) && find("menu" + juce::String(name))->isVisible());
    // Settings: appearance and window size, ticked as Global Setup has them, written the same way.
    CHECK(entry(3, BesselEditor::menuNight)->ticked && !entry(3, BesselEditor::menuDay)->ticked);
    CHECK(entry(3, BesselEditor::menuSize100)->ticked);
    CHECK(editor.runMenuCommand(BesselEditor::menuDay));
    CHECK(GlobalSetup().read().appearance == Appearance::day && currentPalette() == dayPalette());
    CHECK(entry(3, BesselEditor::menuDay)->ticked && !entry(3, BesselEditor::menuNight)->ticked);
    CHECK(editor.runMenuCommand(BesselEditor::menuSize125));
    CHECK(GlobalSetup().read().displayScale == 125 && editor.getWidth() == 1250 && editor.getHeight() == 950);
    CHECK(editor.runMenuCommand(BesselEditor::menuSize100) && editor.getWidth() == 1000);
    // Custom: chosen, and its colours are picked in the editor's Global Setup panel,
    // even where Global Setup itself opens another page (the Standalone's).
    int callbacks = 0;
    editor.setGlobalSetupCallback([&] { ++callbacks; });
    CHECK(editor.runMenuCommand(BesselEditor::menuCustom) && callbacks == 0);
    CHECK(editor.runMenuCommand(BesselEditor::menuGlobalSetup) && callbacks == 1);
    editor.setGlobalSetupCallback({});
    CHECK(GlobalSetup().read().appearance == Appearance::custom && find("globalCustomBase")->isVisible());
    find("globalPanel")->setVisible(false);
    // Tools: the tuner and the two panels, ticked while shown.
    CHECK(editor.runMenuCommand(BesselEditor::menuTuner) && entry(2, BesselEditor::menuTuner)->ticked);
    CHECK(editor.runMenuCommand(BesselEditor::menuTuner) && !entry(2, BesselEditor::menuTuner)->ticked);
    CHECK(editor.runMenuCommand(BesselEditor::menuControlMap) && entry(2, BesselEditor::menuControlMap)->ticked);
    CHECK(editor.runMenuCommand(BesselEditor::menuControlMap) && !entry(2, BesselEditor::menuControlMap)->ticked);
    // Block: the selected module's own menu, plus Undo / Redo and Move.
    CHECK(editor.requestAddModule(4, "delay.digital")); step();
    CHECK(editor.requestAddModule(5, "dynamics.gate")); step();
    dynamic_cast<juce::Button *>(find("module:delay"))->onClick(); editor.refreshFromProcessor();
    CHECK(editor.menuEntries(1)[3].kind == BesselEditor::MenuEntry::Kind::header);
    CHECK(entry(1, BesselEditor::menuUndo)->enabled && entry(1, 1000)->enabled && !entry(1, 1000)->ticked);
    CHECK(editor.runMenuCommand(1000)); step(); // Bypass.
    CHECK(shownValue(p, "delay", "bypass") == 1 && entry(1, 1000)->ticked);
    CHECK(editor.runMenuCommand(1000)); step();
    CHECK(shownValue(p, "delay", "bypass") == 0);
    CHECK(entry(1, BesselEditor::menuMoveLeft)->enabled || entry(1, BesselEditor::menuMoveRight)->enabled);
    // The menu was opened for the delay; it is gone when the item is picked:
    // nothing is run, on it or on another module.
    CHECK(editor.runMenuCommand(1001, "delay")); step(); // Remove.
    CHECK(find("module:delay") == nullptr);
    CHECK(!editor.runMenuCommand(1001, "delay") && !editor.runMenuCommand(1000, "delay"));
    CHECK(find("module:gate") != nullptr && dynamic_cast<juce::Label *>(find("assetState"))->getText().contains("rig changed"));
    // Nothing selected: the module items are not there, Move is disabled.
    CHECK(!editor.runMenuCommand(BesselEditor::menuMoveLeft, "nothing"));
    // Header and toolbar controls do not overlap one another or the grid caption.
    std::vector<juce::Component *> top;
    for (auto *c : editor.getChildren())
        if (c->isVisible() && c->getBottom() <= 124 && c->getWidth() < editor.getWidth()) top.push_back(c);
    CHECK(top.size() >= 14);
    for (std::size_t a = 0; a < top.size(); ++a)
        for (std::size_t b = a + 1; b < top.size(); ++b)
            if (top[a]->getBounds().intersects(top[b]->getBounds()))
                throw std::runtime_error("overlap: " + top[a]->getComponentID().toStdString() + " / " + top[b]->getComponentID().toStdString());
    GlobalSetup().file().deleteFile();
    useAppearance(GlobalSettings{});
}

// A cable point (shunt) is where a branch may leave or join: selecting one
// shows Branch from here / Join a cable here / Put a module here, and the
// beads where paths part and meet are worked out from the cables.
BESSEL_TEST(editor_cable_points_branch_and_join, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    BesselEditor editor(p);
    const auto step = [&] { waitEffects(p); settle(p); settle(p); editor.refreshFromProcessor(); };
    CHECK(editor.requestAddModule(gridSlot(0, 1), "utility.gain")); step();
    CHECK(editor.requestAddModule(gridSlot(0, 3), "utility.gain")); step();
    const auto child = [&](const juce::String &id) -> juce::Button & {
        for (auto *c : editor.getChildren())
            if (c->getComponentID() == id) return *dynamic_cast<juce::Button *>(c);
        throw std::runtime_error("no component " + id.toStdString());
    };
    const auto quiet = [&] {
        for (int i = 0; i < 25000 && p.readEditorState().editorBusy; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        settle(p); settle(p); editor.refreshFromProcessor();
    };
    const auto click = [&](const juce::String &id) { child(id).onClick(); quiet(); };
    const auto at = [&](std::int32_t slot) {
        for (const auto &n : p.readEditorState().nodes) if (n.slot == slot) return n.instanceId;
        return std::string{};
    };
    click("module:gain");
    CHECK(!child("branchHere").isVisible()); // Only on a cable point.
    CHECK(editor.startCable(true) && editor.finishCable({}, gridSlot(1, 2))); step();
    const auto s = at(gridSlot(1, 2));
    click(juce::String("module:") + s);
    CHECK(child("branchHere").isVisible() && child("joinHere").isVisible() && child("fillHere").isVisible());
    child("branchHere").onClick();
    CHECK(editor.cableActive());
    CHECK(editor.finishCable("gain2")); quiet(); // Split from the point into gain2.
    child("branchHere").onClick();
    CHECK(editor.finishCable({}, gridSlot(2, 3))); quiet(); // A second branch, to row C.
    const auto t = at(gridSlot(2, 3));
    CHECK(!t.empty());
    click(juce::String("module:") + t);
    child("joinHere").onClick();
    CHECK(editor.finishCable("in")); quiet(); // IN joins the cable at t.
    std::map<std::string, int> into;
    for (const auto &c : p.readEditorState().connections) ++into[c.destinationId];
    CHECK(into[t] == 2);
    // Beads: where the branch to row C turns off row B, and where it meets IN's run on row C.
    CHECK(editor.forkPoints().size() >= 2);
    p.releaseResources();
}

// IN / OUT ports: each row's marker may show any interface pair. Assigning swaps two rows;
// undo takes it back; a saved project restores it without any audio block afterwards.
BESSEL_TEST(editor_interface_ports_follow_their_rows, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    BesselEditor editor(p);
    const auto step = [&] { waitEffects(p); settle(p); settle(p); editor.refreshFromProcessor(); };
    CHECK(editor.requestAddModule(gridSlot(0, 1), "utility.gain")); step();
    const auto rows = [&] { return p.readEditorState().inputRows; };
    CHECK((rows() == std::array<std::uint8_t, 4>{0, 1, 2, 3}));
    // IN2 (the side chain) beside row A: IN1 takes row B. The main bus keeps sounding.
    CHECK(editor.assignPort(true, 0, 1)); step();
    CHECK((rows() == std::array<std::uint8_t, 4>{1, 0, 2, 3}));
    CHECK(p.readEditorState().outputRows == (std::array<std::uint8_t, 4>{0, 1, 2, 3}));
    CHECK_NEAR(impulse(p)[0], 1, 1e-5);
    // Wires from IN1 now start beside row B.
    bool fromRowB = false;
    for (const auto &wire : editor.shownState().connections) {
        const auto points = editor.wirePoints(wire);
        if (!points.empty() && std::abs(points.front().x - 46) < 1)
            fromRowB = std::abs(points.front().y - (BesselEditor::gridTop + BesselEditor::gridStepY)) < 1;
    }
    CHECK(fromRowB);
    // Undo, then redo.
    CHECK(editor.requestUndo(false)); step();
    CHECK((rows() == std::array<std::uint8_t, 4>{0, 1, 2, 3}));
    CHECK(editor.requestUndo(true)); step();
    CHECK((rows() == std::array<std::uint8_t, 4>{1, 0, 2, 3}));
    // Saved with the project; restored with no audio block after it.
    juce::MemoryBlock project; p.getStateInformation(project);
    BesselProcessor restored;
    restored.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
    CHECK(restored.lastError().empty());
    CHECK((restored.readEditorState().inputRows == std::array<std::uint8_t, 4>{1, 0, 2, 3}));
    juce::MemoryBlock again; restored.getStateInformation(again);
    CHECK(again == project);
    p.releaseResources();
}

// OUT settings: Mute silences OUT1 and shows on its marker (Mono is checked in the core tests); it is
// saved with the project and restored without an audio block.
BESSEL_TEST(editor_output_mute, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    BesselEditor editor(p);
    const auto step = [&] { waitEffects(p); settle(p); settle(p); editor.refreshFromProcessor(); };
    CHECK(editor.requestAddModule(gridSlot(0, 1), "utility.gain")); step();
    const auto out = p.readEditorState().outputs[0];
    CHECK(!out.endpointId.empty());
    const auto valueOf = [](const BesselProcessor &processor, const char *id) {
        const auto state = processor.readEditorState(); // Kept: the loop reads into it.
        for (const auto &parameter : state.outputs[0].parameters) if (parameter.id == id) return parameter.value;
        return -1.f;
    };
    const auto has = [&](const char *id) { return valueOf(p, id) >= 0; };
    CHECK(has("mute"));
    CHECK_NEAR(impulse(p)[0], 1, 1e-5);
    CHECK(p.requestEditorParameter(out.endpointId, "mute", 1)); step();
    const auto silent = impulse(p);
    CHECK(std::all_of(silent.begin(), silent.end(), [](float v) { return v == 0; })); // Ramped during the warm-up blocks.
    CHECK(valueOf(p, "mute") == 1);
    juce::MemoryBlock project; p.getStateInformation(project);
    BesselProcessor restored;
    restored.setStateInformation(project.getData(), static_cast<int>(project.getSize()));
    CHECK(restored.lastError().empty());
    CHECK(valueOf(restored, "mute") == 1);
    // Its first audio block is already silent: no fade of the restored rig gets through.
    restored.prepareToPlay(48000, 128); CHECK(restored.lastError().empty());
    {
        juce::AudioBuffer<float> audio(2, 128); juce::MidiBuffer midi;
        for (int c = 0; c < 2; ++c) for (int n = 0; n < 128; ++n) audio.setSample(c, n, .5f);
        restored.processBlock(audio, midi);
        for (int n = 0; n < 128; ++n) CHECK(audio.getSample(0, n) == 0 && audio.getSample(1, n) == 0);
    }
    restored.releaseResources();
    CHECK(p.requestEditorParameter(out.endpointId, "mute", 0)); step();
    CHECK_NEAR(impulse(p)[0], 1, 1e-5);
    p.releaseResources();
}

// Tap tempo: with no host tempo the taps set it (a 1/8 sync delay follows); taps more than
// 3 s apart start again, the last five decide, 20-300 BPM. With a host tempo, Tap is off.
BESSEL_TEST(editor_tap_tempo_drives_a_synced_delay, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    BesselEditor editor(p);
    CHECK(insert(p, "delay.digital", "g"));
    impulse(p); setDelay(p, 10, 0, .5f); impulse(p);
    CHECK(p.requestEditorParameter("delay", "division", 1)); // 1/8
    CHECK(p.requestEditorParameter("delay", "mode", 1)); impulse(p);
    CHECK(firstEcho(p, 20000) == 12000); // 120 BPM until tapped.
    CHECK(editor.tapTempoAt(1000) == 0);
    CHECK(editor.tapTempoAt(1600) == 100); // 600 ms apart.
    CHECK(editor.tapTempoAt(2200) == 100);
    impulse(p);
    CHECK(p.tempoInForce() == 100 && !p.tempoFromHost());
    CHECK(firstEcho(p, 20000) == 14400); // 1/8 at 100 BPM = 300 ms.
    CHECK(editor.tapTempoAt(9000) == 0);  // A long pause starts again.
    CHECK(editor.tapTempoAt(9020) == 300); // Clamped.
    // A clock reset (re-prepare) keeps the tapped tempo.
    p.releaseResources(); p.prepareToPlay(48000, 128); impulse(p);
    CHECK(p.tempoInForce() == 300);
    CHECK(firstEcho(p, 20000) == 4800); // The delay heard it: 1/8 at 300 BPM = 100 ms.
    // With the host's tempo, the host's wins and Tap is off.
    Tempo host; host.bpm = 150; p.setPlayHead(&host);
    impulse(p); editor.refreshFromProcessor();
    CHECK(p.tempoFromHost() && p.tempoInForce() == 150);
    for (auto *child : editor.getChildren())
        if (child->getComponentID() == "tapTempo") CHECK(!child->isEnabled());
    p.setPlayHead(nullptr);
    p.releaseResources();
}

// A click on an empty cell selects it (no menu); the block editor offers Add module.... The
// design scales evenly: in a wide window circles stay round and clicks land on their cells.
BESSEL_TEST(editor_empty_cell_selects_and_wide_window_stays_round, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    BesselEditor editor(p);
    const auto step = [&] { waitEffects(p); settle(p); settle(p); editor.refreshFromProcessor(); };
    CHECK(editor.requestAddModule(gridSlot(0, 1), "utility.gain")); step();
    for (const auto size : {juce::Point<int>{1000, 760}, juce::Point<int>{1600, 950}, juce::Point<int>{700, 1000}}) {
        editor.setSize(size.x, size.y);
        const auto scale = std::min(size.x / 1000.f, size.y / 760.f);
        const juce::Point<float> origin((size.x - 1000 * scale) / 2, (size.y - 760 * scale) / 2);
        juce::Component *gain = nullptr;
        for (auto *child : editor.getChildren()) if (child->getComponentID() == "module:gain") gain = child;
        CHECK(gain && gain->getWidth() == gain->getHeight()); // Round, not stretched.
        const auto centre = BesselEditor::cellCentre(gridSlot(0, 1));
        CHECK(std::abs(gain->getBounds().getCentreX() - (origin.x + centre.x * scale)) <= 1.5f);
        CHECK(std::abs(gain->getBounds().getCentreY() - (origin.y + centre.y * scale)) <= 1.5f);
        const auto empty = BesselEditor::cellCentre(gridSlot(1, 4));
        const juce::Point<float> at(origin.x + empty.x * scale, origin.y + empty.y * scale);
        CHECK(editor.cellAt(at.toInt()) == gridSlot(1, 4));
        const auto now = juce::Time::getCurrentTime();
        editor.mouseUp(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier,
                                        0, 0, 0, 0, 0, &editor, &editor, now, at, now, 1, false));
        editor.refreshFromProcessor();
        CHECK(editor.selectedCell() == gridSlot(1, 4));
        juce::Component *add = nullptr;
        for (auto *child : editor.getChildren()) if (child->getComponentID() == "addHere") add = child;
        CHECK(add && add->isVisible());
        dynamic_cast<juce::Button *>(gain)->onClick(); editor.refreshFromProcessor(); // Selecting a module clears it.
        CHECK(editor.selectedCell() == -1 && !add->isVisible());
    }
    p.releaseResources();
}

// Dragging a + handle draws the cable: released on a module it connects, on an empty cell it
// ends on a new shunt there, elsewhere nothing changes. A click on the handle still starts a
// cable to be ended with a second click.
// The 11-27 evening screenshot: two neighbours' ports were drawn on top of each other. Now
// a module's O and the next one's I sit side by side at the gap's middle (one O|I), and a
// real drag from the first's O released on the second's I draws the usual cable.
BESSEL_TEST(editor_neighbour_ports_sit_side_by_side, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    BesselEditor editor(p);
    const auto quiet = [&] {
        for (int i = 0; i < 25000 && p.readEditorState().editorBusy; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        settle(p); settle(p); editor.refreshFromProcessor();
    };
    CHECK(editor.requestAddModule(gridSlot(1, 2), "utility.gain")); quiet(); // No cable.
    CHECK(editor.requestAddModule(gridSlot(1, 3), "utility.gain")); quiet(); // Its neighbour, no cable.
    const auto child = [&](const juce::String &id) -> juce::Button & {
        for (auto *c : editor.getChildren())
            if (c->getComponentID() == id) return *dynamic_cast<juce::Button *>(c);
        throw std::runtime_error("no component " + id.toStdString());
    };
    const auto screen = [&](juce::Point<float> design) {
        return juce::Point<float>(design.x * editor.getWidth() / 1000.f, design.y * editor.getHeight() / 760.f);
    };
    const auto out = BesselEditor::portChip(BesselEditor::cellCentre(gridSlot(1, 2)), false);
    const auto in = BesselEditor::portChip(BesselEditor::cellCentre(gridSlot(1, 3)), true);
    CHECK(!out.intersects(in) && std::abs(out.getRight() - in.getX()) < .01f); // Touching, not overlapping.
    child("module:gain").onClick(); quiet();
    auto &handle = child("cableOut");
    CHECK(handle.getButtonText() == "O" && child("cableIn").getButtonText() == "I");
    CHECK(handle.getRight() <= juce::roundToInt(screen(in.getTopLeft()).x) + 1);
    const auto start = handle.getLocalBounds().toFloat().getCentre();
    const auto end = screen(in.getCentre()) - handle.getPosition().toFloat();
    const auto time = juce::Time::getCurrentTime();
    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto event = [&](juce::Point<float> at, bool down) {
        return juce::MouseEvent(source, at, down ? juce::ModifierKeys::leftButtonModifier : juce::ModifierKeys{},
            1.f, 0.f, 0.f, 0.f, 0.f, &handle, &handle, time, start, time, 1, at != start);
    };
    auto &component = static_cast<juce::Component &>(handle);
    component.mouseDown(event(start, true));
    component.mouseDrag(event(start + (end - start) * .5f, true));
    component.mouseDrag(event(end, true));
    component.mouseUp(event(end, false));
    quiet();
    CHECK(!editor.cableActive());
    const auto wires = p.readEditorState().connections;
    CHECK(std::any_of(wires.begin(), wires.end(), [](const Connection &c) {
        return c.sourceId == "gain" && c.destinationId == "gain2";
    }));
    p.releaseResources();
}

// The 11-28 screenshot: no Split / Merge from a module's I / O any more (a cable released on
// another module's right half is the usual cable into its input). Each row's path has a grey
// Split and Merge point, dragged with the real mouse onto a point of the row above or below.
BESSEL_TEST(editor_drag_split_and_merge_points, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    BesselEditor editor(p);
    const auto quiet = [&] {
        for (int i = 0; i < 25000 && p.readEditorState().editorBusy; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        settle(p); settle(p); editor.refreshFromProcessor();
    };
    CHECK(editor.requestAddModule(gridSlot(0, 2), "utility.gain")); quiet(); // On the main path.
    CHECK(editor.requestAddModule(gridSlot(1, 1), "utility.gain")); quiet(); // Row B, no cable.
    CHECK(editor.requestAddModule(gridSlot(1, 4), "utility.gain")); quiet(); // Row B, no cable.
    CHECK(editor.requestGraphEdit({EditorGraphEdit::Kind::connect, "gain2", "gain3", -1, {}, {}})); quiet();
    // Row D, two rows below row B, has points of its own (gaps 3 and 4).
    CHECK(editor.requestAddModule(gridSlot(3, 2), "utility.gain")); quiet();
    CHECK(editor.requestAddModule(gridSlot(3, 4), "utility.gain")); quiet();
    CHECK(editor.requestGraphEdit({EditorGraphEdit::Kind::connect, "gain4", "gain5", -1, {}, {}})); quiet();
    const auto child = [&](const juce::String &id) -> juce::Component & {
        for (auto *c : editor.getChildren())
            if (c->getComponentID() == id) return *c;
        throw std::runtime_error("no component " + id.toStdString());
    };
    const auto screen = [&](juce::Point<float> design) {
        return juce::Point<float>(design.x * editor.getWidth() / 1000.f, design.y * editor.getHeight() / 760.f);
    };
    const auto drag = [&](juce::Component &from, juce::Point<float> editorTarget) {
        const auto start = from.getLocalBounds().toFloat().getCentre();
        const auto end = editorTarget - from.getPosition().toFloat();
        const auto time = juce::Time::getCurrentTime();
        const auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto event = [&](juce::Point<float> at, bool down) {
            return juce::MouseEvent(source, at, down ? juce::ModifierKeys::leftButtonModifier : juce::ModifierKeys{},
                1.f, 0.f, 0.f, 0.f, 0.f, &from, &from, time, start, time, 1, at != start);
        };
        from.mouseDown(event(start, true));
        from.mouseDrag(event(start + (end - start) * .5f, true));
        from.mouseDrag(event(end, true));
        from.mouseUp(event(end, false));
        quiet();
    };
    const auto feeds = [&](const std::string &id) {
        std::size_t n = 0;
        for (const auto &c : p.readEditorState().connections) n += c.sourceId == id;
        return n;
    };
    const auto rowB = [&] {
        for (const auto &path : p.readEditorState().paths) if (path.row == 1) return path;
        return GridPath{};
    };
    // gain's O released on gain3's right half: the usual cable into gain3, not a join.
    dynamic_cast<juce::Button &>(child("module:gain")).onClick(); quiet();
    const auto before = feeds("gain");
    drag(child("cableOut"), screen(BesselEditor::cellCentre(gridSlot(1, 4)) + juce::Point<float>(20, 0)));
    CHECK(feeds("gain3") == 0 && feeds("gain") == before + 1);
    CHECK(editor.requestUndo(false)); quiet();
    // Row B's path runs from column 1 to 4, its Split and Merge on its own row.
    CHECK(rowB().first == 1 && rowB().last == 4 && !rowB().split && !rowB().merge);
    auto &split = child("split_1");
    auto &merge = child("merge_1");
    CHECK(split.isVisible() && merge.isVisible() && !child("split_2").isVisible());
    // The Split onto row A's point before gain (gap 2): row B takes the signal there.
    drag(split, screen(BesselEditor::gapPoint(0, 2)));
    CHECK(rowB().split == (PathJoint{0, 2}));
    // The Merge onto row A's point after gain (gap 5): gain3 sends into row A there.
    drag(merge, screen(BesselEditor::gapPoint(0, 5)));
    CHECK(rowB().merge == (PathJoint{0, 5}) && feeds("gain3") == 1);
    // The handle now sits by that point; dragged on to gap 7 it moves there.
    CHECK(merge.getBounds().getCentre().toFloat().getDistanceFrom(screen(BesselEditor::gapPoint(0, 5))) < 20);
    drag(merge, screen(BesselEditor::gapPoint(0, 7)));
    CHECK(rowB().merge == (PathJoint{0, 7}));
    // Undo takes the move back.
    CHECK(editor.requestUndo(false)); quiet();
    CHECK(rowB().merge == (PathJoint{0, 5}));
    // Released away from any point, or on a point of row D (two rows away): nothing changes.
    const auto rig = p.readEditorState().connections;
    drag(merge, screen(BesselEditor::cellCentre(gridSlot(3, 9))));
    CHECK(std::any_of(p.readEditorState().paths.begin(), p.readEditorState().paths.end(), [](const GridPath &path) {
        return path.row == 3 && std::find(path.points.begin(), path.points.end(), 3) != path.points.end();
    }));
    drag(split, screen(BesselEditor::gapPoint(3, 3)));
    CHECK(p.readEditorState().connections == rig);
    // Back onto its own row's end: row B's Merge is its own again (no OUT there: unconnected).
    drag(merge, screen(BesselEditor::gapPoint(1, 5)));
    CHECK(!rowB().merge && feeds("gain3") == 0);
    p.releaseResources();
}

BESSEL_TEST(editor_drag_a_handle_to_draw_a_cable, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    BesselEditor editor(p);
    const auto quiet = [&] {
        for (int i = 0; i < 25000 && p.readEditorState().editorBusy; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        settle(p); settle(p); editor.refreshFromProcessor();
    };
    CHECK(editor.requestAddModule(gridSlot(0, 1), "utility.gain")); quiet();
    CHECK(editor.requestAddModule(gridSlot(0, 3), "utility.gain")); quiet();
    const auto child = [&](const juce::String &id) -> juce::Button & {
        for (auto *c : editor.getChildren())
            if (c->getComponentID() == id) return *dynamic_cast<juce::Button *>(c);
        throw std::runtime_error("no component " + id.toStdString());
    };
    const auto screen = [&](juce::Point<float> design) { // The default window is the design size.
        return juce::Point<float>(design.x * editor.getWidth() / 1000.f, design.y * editor.getHeight() / 760.f);
    };
    const auto drag = [&](juce::Component &from, juce::Point<float> editorTarget) {
        const auto start = from.getLocalBounds().toFloat().getCentre();
        const auto end = editorTarget - from.getPosition().toFloat();
        const auto time = juce::Time::getCurrentTime();
        const auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto event = [&](juce::Point<float> at, bool down) {
            return juce::MouseEvent(source, at, down ? juce::ModifierKeys::leftButtonModifier : juce::ModifierKeys{},
                1.f, 0.f, 0.f, 0.f, 0.f, &from, &from, time, start, time, 1, at != start);
        };
        from.mouseDown(event(start, true));
        from.mouseDrag(event(start + (end - start) * .5f, true)); // Past 6 px: the cable follows.
        CHECK(editor.cableActive());
        from.mouseDrag(event(end, true));
        from.mouseUp(event(end, false));
        quiet();
    };
    const auto shunts = [&] {
        const auto nodes = p.readEditorState().nodes;
        return std::count_if(nodes.begin(), nodes.end(), [](const EditorNode &n) { return n.typeId == "utility.shunt"; });
    };
    child("module:gain").onClick(); quiet();
    // To an empty cell in row B: a shunt lands there.
    drag(child("cableOut"), screen(BesselEditor::cellCentre(gridSlot(1, 2))));
    CHECK(!editor.cableActive() && shunts() == 1);
    // Released outside the grid: cancelled, nothing changes.
    const auto before = p.readEditorState().connections;
    drag(child("cableOut"), screen({500, 20}));
    CHECK(!editor.cableActive() && p.readEditorState().connections == before);
    // From the shunt into gain2: connected (gain2 now takes two cables).
    for (const auto &n : p.readEditorState().nodes)
        if (n.typeId == "utility.shunt") { child(juce::String("module:") + n.instanceId).onClick(); quiet(); }
    drag(child("cableOut"), screen(BesselEditor::cellCentre(gridSlot(0, 3))));
    std::size_t intoGain2 = 0;
    for (const auto &c : p.readEditorState().connections) intoGain2 += c.destinationId == "gain2";
    CHECK(intoGain2 == 2);
    // A click still starts a cable for a second click.
    child("cableOut").onClick();
    CHECK(editor.cableActive());
    CHECK(editor.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)) && !editor.cableActive());
    p.releaseResources();
}

// Changing your mind mid-drag: released back on the + handle or the module's own cell, the
// cable is cancelled and the rig is unchanged (the chain cable next to it stays, no refusal).
BESSEL_TEST(editor_drag_back_onto_the_start_cancels, "editor_effects") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    BesselEditor editor(p);
    const auto quiet = [&] {
        for (int i = 0; i < 25000 && p.readEditorState().editorBusy; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        settle(p); settle(p); editor.refreshFromProcessor();
    };
    CHECK(editor.requestAddModule(gridSlot(0, 1), "utility.gain")); quiet();
    CHECK(editor.requestAddModule(gridSlot(0, 2), "utility.gain")); quiet(); // Right next to it.
    const auto child = [&](const juce::String &id) -> juce::Button & {
        for (auto *c : editor.getChildren())
            if (c->getComponentID() == id) return *dynamic_cast<juce::Button *>(c);
        throw std::runtime_error("no component " + id.toStdString());
    };
    const auto drag = [&](juce::Component &from, std::vector<juce::Point<float>> editorPath) {
        const auto start = from.getLocalBounds().toFloat().getCentre();
        const auto time = juce::Time::getCurrentTime();
        const auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto event = [&](juce::Point<float> at, bool down) {
            return juce::MouseEvent(source, at, down ? juce::ModifierKeys::leftButtonModifier : juce::ModifierKeys{},
                1.f, 0.f, 0.f, 0.f, 0.f, &from, &from, time, start, time, 1, at != start);
        };
        from.mouseDown(event(start, true));
        juce::Point<float> at = start;
        for (const auto point : editorPath) { at = point - from.getPosition().toFloat(); from.mouseDrag(event(at, true)); }
        from.mouseUp(event(at, false));
        quiet();
    };
    child("module:gain").onClick(); quiet();
    auto &out = child("cableOut");
    const auto before = p.readEditorState().connections;
    const auto handleCentre = out.getBounds().toFloat().getCentre();
    // Out 40 px and back onto the handle itself.
    drag(out, {handleCentre + juce::Point<float>(0, 40), handleCentre + juce::Point<float>(1, 1)});
    CHECK(!editor.cableActive() && p.readEditorState().connections == before);
    // Out and back onto the module's own cell.
    const auto own = BesselEditor::cellCentre(gridSlot(0, 1));
    const juce::Point<float> ownScreen(own.x * editor.getWidth() / 1000.f, (own.y + 20) * editor.getHeight() / 760.f);
    drag(out, {handleCentre + juce::Point<float>(0, 40), ownScreen});
    CHECK(!editor.cableActive() && p.readEditorState().connections == before);
    CHECK(p.readEditorState().error.empty());
    p.releaseResources();
}

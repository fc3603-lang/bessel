#include "BesselProcessor.hpp"
#include "BesselEditor.hpp"
#include "HostState.hpp"
#include "support/test_modules.hpp"
#include <chrono>
#include <bit>
#include <filesystem>
#include <fstream>
#include <unistd.h>
#include <thread>
using namespace bessel;
using namespace bessel::desktop;
using namespace bessel::test;
namespace {
void waitRouting(BesselProcessor &p, bool success = true) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(25);
    while (p.readEditorState().editorBusy && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    CHECK(!p.readEditorState().editorBusy);
    if (success) CHECK(p.lastError().empty());
}
void routingAudio(BesselProcessor &p, unsigned blocks = 1) {
    juce::AudioBuffer<float> audio(2,128); juce::MidiBuffer midi;
    for (unsigned b=0;b<blocks;++b) { audio.clear(); p.processBlock(audio,midi); }
}
void routingRestore(BesselProcessor &p,const HostState &state) {
    const auto encoded=encodeHostState(state); CHECK(encoded);
    p.setStateInformation(encoded.value->data(),static_cast<int>(encoded.value->size()));
}
HostState routingSaved(BesselProcessor &p) {
    juce::MemoryBlock bytes;p.getStateInformation(bytes);
    auto decoded=decodeHostState({static_cast<const char *>(bytes.getData()),bytes.getSize()});
    CHECK(decoded);return *decoded.value;
}
#if BESSEL_TEST_EDITOR_USER_ASSETS
void routingAssets(BesselProcessor &p) {
    CHECK(p.requestEditorAssets(BESSEL_USER_NAM_FIXTURE_PATH,BESSEL_USER_IR_FIXTURE_PATH));
    waitRouting(p); CHECK(p.readEditorState().swapToken);
}
#endif
}
BESSEL_TEST(editor_routing_missing_assets_and_empty_foreign_tokens_reject,"editor_routing") {
    BesselProcessor p,other; CHECK(!p.readEditorState().swapToken);
    CHECK(!p.requestEditorSwapAssets({}));
    CHECK(!p.requestEditorSwapAssets({1,1,1,1,1}));
    p.prepareToPlay(48000,128);CHECK(p.lastError().empty());
    CHECK(!p.readEditorState().swapToken);CHECK(!p.requestEditorSwapAssets({}));
    CHECK(p.readEditorState().assetOrder==SerialAssetOrder::ampThenCab);
    CHECK(p.readEditorState().supportedGain); CHECK(!other.readEditorState().swapToken);
}
#if BESSEL_TEST_EDITOR_USER_ASSETS
BESSEL_TEST(editor_routing_off_swap_preserves_graph_identity_host_values_and_positions,"editor_routing") {
    BesselProcessor p; routingAssets(p);p.getParameters()[0]->setValue(.5625f);
    for(int i=1;i<128;++i)p.getParameters()[i]->setValue(static_cast<float>(i)/128.f);
    const auto before=p.snapshotEditorPresetForSave();CHECK(before);
    const auto token=*p.readEditorState().swapToken;
    CHECK(p.requestEditorSwapAssets(token));waitRouting(p);
    const auto shown=p.readEditorState();CHECK(!shown.prepared && !shown.pending);
    CHECK(shown.assetOrder==SerialAssetOrder::cabThenAmp);CHECK(shown.swapToken);
    CHECK(!p.requestEditorSwapAssets(token));
    auto after=p.snapshotEditorPresetForSave();CHECK(after);
    CHECK(after.value->assets==before.value->assets);
    CHECK(after.value->controls==before.value->controls);
    for(int i=0;i<128;++i)CHECK_NEAR(p.getParameters()[i]->getValue(),i?static_cast<float>(i)/128.f:.5625f,1e-7);
    for(const auto &node:after.value->graph.nodes) {
        // The two exchanged cells.
        for(const auto &was:before.value->graph.nodes) {
            if(node.instanceId=="amp"&&was.instanceId=="cab")CHECK(node.layoutSlot==was.layoutSlot);
            if(node.instanceId=="cab"&&was.instanceId=="amp")CHECK(node.layoutSlot==was.layoutSlot);
        }
    }
    CHECK(p.requestEditorSwapAssets(*shown.swapToken));waitRouting(p);
    CHECK(p.readEditorState().assetOrder==SerialAssetOrder::ampThenCab);
}
#endif

// Generic graph editing needs no amp model: a half-gain IR stands in for any
// single-path module. Order-dependent audio is covered with real assets in
// the editor_routing_reference group.
namespace {
struct RoutingIr {
    std::filesystem::path directory, file;
    RoutingIr() {
        auto pattern = (std::filesystem::temp_directory_path() / "bessel-routing-XXXXXX").string();
        std::vector<char> chars(pattern.begin(), pattern.end()); chars.push_back(0);
        CHECK(::mkdtemp(chars.data())); directory = chars.data(); file = directory / "half.wav";
        std::string bytes = "RIFF";
        const auto little = [&](std::uint32_t v, unsigned n) {
            for (unsigned i = 0; i < n; ++i) bytes.push_back(static_cast<char>(v >> (8 * i)));
        };
        // Three taps of unit energy (0.5, sqrt 0.375, -sqrt 0.375): played as written.
        little(48, 4); bytes += "WAVEfmt "; little(16, 4); little(3, 2); little(1, 2);
        little(48000, 4); little(48000 * 4, 4); little(4, 2); little(32, 2);
        bytes += "data"; little(12, 4); little(std::bit_cast<std::uint32_t>(.5f), 4);
        little(std::bit_cast<std::uint32_t>(0.61237244f), 4); little(std::bit_cast<std::uint32_t>(-0.61237244f), 4);
        std::ofstream out(file, std::ios::binary); out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        CHECK(out);
    }
    ~RoutingIr() { std::error_code ignored; std::filesystem::remove_all(directory, ignored); }
};
std::vector<std::string> shownIds(const EditorState &state) {
    std::vector<std::string> ids;
    for (const auto &node : state.nodes) ids.push_back(node.instanceId);
    return ids;
}
std::int32_t shownSlot(const EditorState &state, std::string_view id) {
    for (const auto &node : state.nodes) if (node.instanceId == id) return node.slot;
    return -99;
}
float settled(BesselProcessor &p) {
    juce::AudioBuffer<float> audio(2, 128); juce::MidiBuffer midi;
    for (int block = 0; block < 4; ++block) {
        for (int c = 0; c < 2; ++c) std::fill_n(audio.getWritePointer(c), 128, .25f);
        p.processBlock(audio, midi);
    }
    for (int n = 0; n < 128; ++n) CHECK_NEAR(audio.getSample(1, n), audio.getSample(0, 127), 1e-6);
    return audio.getSample(0, 127);
}
using Kind = EditorGraphEdit::Kind;
}

// The input level "g" lives in the IN marker and is not a grid module; a
// second gain module ("gain", 1 x) is the swap partner here.
namespace {
void addGain(BesselProcessor &p) {
    const auto shown = p.readEditorState(); CHECK(shown.editToken);
    // Cell 0 is left of the cab's cell, so the chain is g -> gain -> cab.
    CHECK(p.requestEditorGraphEdit({Kind::insert, "g", {}, 0, "utility.gain", {}, {}}, *shown.editToken));
    waitRouting(p);
}
}
BESSEL_TEST(editor_routing_generic_swap_place_remove_off_and_stale_tokens, "editor_routing") {
    RoutingIr ir; BesselProcessor p, other;
    p.getParameters()[0]->setValue(.5625f); // 2 x
    CHECK(p.requestEditorAssets({}, ir.file.string())); waitRouting(p);
    addGain(p);
    auto shown = p.readEditorState();
    CHECK(shownIds(shown) == std::vector<std::string>({"g", "gain", "cab"}));
    const auto gainCell = shownSlot(shown, "gain"), cabCell = shownSlot(shown, "cab");
    CHECK(shownSlot(shown, "g") == -1 && gainCell >= 0 && cabCell >= 0 && gainCell != cabCell);
    CHECK(shown.editToken && !shown.swapToken); // The amp/cab shortcut needs both modules.
    CHECK(shown.inputId == "in" && shown.outputId == "out" && shown.connections.size() == 4);
    const auto first = *shown.editToken;
    CHECK(!p.requestEditorGraphEdit({Kind::swap, "gain", "cab", -1, {}, {}}, {}));
    CHECK(!p.requestEditorGraphEdit({Kind::swap, "gain", "cab", -1, {}, {}}, *other.readEditorState().editToken));
    CHECK(!p.requestEditorGraphEdit({Kind::swap, "gain", "missing", -1, {}, {}}, first));
    CHECK(!p.requestEditorGraphEdit({Kind::swap, "gain", "in", -1, {}, {}}, first));
    CHECK(!p.requestEditorGraphEdit({Kind::place, "cab", {}, gainCell, {}, {}}, first)); // Occupied.
    // The input level is not moved, swapped, placed, branched or removed.
    CHECK(!p.requestEditorGraphEdit({Kind::swap, "g", "cab", -1, {}, {}}, first));
    CHECK(!p.requestEditorGraphEdit({Kind::place, "g", {}, 30, {}, {}}, first));
    CHECK(!p.requestEditorGraphEdit({Kind::branch, "g", {}, -1, {}, {}}, first));
    CHECK(!p.requestEditorGraphEdit({Kind::remove, "g", {}, -1, {}, {}}, first));
    CHECK(shownIds(p.readEditorState()) == std::vector<std::string>({"g", "gain", "cab"}));
    CHECK(p.requestEditorGraphEdit({Kind::swap, "gain", "cab", -1, {}, {}}, first)); waitRouting(p);
    shown = p.readEditorState();
    CHECK(shownIds(shown) == std::vector<std::string>({"g", "cab", "gain"}));
    CHECK(shownSlot(shown, "gain") == cabCell && shownSlot(shown, "cab") == gainCell);
    CHECK(shown.cabPath == ir.file.string());
    CHECK(shown.editToken && !(*shown.editToken == first));
    CHECK(!p.requestEditorGraphEdit({Kind::swap, "gain", "cab", -1, {}, {}}, first)); // Stale.
    // Cell 23 is in the last column, later than gain's: cab moves behind it.
    CHECK(p.requestEditorGraphEdit({Kind::place, "cab", {}, 23, {}, {}}, *shown.editToken)); waitRouting(p);
    shown = p.readEditorState();
    CHECK(shownIds(shown) == std::vector<std::string>({"g", "gain", "cab"}));
    CHECK(shownSlot(shown, "cab") == 23 && shownSlot(shown, "gain") == cabCell);
    CHECK_NEAR(p.getParameters()[0]->getValue(), .5625f, 1e-7);
    // Project state keeps order, cells and the level host value in a new instance.
    BesselProcessor restored; routingRestore(restored, routingSaved(p));
    CHECK(restored.lastError().empty());
    auto again = restored.readEditorState();
    CHECK(shownIds(again) == std::vector<std::string>({"g", "gain", "cab"}) && shownSlot(again, "cab") == 23);
    restored.prepareToPlay(48000, 128); CHECK(restored.lastError().empty());
    CHECK_NEAR(settled(restored), .25f, 1e-6); // .25 x half IR x 2
    CHECK(p.requestEditorGraphEdit({Kind::remove, "cab", {}, -1, {}, {}}, *shown.editToken)); waitRouting(p);
    CHECK(shownIds(p.readEditorState()) == std::vector<std::string>({"g", "gain"}));
    CHECK(p.readEditorState().cabPath.empty());
}

BESSEL_TEST(editor_routing_prepared_swap_applies_at_audio_boundary_and_follows_buses, "editor_routing") {
    RoutingIr ir; BesselProcessor p;
    p.getParameters()[0]->setValue(.5625f);
    CHECK(p.requestEditorAssets({}, ir.file.string())); waitRouting(p);
    addGain(p);
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    CHECK_NEAR(settled(p), .25f, 1e-6);
    const auto generation = p.readAppliedState()->applied.generation;
    auto shown = p.readEditorState(); CHECK(shown.prepared && shown.editToken);
    const auto gainCell = shownSlot(shown, "gain"), cabCell = shownSlot(shown, "cab");
    CHECK(p.requestEditorGraphEdit({Kind::swap, "gain", "cab", -1, {}, {}}, *shown.editToken)); waitRouting(p);
    // Accepted is not applied: the old order stays shown until audio commits.
    auto waiting = p.readEditorState();
    CHECK(waiting.pending && !waiting.editToken);
    CHECK(shownIds(waiting) == std::vector<std::string>({"g", "gain", "cab"}));
    CHECK(p.readAppliedState()->applied.generation == generation);
    // A host write while the new rig waits must survive its application.
    p.getParameters()[0]->setValue(.59375f); // 3 x
    CHECK_NEAR(settled(p), .375f, 1e-6);
    shown = p.readEditorState();
    CHECK(!shown.pending && shown.editToken);
    CHECK(shownIds(shown) == std::vector<std::string>({"g", "cab", "gain"}));
    CHECK(p.readAppliedState()->applied.generation > generation);
    CHECK(shown.appliedGain); CHECK_NEAR(*shown.appliedGain, 3, 1e-6);
    // Renegotiated buses keep the edited order instead of rebuilding a default chain.
    p.releaseResources();
    auto buses = p.getBusesLayout();
    buses.inputBuses.set(0, juce::AudioChannelSet::mono());
    CHECK(p.setBusesLayout(buses));
    p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
    shown = p.readEditorState();
    CHECK(shownIds(shown) == std::vector<std::string>({"g", "cab", "gain"}));
    CHECK(shownSlot(shown, "cab") == gainCell && shownSlot(shown, "gain") == cabCell);
    // A host restore invalidates tokens captured before it.
    const auto before = *shown.editToken;
    routingRestore(p, routingSaved(p)); routingAudio(p, 4);
    CHECK(!p.requestEditorGraphEdit({Kind::swap, "gain", "cab", -1, {}, {}}, before));
    CHECK(shownIds(p.readEditorState()) == std::vector<std::string>({"g", "cab", "gain"}));
}

// Pointer and keyboard paths must reach the same command; a drop is a request,
// and the picture follows only the processor's readback.
BESSEL_TEST(editor_routing_drag_and_move_buttons_use_the_graph_command, "editor_routing") {
    juce::ScopedJuceInitialiser_GUI gui;
    RoutingIr ir; BesselProcessor p;
    CHECK(p.requestEditorAssets({}, ir.file.string())); waitRouting(p);
    addGain(p);
    BesselEditor editor(p);
    const auto find = [&](const juce::String &id) {
        std::function<juce::Component *(juce::Component &)> search = [&](juce::Component &root) -> juce::Component * {
            if (root.getComponentID() == id) return &root;
            for (auto *child : root.getChildren()) if (auto *found = search(*child)) return found;
            return nullptr;
        };
        auto *found = search(editor); CHECK(found); return found;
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
        if (end != start) from.mouseDrag(event(end, true));
        from.mouseUp(event(end, false));
    };
    const juce::String gainId = "module:gain";
    auto *level = find("moduleGain"), *gain = find(gainId), *cab = find("moduleCab");
    CHECK(level->isVisible() && gain->isVisible() && cab->isVisible());
    CHECK(level->getX() < gain->getX() && gain->getX() < cab->getX());
    // The IN marker holds the input level: dragging it does nothing.
    const auto levelAt = level->getBounds();
    drag(*level, cab->getBounds().toFloat().getCentre());
    CHECK(!p.readEditorState().editorBusy); editor.refreshFromProcessor();
    CHECK(shownIds(p.readEditorState()) == std::vector<std::string>({"g", "gain", "cab"}));
    CHECK(find("moduleGain")->getBounds() == levelAt);
    drag(*cab, gain->getBounds().toFloat().getCentre()); waitRouting(p); editor.refreshFromProcessor();
    CHECK(shownIds(p.readEditorState()) == std::vector<std::string>({"g", "cab", "gain"}));
    CHECK(find("moduleCab")->getX() < find(gainId)->getX());
    // Dropping on an empty cell (row C) moves the layout only.
    const auto cellBefore = shownSlot(p.readEditorState(), "gain");
    drag(*find(gainId), {find(gainId)->getBounds().toFloat().getCentreX(),
                         editor.getHeight() * (BesselEditor::gridTop + 2 * BesselEditor::gridStepY) / 760});
    waitRouting(p); editor.refreshFromProcessor();
    CHECK(shownSlot(p.readEditorState(), "gain") == cellBefore + 16);
    CHECK(shownIds(p.readEditorState()) == std::vector<std::string>({"g", "cab", "gain"}));
    // A press and release without movement only selects.
    drag(*find("moduleCab"), find("moduleCab")->getBounds().toFloat().getCentre());
    CHECK(!p.readEditorState().editorBusy);
    CHECK(shownIds(p.readEditorState()) == std::vector<std::string>({"g", "cab", "gain"}));
    auto *next = dynamic_cast<juce::Button *>(find("swapNext")); CHECK(next);
    CHECK(next->isVisible() && next->isEnabled()); // cab is selected and first on the grid.
    CHECK(!dynamic_cast<juce::Button *>(find("swapPrev"))->isEnabled()); // Not past the input level.
    next->onClick(); waitRouting(p); editor.refreshFromProcessor();
    CHECK(shownIds(p.readEditorState()) == std::vector<std::string>({"g", "gain", "cab"}));
    CHECK(dynamic_cast<juce::Button *>(find("moduleCab"))->getToggleState()); // Selection follows the module.
    CHECK(!next->isEnabled());
    CHECK(editor.requestGraphEdit({Kind::remove, "cab", {}, -1, {}, {}})); waitRouting(p);
    editor.refreshFromProcessor();
    CHECK(!find("moduleCab")->isVisible());
}

// Manual visual aid, not an acceptance test: renders the real editor component
// off screen to PNG files for review. Run explicitly, never from CTest:
//   BESSEL_EDITOR_SNAPSHOT_DIR=/some/dir bessel_editor_tests --group editor_snapshot
// A picture cannot prove sound or host behaviour.
#include "BesselEditor.hpp"
#include "ModelBrowser.hpp"
#include "bessel/application/graph_edit.hpp"
#include <cmath>
#include "support/test_harness.hpp"
#include <bit>
#include <chrono>
#include <cstdlib>
#include <thread>

using namespace bessel;
using namespace bessel::desktop;
namespace {
void save(BesselEditor &editor, const juce::File &directory, const char *name) {
    editor.refreshFromProcessor();
    const auto image = editor.createComponentSnapshot(editor.getLocalBounds(), true, 2.0f);
    const auto file = directory.getChildFile(juce::String(name) + ".png");
    file.deleteFile();
    juce::FileOutputStream out(file);
    CHECK(out.openedOk());
    CHECK(juce::PNGImageFormat().writeImageToStream(image, out));
}
void wait(BesselProcessor &p) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(25);
    while (p.readEditorState().editorBusy && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    CHECK(!p.readEditorState().editorBusy);
}
}
BESSEL_TEST(editor_snapshot_writes_review_images, "editor_snapshot") {
    const char *target = std::getenv("BESSEL_EDITOR_SNAPSHOT_DIR");
    CHECK(target && *target); // Explicit output directory required.
    const juce::File directory(juce::String::fromUTF8(target));
    CHECK(directory.createDirectory().wasOk());
    juce::ScopedJuceInitialiser_GUI gui;
    juce::TemporaryFile ir(".wav");
    juce::MemoryOutputStream wav;
    wav.write("RIFF", 4); wav.writeInt(48); wav.write("WAVEfmt ", 8); wav.writeInt(16);
    wav.writeShort(3); wav.writeShort(1); wav.writeInt(48000); wav.writeInt(192000);
    wav.writeShort(4); wav.writeShort(32); wav.write("data", 4); wav.writeInt(12);
    wav.writeInt(static_cast<int>(std::bit_cast<std::uint32_t>(.5f)));
    wav.writeInt(static_cast<int>(std::bit_cast<std::uint32_t>(0.61237244f)));
    wav.writeInt(static_cast<int>(std::bit_cast<std::uint32_t>(-0.61237244f)));
    CHECK(ir.getFile().replaceWithData(wav.getData(), wav.getDataSize()));
    BesselProcessor p;
    BesselEditor editor(p);
    save(editor, directory, "1-default");
    CHECK(p.requestEditorAssets({}, ir.getFile().getFullPathName().toStdString())); wait(p);
    save(editor, directory, "2-gain-cab");
    using Kind = EditorGraphEdit::Kind;
    CHECK(editor.requestAddModule(5, "drive.overdrive")); wait(p);
    CHECK(editor.requestGraphEdit({Kind::swap, "drive", "cab", -1, {}, {}})); wait(p);
    editor.refreshFromProcessor();
    for (auto *child : editor.getChildren())
        if (child->getComponentID() == "module:drive") dynamic_cast<juce::Button *>(child)->onClick();
    save(editor, directory, "3-swapped"); // Drive selected: its model selector shows.
    CHECK(editor.requestGraphEdit({Kind::place, "drive", {}, 13, {}, {}})); wait(p);
    save(editor, directory, "4-moved-to-row-b");
    editor.setSize(600, 600);
    save(editor, directory, "5-minimum-window");

    BesselProcessor effects;
    BesselEditor effectsEditor(effects);
    CHECK(effectsEditor.requestAddModule(0, "dynamics.gate")); wait(effects);
    CHECK(effectsEditor.requestAddModule(3, "eq.parametric")); wait(effects);
    CHECK(effectsEditor.requestAddModule(5, "delay.digital")); wait(effects);
    CHECK(effects.requestEditorParameter("delay", "mix", .45f));
    effectsEditor.refreshFromProcessor();
    for (auto *child : effectsEditor.getChildren())
        if (child->getComponentID() == "module:delay")
            dynamic_cast<juce::Button *>(child)->onClick();
    save(effectsEditor, directory, "6-effects-delay-selected");
    effectsEditor.setSize(600, 600);
    save(effectsEditor, directory, "7-effects-minimum-window");

    BesselProcessor board;
    BesselEditor boardEditor(board);
    std::int32_t slot = 0;
    for (const char *type : {"dynamics.gate", "dynamics.compressor", "drive.overdrive", "eq.parametric"}) {
        CHECK(boardEditor.requestAddModule(slot, type)); wait(board);
        slot += slot == 0 ? 2 : 1; // Slot 1 holds the default Gain.
    }
    for (const char *type : {"modulation.chorus", "delay.digital", "reverb.room"}) {
        CHECK(boardEditor.requestAddModule(slot++, type)); wait(board);
    }
    CHECK(board.requestEditorAutomation("comp", "threshold", true));
    CHECK(board.requestEditorAutomation("comp", "makeup", true));
    boardEditor.refreshFromProcessor();
    for (auto *child : boardEditor.getChildren())
        if (child->getComponentID() == "module:comp")
            dynamic_cast<juce::Button *>(child)->onClick();
    save(boardEditor, directory, "8-full-board-compressor-selected");

    // Parallel routing: delay and reverb side by side after the drive, and an
    // empty second path beside the gate.
    BesselProcessor parallel;
    BesselEditor parallelEditor(parallel);
    using Kind = EditorGraphEdit::Kind;
    CHECK(parallelEditor.requestAddModule(2, "drive.overdrive")); wait(parallel);
    CHECK(parallelEditor.requestAddModule(4, "delay.digital")); wait(parallel);
    CHECK(parallelEditor.requestAddModule(6, "eq.parametric")); wait(parallel);
    CHECK(parallelEditor.requestGraphEdit({Kind::branch, "delay", {}, -1, {}, {}})); wait(parallel);
    parallelEditor.refreshFromProcessor();
    CHECK(parallelEditor.requestAddModule(12, "reverb.room")); wait(parallel);
    CHECK(parallelEditor.requestAddModule(0, "dynamics.gate")); wait(parallel);
    CHECK(parallelEditor.requestGraphEdit({Kind::branch, "gate", {}, -1, {}, {}})); wait(parallel);
    parallelEditor.refreshFromProcessor();
    save(parallelEditor, directory, "9-parallel-paths");

    // 11-27 evening / 11-28: a chain across loose modules, and six on row B in parallel with
    // two on row A, its Split and Merge points on row A; a cable being drawn shows the O|I ports.
    {
        BesselProcessor lanes;
        BesselEditor lanesEditor(lanes);
        const auto idAt = [&](std::int32_t slot) {
            for (const auto &n : lanes.readEditorState().nodes) if (n.slot == slot) return n.instanceId;
            return std::string{};
        };
        for (std::int32_t column = 2; column <= 5; ++column) {
            CHECK(lanesEditor.requestAddModule(gridSlot(0, column), column == 2 ? "drive.overdrive" : "utility.gain"));
            wait(lanes);
        }
        for (std::int32_t column = 1; column <= 6; ++column) {
            CHECK(lanesEditor.requestAddModule(gridSlot(1, column), "modulation.chorus")); wait(lanes);
        }
        CHECK(lanesEditor.requestGraphEdit({Kind::connect, idAt(gridSlot(1, 1)), idAt(gridSlot(1, 6)), -1, {}, {}})); wait(lanes);
        // Row B's Split to the point before column 3 of row A, its Merge to the point before column 5.
        for (const auto &[split, gap] : {std::pair{true, 3}, std::pair{false, 5}}) {
            EditorGraphEdit join{Kind::joinPath, split ? "split" : "merge", {}, -1, {}, {}};
            join.row = 1; join.targetRow = 0; join.gap = gap;
            CHECK(lanesEditor.requestGraphEdit(join)); wait(lanes);
        }
        lanesEditor.refreshFromProcessor();
        for (auto *child : lanesEditor.getChildren())
            if (child->getComponentID() == juce::String("module:" + idAt(gridSlot(0, 3))))
                dynamic_cast<juce::Button *>(child)->onClick();
        save(lanesEditor, directory, "18-lanes-and-chain");
        { // Row B's Merge being dragged towards row A's point after column 6 (released elsewhere: no edit).
            juce::Component *handle = nullptr;
            for (auto *child : lanesEditor.getChildren())
                if (child->getComponentID() == "merge_1") handle = child;
            CHECK(handle && handle->isVisible());
            if (handle) {
                const auto start = handle->getLocalBounds().toFloat().getCentre();
                const auto target = BesselEditor::gapPoint(0, 7);
                const auto end = juce::Point<float>(target.x * lanesEditor.getWidth() / 1000.f,
                                                    target.y * lanesEditor.getHeight() / 760.f) - handle->getPosition().toFloat();
                const auto time = juce::Time::getCurrentTime();
                const auto source = juce::Desktop::getInstance().getMainMouseSource();
                const auto event = [&](juce::Point<float> at, bool down) {
                    return juce::MouseEvent(source, at, down ? juce::ModifierKeys::leftButtonModifier : juce::ModifierKeys{},
                        1.f, 0.f, 0.f, 0.f, 0.f, handle, handle, time, start, time, 1, at != start);
                };
                handle->mouseDown(event(start, true));
                handle->mouseDrag(event(end, true));
                save(lanesEditor, directory, "21-merge-dragging");
                handle->mouseUp(event(start + juce::Point<float>(0, 400), false));
            }
        }
        for (auto *child : lanesEditor.getChildren())
            if (child->getComponentID() == "cableOut") dynamic_cast<juce::Button *>(child)->onClick();
        save(lanesEditor, directory, "19-ports-while-drawing");
        lanesEditor.setSize(600, 600);
        save(lanesEditor, directory, "20-ports-minimum-window");
    }

    // The tuner over the grid, hearing a slightly sharp A.
    BesselProcessor tuned;
    tuned.prepareToPlay(48000, 256);
    BesselEditor tunerEditor(tuned);
    juce::AudioBuffer<float> block(2, 256); juce::MidiBuffer midi;
    std::uint64_t position = 0;
    for (int b = 0; b < 60; ++b) {
        for (int n = 0; n < 256; ++n, ++position) {
            const auto sample = static_cast<float>(.1 * std::sin(6.28318530717958647692 * 110.5 * static_cast<double>(position) / 48000));
            block.setSample(0, n, sample); block.setSample(1, n, sample);
        }
        tuned.processBlock(block, midi);
    }
    for (auto *child : tunerEditor.getChildren())
        if (child->getComponentID() == "tuner") dynamic_cast<juce::Button *>(child)->setToggleState(true, juce::sendNotificationSync);
    tunerEditor.refreshFromProcessor();
    save(tunerEditor, directory, "10-tuner");
    // Scene 3 in force.
    for (auto *child : tunerEditor.getChildren())
        if (child->getComponentID() == "tuner") dynamic_cast<juce::Button *>(child)->setToggleState(false, juce::sendNotificationSync);
    CHECK(tunerEditor.requestScene(2)); wait(tuned);
    for (int b = 0; b < 6; ++b) { block.clear(); tuned.processBlock(block, midi); tuned.readEditorState(); }
    tunerEditor.refreshFromProcessor();
    save(tunerEditor, directory, "11-scenes");
    tuned.releaseResources();

    // Drawn cables: a dual path (drive -> shunt on row B -> reverb) beside
    // the row-A chain, the drive selected with its + handles, a cable being
    // drawn from the delay.
    BesselProcessor cabled;
    BesselEditor cableEditor(cabled);
    CHECK(cableEditor.requestAddModule(1, "drive.overdrive")); wait(cabled);
    CHECK(cableEditor.requestAddModule(4, "delay.digital")); wait(cabled);
    CHECK(cableEditor.requestAddModule(7, "reverb.room")); wait(cabled);
    cableEditor.refreshFromProcessor();
    CHECK(cableEditor.requestGraphEdit({Kind::connect, "drive", {}, 10, {}, {}})); wait(cabled);
    CHECK(cableEditor.requestGraphEdit({Kind::connect, "shunt", "reverb", -1, {}, {}})); wait(cabled);
    cableEditor.refreshFromProcessor();
    for (auto *child : cableEditor.getChildren())
        if (child->getComponentID() == "module:drive") dynamic_cast<juce::Button *>(child)->onClick();
    cableEditor.refreshFromProcessor();
    save(cableEditor, directory, "12-cables");
    for (auto *child : cableEditor.getChildren())
        if (child->getComponentID() == "module:delay") dynamic_cast<juce::Button *>(child)->onClick();
    cableEditor.refreshFromProcessor();
    CHECK(cableEditor.startCable(true));
    save(cableEditor, directory, "13-drawing-a-cable");
    cableEditor.showGlobalPanel(); // Shown as this account's Global Setup reads; nothing is written.
    save(cableEditor, directory, "14-global-setup");

    // A branch from a cable point on row B down to row C, IN2 drawn beside row A and IN1 beside
    // row B, a cable point selected (its Branch / Join / Put a module buttons shown).
    BesselProcessor ported;
    BesselEditor portEditor(ported);
    CHECK(portEditor.requestAddModule(1, "drive.overdrive")); wait(ported);
    CHECK(portEditor.requestAddModule(4, "delay.digital")); wait(ported);
    portEditor.refreshFromProcessor();
    CHECK(portEditor.requestGraphEdit({Kind::connect, "drive", {}, 10, {}, {}})); wait(ported);
    CHECK(portEditor.requestGraphEdit({Kind::connect, "shunt", "delay", -1, {}, {}})); wait(ported);
    CHECK(portEditor.requestGraphEdit({Kind::connect, "shunt", {}, 19, {}, {}})); wait(ported);
    portEditor.refreshFromProcessor();
    CHECK(portEditor.assignPort(true, 0, 1)); wait(ported);
    portEditor.refreshFromProcessor();
    for (auto *child : portEditor.getChildren())
        if (child->getComponentID() == "module:shunt") dynamic_cast<juce::Button *>(child)->onClick();
    portEditor.refreshFromProcessor();
    save(portEditor, directory, "15-branch-and-ports");
    // OUT1 muted and selected: its Stereo / Mono and Mute beside its level.
    CHECK(ported.requestEditorParameter(ported.readEditorState().outputs[0].endpointId, "mute", 1)); wait(ported);
    portEditor.refreshFromProcessor();
    for (auto *child : portEditor.getChildren()) // OUT1's level, when the rig has one.
        if (child->getComponentID() == "module:level") dynamic_cast<juce::Button *>(child)->onClick();
    portEditor.refreshFromProcessor();
    save(portEditor, directory, "16-out-muted");
    // A wide window (as full screen on a 16:10 display): circles stay round, bands span it.
    portEditor.setSize(1600, 950);
    portEditor.refreshFromProcessor();
    save(portEditor, directory, "17-wide-window");
    portEditor.setSize(1000, 760);

    // An amp head selected (its model button in the card), then the amp browser over it.
    BesselProcessor amped;
    BesselEditor ampEditor(amped);
    CHECK(ampEditor.requestAddModule(3, "head.m014")); wait(amped);
    ampEditor.refreshFromProcessor();
    for (auto *child : ampEditor.getChildren())
        if (child->getComponentID() == "module:head") dynamic_cast<juce::Button *>(child)->onClick();
    ampEditor.refreshFromProcessor();
    save(ampEditor, directory, "22-amp-selected");
    for (auto *child : ampEditor.getChildren())
        if (child->getComponentID() == "moduleModelBrowse") dynamic_cast<juce::Button *>(child)->onClick();
    save(ampEditor, directory, "23-amp-browser");
    for (auto *child : ampEditor.getChildren())
        if (auto *browser = dynamic_cast<ModelBrowser *>(child)) { browser->setGroup(4); browser->setQuery("red"); }
    save(ampEditor, directory, "24-amp-browser-filtered");
    // A drive selected, then the same browser with the drive catalogue.
    CHECK(ampEditor.requestAddModule(1, "drive.m074")); wait(amped);
    ampEditor.refreshFromProcessor();
    for (auto *child : ampEditor.getChildren())
        if (child->getComponentID() == "module:drive") dynamic_cast<juce::Button *>(child)->onClick();
    ampEditor.refreshFromProcessor();
    for (auto *child : ampEditor.getChildren())
        if (child->getComponentID() == "moduleModelBrowse") dynamic_cast<juce::Button *>(child)->onClick();
    save(ampEditor, directory, "25-drive-browser");
}

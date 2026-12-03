// Manual visual aid, not an acceptance test: renders the real editor component
// off screen to PNG files for review. Run explicitly, never from CTest:
//   BESSEL_EDITOR_SNAPSHOT_DIR=/some/dir bessel_editor_tests --group editor_snapshot
// A picture cannot prove sound or host behaviour.
#include "BesselEditor.hpp"
#include <juce_audio_formats/juce_audio_formats.h>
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

    // Tracks (12-01): a Split before the delay sends track B down beside the delay and EQ, a
    // reverb on it, the Merge after the EQ; a gate first on track A.
    BesselProcessor parallel;
    BesselEditor parallelEditor(parallel);
    using Kind = EditorGraphEdit::Kind;
    CHECK(parallelEditor.requestAddModule(2, "drive.overdrive")); wait(parallel);
    CHECK(parallelEditor.requestAddModule(4, "delay.digital")); wait(parallel);
    CHECK(parallelEditor.requestAddModule(6, "eq.parametric")); wait(parallel);
    {
        EditorGraphEdit split{Kind::split, {}, {}, -1, {}, {}};
        split.row = 0;
        split.gap = 4;
        CHECK(parallelEditor.requestGraphEdit(split)); wait(parallel);
    }
    parallelEditor.refreshFromProcessor();
    CHECK(parallelEditor.requestAddModule(12, "reverb.room")); wait(parallel);
    CHECK(parallelEditor.requestAddModule(0, "dynamics.gate")); wait(parallel);
    parallelEditor.refreshFromProcessor();
    save(parallelEditor, directory, "9-parallel-paths");
    { // The Merge being dragged towards gap 9 (released far away: no edit).
        const auto merge = parallelEditor.junctionPoint("merge");
        CHECK(merge.has_value());
        if (merge) {
            const auto scaleX = parallelEditor.getWidth() / 1000.f, scaleY = parallelEditor.getHeight() / 760.f;
            const juce::Point<float> start(merge->x * scaleX, merge->y * scaleY);
            const auto target = BesselEditor::gapPoint(0, 9);
            const juce::Point<float> end(target.x * scaleX, target.y * scaleY);
            const auto time = juce::Time::getCurrentTime();
            const auto source = juce::Desktop::getInstance().getMainMouseSource();
            const auto event = [&](juce::Point<float> at, bool down) {
                return juce::MouseEvent(source, at, down ? juce::ModifierKeys::leftButtonModifier : juce::ModifierKeys{},
                    1.f, 0.f, 0.f, 0.f, 0.f, &parallelEditor, &parallelEditor, time, start, time, 1, at != start);
            };
            parallelEditor.mouseDown(event(start, true));
            parallelEditor.mouseDrag(event(end, true));
            save(parallelEditor, directory, "21-merge-dragging");
            parallelEditor.mouseUp(event(start + juce::Point<float>(0, 400), false));
        }
        // The Split selected: its mode, balance and crossover below.
        const auto split = parallelEditor.junctionPoint("split");
        if (split) {
            const juce::Point<float> at(split->x * parallelEditor.getWidth() / 1000.f, split->y * parallelEditor.getHeight() / 760.f);
            const auto time = juce::Time::getCurrentTime();
            parallelEditor.mouseUp(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier,
                                                    0, 0, 0, 0, 0, &parallelEditor, &parallelEditor, time, at, time, 1, false));
        }
        parallelEditor.refreshFromProcessor();
        save(parallelEditor, directory, "19-split-selected");
        parallelEditor.setSize(600, 600);
        save(parallelEditor, directory, "20-split-minimum-window");
    }

    // Track A running on into track B: four modules on A, six on B, one chain of 24 cells.
    {
        BesselProcessor lanes;
        BesselEditor lanesEditor(lanes);
        for (std::int32_t column = 2; column <= 5; ++column) {
            CHECK(lanesEditor.requestAddModule(gridSlot(0, column), column == 2 ? "drive.overdrive" : "utility.gain"));
            wait(lanes);
        }
        for (std::int32_t column = 1; column <= 6; ++column) {
            CHECK(lanesEditor.requestAddModule(gridSlot(1, column), "modulation.chorus")); wait(lanes);
        }
        CHECK(lanesEditor.assignPort(false, 0, trackNeighbour)); wait(lanes);
        lanesEditor.refreshFromProcessor();
        save(lanesEditor, directory, "18-tracks-in-series");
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

    // A crossover's High into a mixer's B, chosen as an aux input: a badge on the mixer, no cable.
    BesselProcessor cabled;
    BesselEditor cableEditor(cabled);
    CHECK(cableEditor.requestAddModule(1, "routing.crossover")); wait(cabled);
    CHECK(cableEditor.requestAddModule(4, "routing.mixer")); wait(cabled);
    {
        EditorGraphEdit aux{Kind::aux, "mixer", "xover", -1, {}, {}};
        aux.firstPort = "b";
        aux.secondPort = "high";
        CHECK(cableEditor.requestGraphEdit(aux)); wait(cabled);
    }
    cableEditor.refreshFromProcessor();
    for (auto *child : cableEditor.getChildren())
        if (child->getComponentID() == "module:mixer") dynamic_cast<juce::Button *>(child)->onClick();
    cableEditor.refreshFromProcessor();
    save(cableEditor, directory, "12-aux-input");
    cableEditor.showGlobalPanel(); // Shown as this account's Global Setup reads; nothing is written.
    save(cableEditor, directory, "14-global-setup");

    // Track B fed from IN 2 (the side chain), a delay on it; track A's drive.
    BesselProcessor ported;
    {
        auto buses = ported.getBusesLayout();
        buses.inputBuses.set(1, juce::AudioChannelSet::stereo());
        CHECK(ported.setBusesLayout(buses));
    }
    BesselEditor portEditor(ported);
    CHECK(portEditor.requestAddModule(1, "drive.overdrive")); wait(ported);
    CHECK(portEditor.requestAddModule(gridSlot(1, 4), "delay.digital")); wait(ported);
    portEditor.refreshFromProcessor();
    CHECK(portEditor.assignPort(true, 1, 1)); wait(ported);
    portEditor.refreshFromProcessor();
    save(portEditor, directory, "15-track-from-in2");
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
    // A catalogue cab (Phase 4): its placement canvas beside the Mic A page, both microphones.
    BesselProcessor cabbed;
    BesselEditor cabEditor(cabbed);
    CHECK(cabEditor.requestAddModule(2, "cab.m008")); wait(cabbed);
    CHECK(cabbed.requestEditorParameter("spkr", "mode", 1));
    CHECK(cabbed.requestEditorParameter("spkr", "mic_b_axis", 70));
    CHECK(cabbed.requestEditorParameter("spkr", "mic_b_distance", 45));
    wait(cabbed);
    cabEditor.refreshFromProcessor();
    for (auto *child : cabEditor.getChildren())
        if (child->getComponentID() == "module:spkr") dynamic_cast<juce::Button *>(child)->onClick();
    cabEditor.refreshFromProcessor();
    save(cabEditor, directory, "26-cab-stage");
    cabEditor.setSize(600, 600);
    save(cabEditor, directory, "27-cab-stage-minimum-window");
    cabEditor.setSize(1000, 760);
    for (auto *child : cabEditor.getChildren())
        if (child->getComponentID() == "moduleModelBrowse") dynamic_cast<juce::Button *>(child)->onClick();
    save(cabEditor, directory, "28-cab-browser");
    // Phase 5: a Parametric EQ's curve with two bands moved, then OUT1's Global EQ card, then the
    // Global EQ panel over the window (Tools > Global EQ...).
    BesselProcessor eqd;
    BesselEditor eqEditor(eqd);
    CHECK(eqEditor.requestAddModule(1, "eq.parametric")); wait(eqd);
    std::string peq;
    for (const auto &node : eqd.readEditorState().nodes) if (node.typeId == "eq.parametric") peq = node.instanceId;
    CHECK(eqd.requestEditorParameter(peq, "b2_gain", 6));
    CHECK(eqd.requestEditorParameter(peq, "b4_gain", -4.5));
    CHECK(eqd.requestEditorParameter(peq, "b5_type", 4));
    wait(eqd);
    eqEditor.refreshFromProcessor();
    for (auto *child : eqEditor.getChildren())
        if (child->getComponentID() == "module:" + juce::String(peq)) dynamic_cast<juce::Button *>(child)->onClick();
    eqEditor.refreshFromProcessor();
    save(eqEditor, directory, "29-peq-curve");
    const juce::Point<float> out(954.f, BesselEditor::gridTop);
    const auto now = juce::Time::getCurrentTime();
    eqEditor.mouseUp(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), out, juce::ModifierKeys::leftButtonModifier,
                                      0, 0, 0, 0, 0, &eqEditor, &eqEditor, now, out, now, 1, false));
    wait(eqd);
    eqEditor.refreshFromProcessor();
    eqEditor.showOutputGlobalEq(true);
    save(eqEditor, directory, "30-output-global-eq-card");
    eqEditor.showGlobalEqPanel(1);
    save(eqEditor, directory, "31-global-eq-panel");
    // Phase 6: the DI Audition bar (Tools > DI Audition) with a DI loaded and A captured.
    eqEditor.showGlobalEqPanel(1);
    for (auto *child : eqEditor.getChildren())
        if (child->getComponentID() == "globalEq") child->setVisible(false);
    eqd.prepareToPlay(48000, 128);
    {
        const auto di = directory.getChildFile("di.wav");
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(di);
        auto writer = juce::WavAudioFormat().createWriterFor(
            stream, juce::AudioFormatWriterOptions{}.withSampleRate(48000).withNumChannels(1).withBitsPerSample(24));
        juce::AudioBuffer<float> buffer(1, 48000 * 4);
        for (int n = 0; n < buffer.getNumSamples(); ++n) buffer.setSample(0, n, .2f * std::sin(.03f * static_cast<float>(n)));
        CHECK(writer && writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples()));
        writer.reset();
        auto &bar = eqEditor.auditionBar();
        bar.open();
        bar.loadFile(di);
        for (int i = 0; i < 2000 && eqd.readAudition().clip == AuditionReading::Clip::loading; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        juce::AudioBuffer<float> audio(2, 128);
        juce::MidiBuffer midi;
        for (int b = 0; b < 4; ++b) { audio.clear(); eqd.processBlock(audio, midi); }
        bar.press(AuditionBar::Action::captureA);
        bar.refresh();
        save(eqEditor, directory, "32-di-audition");
        bar.close();
        di.deleteFile();
    }
    eqd.releaseResources();
}

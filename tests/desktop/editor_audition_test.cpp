// DI Audition (Phase 6) through the processor's public calls and the editor's bar: an A/B session
// never reaches a saved state (byte for byte, also with no audio after Reset), Match moves only the
// end-of-chain trim, Adopt writes OUT 1's level, silence is refused, and closing resets.
#include "BesselProcessor.hpp"
#include "BesselEditor.hpp"
#include "HostState.hpp"
#include "bessel/persistence/state_codec.hpp"
#include "support/test_harness.hpp"
#include <juce_audio_formats/juce_audio_formats.h>
#include <unistd.h>
#include <chrono>
#include <cmath>
#include <functional>
#include <thread>
using namespace bessel;
using namespace bessel::desktop;
namespace {
using Kind = EditorGraphEdit::Kind;
constexpr double pi = 3.14159265358979323846;
void waitIdle(BesselProcessor &p) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(25);
    while (p.readEditorState().editorBusy && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    CHECK(!p.readEditorState().editorBusy);
}
// Live input `live` on both main channels for `seconds`, in 128-frame blocks; the output's left
// channel. Reads the audition now and then, as the bar does.
std::vector<float> run(BesselProcessor &p, double seconds, float live = 0) {
    std::vector<float> out;
    juce::AudioBuffer<float> audio(2, 128);
    juce::MidiBuffer midi;
    const int blocks = static_cast<int>(std::ceil(seconds * 48000 / 128));
    for (int b = 0; b < blocks; ++b) {
        for (int c = 0; c < 2; ++c) std::fill_n(audio.getWritePointer(c), 128, live);
        p.processBlock(audio, midi);
        out.insert(out.end(), audio.getReadPointer(0), audio.getReadPointer(0) + 128);
        if (b % 40 == 0) (void)p.readAudition();
    }
    (void)p.readAudition();
    return out;
}
void settle(BesselProcessor &p) {
    waitIdle(p);
    run(p, .02);
    (void)p.readEditorState();
    CHECK(!p.readEditorState().pending);
}
juce::MemoryBlock state(BesselProcessor &p) {
    juce::MemoryBlock block;
    p.getStateInformation(block);
    return block;
}
// A saved state with the engine's own counters (ControlFrame generation, control revision, last
// sequence) set to 0: they advance with every rig the engine applies, a host's restore included,
// and are not part of the sound. Everything else is compared byte for byte.
std::string withoutCounters(const juce::MemoryBlock &block) {
    auto decoded = decodeHostState({static_cast<const char *>(block.getData()), block.getSize()});
    CHECK(decoded.value.has_value());
    if (auto *daw = std::get_if<DawState>(&decoded.value->core)) daw->applied.generation = daw->applied.controlRevision = daw->applied.lastSequence = 0;
    return *encodeHostState(*decoded.value).value;
}
bool sameSaved(const juce::MemoryBlock &a, const juce::MemoryBlock &b) { return withoutCounters(a) == withoutCounters(b); }
juce::File writeDi(const juce::File &folder, const juce::String &name, double seconds,
                   const std::function<float(int)> &sample) {
    folder.createDirectory();
    const auto file = folder.getChildFile(name);
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(file);
    const auto options = juce::AudioFormatWriterOptions{}.withSampleRate(48000).withNumChannels(1).withBitsPerSample(32)
                             .withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
    auto writer = juce::WavAudioFormat().createWriterFor(stream, options);
    CHECK(writer != nullptr);
    const int frames = static_cast<int>(seconds * 48000);
    juce::AudioBuffer<float> buffer(1, frames);
    for (int n = 0; n < frames; ++n) buffer.setSample(0, n, sample(n));
    CHECK(writer->writeFromAudioSampleBuffer(buffer, 0, frames));
    return file;
}
juce::File folder() {
    return juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("bessel-audition-tests-" + juce::String(getpid()));
}
juce::File sineDi() {
    return writeDi(folder(), "sine.wav", 2, [](int n) { return .25f * static_cast<float>(std::sin(2 * pi * 220 * n / 48000.0)); });
}
AuditionReading loaded(BesselProcessor &p, const juce::File &file) {
    CHECK(p.auditionLoad(file.getFullPathName().toStdString()));
    for (int i = 0; i < 2000 && p.readAudition().clip == AuditionReading::Clip::loading; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    const auto r = p.readAudition();
    CHECK(r.clip == AuditionReading::Clip::ready);
    return r;
}
const EditorParameter &parameter(const EditorState &s, const std::string &node, const std::string &id) {
    for (const auto &n : s.nodes)
        if (n.instanceId == node)
            for (const auto &q : n.parameters)
                if (q.id == id) return q;
    throw std::runtime_error("no parameter " + node + "." + id);
}
// A rig: Parametric EQ after the input level, OUT 1's level trim, Scenes on, b1 gain automated
// by the host, b3 gain mapped to MIDI CC 20.
void rig(BesselProcessor &p) {
    p.prepareToPlay(48000, 128);
    CHECK(p.lastError().empty());
    CHECK(p.requestEditorGraphEdit({Kind::insert, "g", {}, -1, "eq.parametric", {}}, *p.readEditorState().editToken));
    settle(p);
    CHECK(p.requestEditorOutputLevel(*p.readEditorState().editToken));
    settle(p);
    CHECK(p.requestEditorScene(1, *p.readEditorState().editToken));
    settle(p);
    CHECK(p.requestEditorAutomation("peq", "b1_gain", true));
    settle(p);
    CHECK(p.requestEditorMidiMap("peq", "b3_gain", 1, 20, *p.readEditorState().editToken));
    settle(p);
}
void cutAt220(BesselProcessor &p, float db) { // b2 as a peak at 220 Hz, Q 1.
    CHECK(p.requestEditorParameter("peq", "b2_freq", 220));
    CHECK(p.requestEditorParameter("peq", "b2_gain", db));
    settle(p);
}
double rmsDb(const std::vector<float> &v, std::size_t from) {
    double sum = 0;
    for (std::size_t n = from; n < v.size(); ++n) sum += double(v[n]) * v[n];
    return 10 * std::log10(sum / double(v.size() - from));
}
} // namespace

BESSEL_TEST(audition_ab_session_never_reaches_a_saved_state, "editor_audition") {
    BesselProcessor p;
    rig(p);
    const auto before = state(p);
    // Loading, playing, measuring and capturing change nothing that is saved.
    const auto di = loaded(p, sineDi());
    CHECK(!di.playing && di.seconds > 1.99 && di.channels == 1);
    CHECK(p.auditionPlay(true));
    run(p, 1, .5f);
    CHECK(p.auditionCapture(0));
    run(p, .5);
    CHECK(state(p) == before);
    // B: an edit of the user's own (not audition data), then captured.
    cutAt220(p, -6);
    CHECK(p.auditionCapture(1));
    const auto edited = state(p);
    const auto presetBefore = p.snapshotEditorPresetForSave();
    CHECK(presetBefore.value.has_value());
    CHECK(!(edited == before));
    // Switching: the sounding candidate is never what a save gets.
    CHECK(p.auditionSwitch(0));
    CHECK(state(p) == edited); // Even while the switch is still pending.
    run(p, 1);
    CHECK(p.readAudition().candidate && p.readAudition().slot == 0);
    CHECK(parameter(p.readEditorState(), "peq", "b2_gain").value == 0); // A sounds.
    CHECK(state(p) == edited);
    CHECK(!p.snapshotEditorPresetForSave().value.has_value());
    CHECK(!p.captureEditorPresetSaveSnapshot().value.has_value());
    CHECK(p.auditionSwitch(1));
    run(p, 1);
    CHECK(state(p) == edited);
    // Reset: the rig from before the first switch, saved byte for byte the same, at once (no audio
    // after it: a host may send none) and once it has played.
    p.auditionReset();
    CHECK(state(p) == edited);
    const auto r = p.readAudition();
    CHECK(!r.playing && !r.candidate && r.trimDb == 0 && r.slot == -1 && !r.captured[0] && !r.captured[1]);
    run(p, .2);
    CHECK(sameSaved(state(p), edited));
    const auto presetAfter = p.snapshotEditorPresetForSave();
    CHECK(presetAfter.value && *encodePreset(*presetAfter.value).value == *encodePreset(*presetBefore.value).value);
    CHECK(parameter(p.readEditorState(), "peq", "b2_gain").value == -6);
    // A host state ends a session too: its candidate is not kept as the original.
    CHECK(p.auditionCapture(0));
    cutAt220(p, -3);
    CHECK(p.auditionCapture(1));
    CHECK(p.auditionSwitch(0));
    run(p, .2);
    p.setStateInformation(edited.getData(), static_cast<int>(edited.getSize()));
    run(p, .2);
    CHECK(!p.readAudition().candidate && !p.readAudition().captured[0] && !p.readAudition().playing);
    CHECK(sameSaved(state(p), edited));
    // An ordinary host restore moves the engine's counters too: they are not audition data.
    CHECK(!(state(p) == edited));
    folder().deleteRecursively();
}

BESSEL_TEST(audition_match_moves_only_the_trim_and_adopt_writes_out_level, "editor_audition") {
    BesselProcessor p;
    rig(p);
    loaded(p, sineDi());
    p.auditionLoop(0, 1); // One second a pass.
    CHECK(p.auditionCapture(0));
    cutAt220(p, -6);
    CHECK(p.auditionCapture(1));
    std::string refusal;
    CHECK(!p.auditionMatch(true, &refusal) && !refusal.empty()); // Nothing measured yet.
    CHECK(p.auditionPlay(true));
    run(p, 3.6);
    CHECK(p.readAudition().slotLevel[1].has_value());
    CHECK(p.auditionSwitch(0));
    run(p, 3.8);
    auto r = p.readAudition();
    CHECK(r.slotLevel[0] && r.slotLevel[1]);
    // The same sine, 6 dB less at 220 Hz in B (K-weighting is the same for both).
    CHECK_NEAR(r.slotLevel[0]->averageDb - r.slotLevel[1]->averageDb, 6.02, .15);
    const auto heardA = run(p, 1);
    CHECK(p.auditionMatch(true));
    CHECK(p.readAudition().trimDb == 0); // A is the reference.
    CHECK(p.auditionSwitch(1));
    run(p, 1);
    r = p.readAudition();
    CHECK(r.matching && r.slot == 1);
    CHECK_NEAR(r.trimDb, 6.02, .15);
    const auto heardB = run(p, 1);
    CHECK_NEAR(rmsDb(heardB, 0), rmsDb(heardA, 0), .2); // As loud as A.
    // Only the trim moved: the rig's own values are as captured.
    const auto shown = p.readEditorState();
    CHECK(parameter(shown, "peq", "b2_gain").value == -6);
    CHECK(parameter(shown, "level", "gain").value == 1);
    // Adopt: the trim goes into OUT 1's level, the trim to 0, and B is the rig now.
    CHECK(p.auditionAdopt());
    run(p, .5);
    r = p.readAudition();
    CHECK(r.trimDb == 0 && !r.candidate && !r.matching && r.slot == -1);
    CHECK_NEAR(parameter(p.readEditorState(), "level", "gain").value, std::pow(10.f, 6.02f / 20), .04);
    CHECK_NEAR(rmsDb(run(p, 1), 0), rmsDb(heardA, 0), .2);
    CHECK(p.snapshotEditorPresetForSave().value.has_value()); // Saves allowed again.
    // Silence is refused, never matched to an infinite trim.
    loaded(p, writeDi(folder(), "silence.wav", 1, [](int) { return 0.f; }));
    p.auditionLoop(0, 1);
    CHECK(p.auditionCapture(0) && p.auditionCapture(1));
    CHECK(p.auditionPlay(true));
    run(p, 3.6);
    CHECK(p.auditionSwitch(0));
    run(p, 3.6);
    refusal.clear();
    CHECK(!p.auditionMatch(true, &refusal) && refusal.find("quiet") != std::string::npos);
    CHECK(p.readAudition().trimDb == 0 && std::isfinite(p.readAudition().trimDb));
    p.auditionReset();
    folder().deleteRecursively();
}

BESSEL_TEST(audition_bar_opens_from_tools_and_closing_resets, "editor_audition") {
    juce::ScopedJuceInitialiser_GUI gui;
    BesselProcessor p;
    rig(p);
    {
        BesselEditor editor(p);
        auto &bar = editor.auditionBar();
        CHECK(!bar.isVisible());
        bar.open();
        CHECK(bar.isVisible());
        bar.loadFile(sineDi());
        for (int i = 0; i < 2000 && p.readAudition().clip == AuditionReading::Clip::loading; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        bar.refresh();
        CHECK(p.readAudition().clip == AuditionReading::Clip::ready);
        bar.press(AuditionBar::Action::play);
        CHECK(p.readAudition().playing);
        bar.press(AuditionBar::Action::captureA);
        cutAt220(p, -6);
        const auto edited = state(p);
        bar.press(AuditionBar::Action::captureB);
        bar.press(AuditionBar::Action::toggle); // Hear A.
        run(p, .3);
        CHECK(p.readAudition().slot == 0 && p.readAudition().candidate);
        bar.press(AuditionBar::Action::match); // Not measured yet: refused, said in the bar.
        CHECK(!p.readAudition().matching && bar.noteText().isNotEmpty());
        // Closing the bar is Reset: stopped, B's rig back, nothing of the session saved.
        bar.close();
        CHECK(!bar.isVisible() && !p.readAudition().playing && !p.readAudition().candidate);
        run(p, .2); // The earlier rig applies (until then a capture is refused as busy).
        CHECK(sameSaved(state(p), edited));
        // Open again, switch, and close the window instead.
        bar.open();
        bar.press(AuditionBar::Action::captureA);
        bar.press(AuditionBar::Action::captureB);
        bar.press(AuditionBar::Action::toggle);
        run(p, .3);
        CHECK(p.readAudition().candidate);
    }
    CHECK(!p.readAudition().candidate && !p.readAudition().playing);
    run(p, .2);
    CHECK(parameter(p.readEditorState(), "peq", "b2_gain").value == -6);
    folder().deleteRecursively();
}

// What the checker found: a knob turned on a candidate is the user's (saved, kept by Reset); a
// host state that fails to load keeps the session's original; switching and Reset keep the undo
// history; a new loop measures again; a prepare during a load finishes that load.
BESSEL_TEST(audition_candidate_edits_failed_states_history_and_prepare, "editor_audition") {
    BesselProcessor p;
    rig(p);
    CHECK(p.readEditorState().canUndo);
    loaded(p, sineDi());
    p.auditionLoop(0, 1);
    CHECK(p.auditionCapture(0));
    cutAt220(p, -6);
    CHECK(p.auditionCapture(1));
    CHECK(p.auditionSwitch(0));
    run(p, .5);
    CHECK(p.readAudition().candidate && p.readAudition().slot == 0);
    CHECK(p.readEditorState().canUndo); // The switch kept the history.
    // A knob on candidate A: that rig is the user's now (saves allowed, Reset keeps it).
    CHECK(p.requestEditorParameter("peq", "b2_gain", 9));
    settle(p);
    run(p, .2);
    auto r = p.readAudition();
    CHECK(!r.candidate && r.slot == -1);
    CHECK(p.snapshotEditorPresetForSave().value.has_value());
    const auto mine = state(p);
    p.auditionReset();
    run(p, .2);
    CHECK(parameter(p.readEditorState(), "peq", "b2_gain").value == 9);
    CHECK(sameSaved(state(p), mine));
    CHECK(p.readEditorState().canUndo);
    // A host state that does not load leaves the session's original as what is saved.
    CHECK(p.auditionCapture(0)); // b2 +9
    cutAt220(p, -3);
    CHECK(p.auditionCapture(1));
    const auto original = state(p);
    CHECK(p.auditionSwitch(0));
    run(p, .2);
    const char garbage[] = "not a state";
    p.setStateInformation(garbage, sizeof garbage);
    CHECK(!p.lastError().empty());
    run(p, .2);
    CHECK(state(p) == original);
    CHECK(parameter(p.readEditorState(), "peq", "b2_gain").value == 9); // A still sounds.
    p.auditionReset();
    run(p, .2);
    CHECK(parameter(p.readEditorState(), "peq", "b2_gain").value == -3);
    // Moving the loop: levels measured on other material are dropped.
    CHECK(p.auditionCapture(0));
    CHECK(p.auditionPlay(true));
    run(p, 3.6);
    CHECK(p.readAudition().slotLevel[0].has_value());
    p.auditionLoop(0, .5);
    CHECK(!p.readAudition().slotLevel[0].has_value());
    p.auditionReset();
    // A prepare while a DI is loading loads that DI (at the new rate), not the one before.
    const auto longer = writeDi(folder(), "longer.wav", 8, [](int n) { return .25f * static_cast<float>(std::sin(2 * pi * 110 * n / 48000.0)); });
    CHECK(p.auditionLoad(longer.getFullPathName().toStdString()));
    p.prepareToPlay(96000, 128);
    for (int i = 0; i < 6000 && p.readAudition().clip == AuditionReading::Clip::loading; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    r = p.readAudition();
    CHECK(r.clip == AuditionReading::Clip::ready && r.name == "longer.wav");
    CHECK_NEAR(r.seconds, 8, 1e-3);
    CHECK(p.auditionPlay(true));
    // A file that fails leaves nothing playable behind it (the bar names what would play).
    CHECK(p.auditionLoad(folder().getChildFile("missing.wav").getFullPathName().toStdString()));
    for (int i = 0; i < 2000 && p.readAudition().clip == AuditionReading::Clip::loading; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    r = p.readAudition();
    CHECK(r.clip == AuditionReading::Clip::failed && r.seconds == 0 && !p.auditionPlay(true));
    folder().deleteRecursively();
}

// A host prepares again (same or another rate and block) while a candidate sounds: still the
// candidate, saves still the original, Reset puts it back. Reset right after a switch, before any
// audio applies it, puts the original back too.
BESSEL_TEST(audition_candidate_survives_prepare_and_an_unapplied_switch, "editor_audition") {
    BesselProcessor p;
    rig(p);
    loaded(p, sineDi());
    CHECK(p.auditionCapture(0));
    cutAt220(p, -6);
    CHECK(p.auditionCapture(1));
    const auto original = state(p);
    CHECK(p.auditionSwitch(0));
    run(p, .2);
    for (const auto &[rate, block] : {std::pair{48000.0, 128}, std::pair{96000.0, 256}, std::pair{48000.0, 128}}) {
        p.prepareToPlay(rate, block);
        CHECK(p.lastError().empty());
        CHECK(state(p) == original);
        run(p, .2);
        CHECK(p.readAudition().candidate);
        CHECK(state(p) == original);
        CHECK(parameter(p.readEditorState(), "peq", "b2_gain").value == 0);
    }
    p.auditionReset();
    run(p, .2);
    CHECK(parameter(p.readEditorState(), "peq", "b2_gain").value == -6);
    CHECK(sameSaved(state(p), original));
    // Switched and reset with no audio in between.
    CHECK(p.auditionCapture(0));
    CHECK(p.auditionSwitch(0));
    CHECK(p.readAudition().candidate && sameSaved(state(p), original));
    p.auditionReset();
    run(p, .2);
    CHECK(!p.readAudition().candidate);
    CHECK(parameter(p.readEditorState(), "peq", "b2_gain").value == -6);
    CHECK(sameSaved(state(p), original));
    folder().deleteRecursively();
}

// A rig whose sound moves by itself (an LFO Modifier) and that has received a mapped MIDI CC: the
// switched candidate is still the candidate (what the engine reads back while running is not part
// of the comparison). And once a knob lets it go, turning the knob back does not hold it again.
BESSEL_TEST(audition_hold_ignores_readback_and_stays_let_go, "editor_audition") {
    BesselProcessor p;
    rig(p);
    ModifierDefinition lfo;
    lfo.id = "lfo1";
    lfo.rateHz = 3;
    lfo.targets = {{{"peq", "b4_gain"}, -6, 6, 1}};
    CHECK(p.requestEditorModifier(lfo, *p.readEditorState().editToken));
    settle(p);
    {
        juce::AudioBuffer<float> audio(2, 128);
        audio.clear();
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 20, 90), 0);
        p.processBlock(audio, midi);
    }
    run(p, .3);
    loaded(p, sineDi());
    CHECK(p.auditionCapture(0));
    cutAt220(p, -6);
    CHECK(p.auditionCapture(1));
    const auto original = state(p);
    CHECK(p.auditionSwitch(0));
    run(p, .7);
    auto r = p.readAudition();
    CHECK(r.candidate && r.slot == 0);
    CHECK(state(p) == original);
    CHECK(!p.snapshotEditorPresetForSave().value.has_value());
    // Let go by a knob, then the knob back: still the user's rig.
    CHECK(p.requestEditorParameter("peq", "b2_gain", 9));
    settle(p);
    run(p, .2);
    CHECK(!p.readAudition().candidate);
    CHECK(p.requestEditorParameter("peq", "b2_gain", 0));
    settle(p);
    run(p, .2);
    CHECK(!p.readAudition().candidate);
    CHECK(p.snapshotEditorPresetForSave().value.has_value());
    p.auditionReset();
    run(p, .2);
    CHECK(parameter(p.readEditorState(), "peq", "b2_gain").value == 0);
    folder().deleteRecursively();
}

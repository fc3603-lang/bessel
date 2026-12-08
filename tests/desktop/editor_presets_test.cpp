#include "BesselProcessor.hpp"
#include "BesselEditor.hpp"
#include "GlobalSetup.hpp"
#include "LibraryBackup.hpp"
#include "AssetLibrary.hpp"
#include "PresetBrowser.hpp"
#include "HostState.hpp"
#include "bessel/application/preset_bank.hpp"
#include "support/test_modules.hpp"
#include "support/test_files.hpp"
#include <bit>
#include <source_location>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

using namespace bessel;
using namespace bessel::desktop;
using namespace bessel::test;
// The actual capture is incomplete here: a client cannot reproduce the former
// mutable-struct/recomputed-hash exploit through the public C++ interface.
template <class T> concept PublicSnapshotPayload = requires(T &value) { value.preset; };
template <class T> concept PublicSnapshotIdentity = requires(T &value) { value.soundIdentity; };
template <class T> concept PublicSnapshotConstructor = requires(RigPreset preset) {
    T{preset, std::string{}, std::string{}};
};
template <class T> concept PublicSnapshotCopy = requires(const T &value) { T{value}; };
static_assert(!PublicSnapshotPayload<EditorPresetSaveSnapshot>);
static_assert(!PublicSnapshotIdentity<EditorPresetSaveSnapshot>);
static_assert(!PublicSnapshotConstructor<EditorPresetSaveSnapshot>);
static_assert(!PublicSnapshotCopy<EditorPresetSaveSnapshot>);
namespace {
struct PresetDirectory : TemporaryDirectory {
    PresetDirectory() : TemporaryDirectory("bessel-editor-presets") {}
    std::filesystem::path bank() const { return path / "library"; }
};
float normalized(float gain) { return (gain + 16.f) / 32.f; }
void setGain(BesselProcessor &p, float gain) { p.getParameters()[0]->setValue(normalized(gain)); }
// Waits until one read shows the editor idle, and judges on that read. Not on a later one: the
// switch thread acts on a pedal press or Program Change by itself, so a load it starts can begin
// right after an idle read (12-02: a re-read here failed one run in about sixty).
void waitEditor(BesselProcessor &p, std::source_location at = std::source_location::current()) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(25);
    auto st = p.readEditorState();
    while ((st.editorBusy || st.assetLoading) && std::chrono::steady_clock::now() < end) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        st = p.readEditorState();
    }
    if (st.editorBusy || st.assetLoading)
        std::fprintf(stderr, "waitEditor timeout (line %u): busy=%d loading=%d pending=%d contended=%d status=%s error=%s\n",
                     static_cast<unsigned>(at.line()), (int)st.editorBusy, (int)st.assetLoading, (int)st.pending,
                     (int)st.contended, std::string(st.presetStatus).c_str(), st.error.c_str());
    CHECK(!st.editorBusy && !st.assetLoading);
}
// A set edit refused as busy is tried again, as a person would after "Busy: try again" in the
// Live panel: the main lock taken at that moment (e.g. by the switch thread reading the page for a
// press), or a load the switch thread started still waiting for audio, so a block is played
// between tries. Any other refusal stands. Within 300 ms, under the 500 ms hold time.
bool setAccepted(BesselProcessor &p, const PerformanceSet &set, juce::AudioBuffer<float> &audio) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(300);
    for (;;) {
        if (p.requestEditorPerformanceSet(set)) return true;
        const auto why = p.lastError();
        if ((!why.empty() && why != "Busy: try again") || std::chrono::steady_clock::now() >= end) return false;
        juce::MidiBuffer none;
        p.processBlock(audio, none);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}
void chooseBank(BesselProcessor &p, const std::filesystem::path &path) {
    CHECK(p.requestEditorBank(path.string())); waitEditor(p);
    CHECK(p.readEditorState().bank); CHECK(p.readEditorState().bank->slots.size() == 120);
}
void tick(BesselProcessor &p, juce::AudioBuffer<float> &audio) {
    for (int c = 0; c < audio.getNumChannels(); ++c)
        std::fill_n(audio.getWritePointer(c), audio.getNumSamples(), .25f);
    juce::MidiBuffer midi; p.processBlock(audio, midi);
}
void output(const juce::AudioBuffer<float> &audio, float expected) {
    for (int c = 0; c < audio.getNumChannels(); ++c)
        for (int n = 0; n < audio.getNumSamples(); ++n)
            CHECK_NEAR(audio.getSample(c, n), expected, 1e-6);
}
void settle(BesselProcessor &p, juce::AudioBuffer<float> &audio) { tick(p, audio); tick(p, audio); tick(p, audio); }
float slotValue(const RigPreset &p) {
    auto slot = std::find_if(p.controls.hostSlots.begin(), p.controls.hostSlots.end(),
        [](const HostSlot &s) { return s.slot == 0; });
    CHECK(slot != p.controls.hostSlots.end()); CHECK(slot->occupied && slot->targetValid);
    CHECK(slot->address == ParameterAddress{"g", "gain"}); return slot->normalizedValue;
}
RigPreset nativeRig(float gain = 2.f, std::string id = "bank-native") {
    RigPreset p;
    p.graph = {std::move(id), {{"in", "utility.input", 2}, {"g", "utility.gain", 2},
               {"out", "utility.output", 2}},
               {{"in", "out", "g", "in"}, {"g", "out", "out", "in"}}};
    p.controls.baseValues = {{{"g", "gain"}, 1}};
    p.controls.hostSlots = {{0, {"g", "gain"}, normalized(gain)}};
    return p;
}
PresetSlotToken store(const std::filesystem::path &root, std::uint32_t slot,
                      RigPreset p, std::string name = "Stored") {
    auto result = PresetBank(root).saveSlot({slot, std::move(name), std::move(p), {}, false});
    CHECK(result); return result.value->token;
}
std::string halfCab(PresetDirectory &d) { return writeTestFile(d.path / "half.wav", halfCabWavBytes()); }
struct BankLock {
    int fd{-1};
    explicit BankLock(const std::filesystem::path &root) {
        fd = ::open((root / ".bessel-bank.lock").c_str(), O_RDWR | O_CREAT, 0600);
        CHECK(fd >= 0);
        if (::flock(fd, LOCK_EX) != 0) { ::close(fd); fd = -1; CHECK(false); }
    }
    ~BankLock() { release(); }
    void release() { if (fd >= 0) { ::flock(fd, LOCK_UN); ::close(fd); fd = -1; } }
};
void restore(BesselProcessor &p, const HostState &state) {
    auto bytes = encodeHostState(state); CHECK(bytes);
    p.setStateInformation(bytes.value->data(), static_cast<int>(bytes.value->size()));
}
}

BESSEL_TEST(editor_presets_off_gain_snapshot_save_and_recall, "editor_presets") {
    PresetDirectory directory; BesselProcessor p; setGain(p, 2);
    auto snapshot = p.snapshotEditorPresetForSave(); CHECK(snapshot);
    CHECK_NEAR(slotValue(*snapshot.value), .5625f, 1e-7);
    chooseBank(p, directory.bank()); CHECK(!p.readEditorState().activePresetSlot);
    CHECK(p.requestEditorSavePreset(40, "Clean two", {}, false)); waitEditor(p);
    auto state = p.readEditorState(); CHECK(state.activePresetSlot == 40);
    CHECK(state.activePresetName == "Clean two"); CHECK(state.bank->slots[40]);
    const auto token = state.activePresetToken; CHECK(token == state.bank->slots[40]->token);
    auto loaded = PresetBank(directory.bank()).readSlot(40, token); CHECK(loaded);
    CHECK_NEAR(slotValue(loaded.value->preset), .5625f, 1e-7);
    CHECK(loaded.value->preset.graph.rigId == snapshot.value->graph.rigId);
    setGain(p, 3); CHECK(p.requestEditorLoadPreset(40, token)); waitEditor(p);
    CHECK_NEAR(p.readEditorState().requestedGain, 2, 1e-6); CHECK(!p.readEditorState().prepared);
    CHECK(p.readMeters().sequence == 0);
    BesselProcessor reopened; chooseBank(reopened, directory.bank());
    CHECK(!reopened.readEditorState().activePresetSlot); CHECK_NEAR(reopened.readEditorState().requestedGain, 1, 1e-6);
    CHECK(reopened.requestEditorLoadPreset(40, token)); waitEditor(reopened);
    CHECK_NEAR(reopened.readEditorState().requestedGain, 2, 1e-6);
    CHECK(reopened.readEditorState().activePresetSlot == 40);
    CHECK(reopened.requestEditorSavePreset(119, "Last position", {}, false)); waitEditor(reopened);
    CHECK(PresetBank(directory.bank()).readSlot(119));
    CHECK(!reopened.requestEditorSavePreset(120, "Out of range", {}, false));
}

BESSEL_TEST(editor_presets_snapshot_rejects_unapplied_gain_and_graph, "editor_presets") {
    PresetDirectory directory; BesselProcessor p; p.prepareToPlay(48000, 128);
    juce::AudioBuffer<float> audio(2, 128); chooseBank(p, directory.bank()); setGain(p, 2);
    CHECK(!p.requestEditorSavePreset(0, "Still pending", {}, false));
    CHECK(!p.snapshotEditorPresetForSave()); settle(p, audio);
    auto snapshot = p.snapshotEditorPresetForSave(); CHECK(snapshot);
    CHECK_NEAR(slotValue(*snapshot.value), .5625f, 1e-7);
    const auto cab = halfCab(directory); CHECK(p.requestEditorAssets("", cab)); waitEditor(p);
    CHECK(p.readEditorState().pending); CHECK(!p.snapshotEditorPresetForSave());
    CHECK(!p.requestEditorSavePreset(0, "Pending graph", {}, false));
    settle(p, audio); snapshot = p.snapshotEditorPresetForSave(); CHECK(snapshot);
    CHECK(snapshot.value->assets.size() == 1); CHECK(snapshot.value->assets.front().path == cab);
}

BESSEL_TEST(editor_presets_live_recall_replaces_old_unconsumed_gain_and_binds_on_apply, "editor_presets") {
    PresetDirectory directory; const auto token = store(directory.bank(), 0, nativeRig());
    BesselProcessor p; p.prepareToPlay(48000, 128); chooseBank(p, directory.bank());
    juce::AudioBuffer<float> audio(2, 128); settle(p, audio); output(audio, .25f);
    setGain(p, 3); // Earlier than recall, deliberately not delivered to the old graph.
    CHECK(p.requestEditorLoadPreset(0, token)); waitEditor(p);
    CHECK(p.readEditorState().pending); CHECK(!p.readEditorState().activePresetSlot);
    settle(p, audio); output(audio, .5f);
    const auto state = p.readEditorState(); CHECK(state.activePresetSlot == 0);
    CHECK(state.activePresetToken == token); CHECK_NEAR(state.requestedGain, 2, 1e-6);
}

BESSEL_TEST(editor_presets_post_request_gain_wins_even_after_old_graph_consumes_it, "editor_presets") {
    PresetDirectory directory; const auto token = store(directory.bank(), 0, nativeRig());
    BesselProcessor p; p.prepareToPlay(48000, 128); chooseBank(p, directory.bank());
    juce::AudioBuffer<float> audio(2, 128); setGain(p, 3); settle(p, audio); output(audio, .75f);
    BankLock lock(directory.bank());
    CHECK(p.requestEditorLoadPreset(0, token)); CHECK(p.readEditorState().editorBusy);
    CHECK(!p.readEditorState().assetLoading);
    setGain(p, 4); settle(p, audio); output(audio, 1.f);
    lock.release(); waitEditor(p); settle(p, audio); output(audio, 1.f);
    const auto state = p.readEditorState(); CHECK(state.activePresetSlot == 0);
    CHECK_NEAR(state.requestedGain, 4, 1e-6); CHECK(state.appliedGain);
    CHECK_NEAR(*state.appliedGain, 4, 1e-6);
}

BESSEL_TEST(editor_presets_stale_save_conflicts_and_refresh_never_rebinds_disk_change, "editor_presets") {
    PresetDirectory directory; BesselProcessor p; setGain(p, 2); chooseBank(p, directory.bank());
    CHECK(p.requestEditorSavePreset(0, "Mine", {}, false)); waitEditor(p);
    const auto previous = p.readEditorState().activePresetToken;
    if (p.requestEditorSavePreset(0, "Unconfirmed replacement", previous, false)) waitEditor(p);
    CHECK(!p.lastError().empty());
    auto untouched = PresetBank(directory.bank()).readSlot(0, previous); CHECK(untouched);
    CHECK(untouched.value->name == "Mine");
    auto other = PresetBank(directory.bank()).saveSlot({0, "Other writer", nativeRig(3), previous, true});
    CHECK(other); const auto newer = other.value->token;
    CHECK(p.requestEditorSavePreset(0, "Stale UI", previous, true)); waitEditor(p);
    CHECK(!p.lastError().empty());
    auto loaded = PresetBank(directory.bank()).readSlot(0, newer); CHECK(loaded);
    CHECK(loaded.value->name == "Other writer"); CHECK_NEAR(slotValue(loaded.value->preset), normalized(3), 1e-7);
    CHECK(p.readEditorState().activePresetToken == previous); CHECK_NEAR(p.readEditorState().requestedGain, 2, 1e-6);
    chooseBank(p, directory.bank()); const auto refreshed = p.readEditorState();
    CHECK(refreshed.bank->slots[0]->token == newer);
    CHECK(refreshed.activePresetSlot == 0); CHECK(refreshed.activePresetToken == previous);
    CHECK(refreshed.activePresetName == "Mine"); CHECK_NEAR(refreshed.requestedGain, 2, 1e-6);
}

BESSEL_TEST(editor_presets_missing_asset_keeps_applied_voice_and_position, "editor_presets") {
    PresetDirectory directory; const auto good = store(directory.bank(), 0, nativeRig(), "Good");
    auto cab = halfCab(directory); std::ifstream file(cab, std::ios::binary);
    std::string bytes{std::istreambuf_iterator<char>(file), {}}; file.close();
    auto bad = nativeRig(); bad.graph.nodes.push_back({"cab", "cab.ir", 2});
    bad.graph.connections = {{"in", "out", "g", "in"}, {"g", "out", "cab", "in"},
                             {"cab", "out", "out", "in"}};
    bad.assets = {{"cab", cab, sha256(bytes)}};
    const auto missing = store(directory.bank(), 1, bad, "Now missing");
    BesselProcessor p; p.prepareToPlay(48000, 128); chooseBank(p, directory.bank());
    CHECK(p.requestEditorLoadPreset(0, good)); waitEditor(p);
    juce::AudioBuffer<float> audio(2, 128); settle(p, audio); output(audio, .5f);
    const auto generation = p.readAppliedState()->applied.generation;
    CHECK(p.readEditorState().activePresetSlot == 0); CHECK(std::filesystem::remove(cab));
    CHECK(p.requestEditorLoadPreset(1, missing)); waitEditor(p); CHECK(!p.lastError().empty());
    settle(p, audio); output(audio, .5f); const auto state = p.readEditorState();
    CHECK(state.activePresetSlot == 0); CHECK(state.activePresetToken == good);
    CHECK(state.activePresetName == "Good"); CHECK(state.cabPath.empty());
    CHECK(p.readAppliedState()->applied.generation == generation);
}

BESSEL_TEST(editor_presets_native_layout_follows_host_but_external_state_remains_explicit, "editor_presets") {
    PresetDirectory directory; const auto token = store(directory.bank(), 0, nativeRig());
    BesselProcessor p; chooseBank(p, directory.bank()); CHECK(p.requestEditorLoadPreset(0, token)); waitEditor(p);
    for (auto channels : {std::pair{1, 2}, std::pair{1, 1}, std::pair{2, 2}}) {
        auto layout = p.getBusesLayout();
        layout.inputBuses.set(0, juce::AudioChannelSet::canonicalChannelSet(channels.first));
        layout.outputBuses.set(0, juce::AudioChannelSet::canonicalChannelSet(channels.second));
        CHECK(p.setBusesLayout(layout)); p.prepareToPlay(48000, 128); CHECK(p.lastError().empty());
        juce::AudioBuffer<float> audio(std::max(channels.first, channels.second), 128);
        settle(p, audio); output(audio, .5f);
        CHECK(p.readEditorState().activePresetSlot == 0); CHECK(p.readEditorState().assetEditingAvailable);
        p.releaseResources();
    }
    restore(p, HostState{nativeRig(3, "explicit-external")}); CHECK(p.lastError().empty());
    CHECK(!p.readEditorState().activePresetSlot);
    auto mono = p.getBusesLayout(); mono.inputBuses.set(0, juce::AudioChannelSet::mono()); CHECK(p.setBusesLayout(mono));
    p.prepareToPlay(48000, 128); CHECK(!p.lastError().empty());
}

BESSEL_TEST(editor_presets_reject_scene_stomp_and_other_host_maps, "editor_presets") {
    PresetDirectory directory;
    // A macro (made in the editor since step 11) is native: saved and loaded.
    {
        auto macro = nativeRig();
        macro.controls.macros = {{"level", {{{"g", "bypass"}, 0, 1, 1}}}};
        macro.controls.bindings = {{"macro:level", midiCcSourceId(1, 11), {}, "level", TakeoverPolicy::pickup}};
        BesselProcessor supported; restore(supported, HostState{macro}); CHECK(supported.lastError().empty());
        CHECK(supported.snapshotEditorPresetForSave());
        const auto token = store(directory.bank(), 10, macro);
        BesselProcessor loader; chooseBank(loader, directory.bank());
        CHECK(loader.requestEditorLoadPreset(10, token)); waitEditor(loader);
        CHECK(loader.lastError().empty() && loader.readEditorState().activePresetSlot == 10u);
        CHECK(loader.readEditorState().macros.size() == 1 && loader.readEditorState().macros[0].midiController == 11);
    }
    for (int variant : {0, 2, 3}) {
        auto rich = nativeRig();
        if (variant == 0) { rich.controls.scenes = {{"A", {{{"g", "gain"}, 2}}, {}}}; rich.controls.defaultScene = "A"; }
        if (variant == 2) rich.controls.stomps = {{"bypass", {{{"g", "bypass"}, 1}}, true}};
        if (variant == 3) rich.controls.hostSlots.push_back({1, {"g", "bypass"}, 0});
        BesselProcessor unsupported; restore(unsupported, HostState{rich}); CHECK(unsupported.lastError().empty());
        CHECK(!unsupported.snapshotEditorPresetForSave());
        const auto token = store(directory.bank(), static_cast<std::uint32_t>(variant), rich);
        BesselProcessor loader; chooseBank(loader, directory.bank());
        CHECK(loader.requestEditorLoadPreset(static_cast<std::uint32_t>(variant), token)); waitEditor(loader);
        CHECK(!loader.lastError().empty()); CHECK(!loader.readEditorState().activePresetSlot);
        CHECK_NEAR(loader.readEditorState().requestedGain, 1, 1e-6);
    }
}

BESSEL_TEST(editor_presets_committed_save_keeps_snapshot_but_does_not_bind_new_gain, "editor_presets") {
    PresetDirectory directory; BesselProcessor p; setGain(p, 2); chooseBank(p, directory.bank());
    BankLock lock(directory.bank()); CHECK(p.requestEditorSavePreset(40, "Before new gain", {}, false));
    CHECK(p.readEditorState().editorBusy && !p.readEditorState().assetLoading);
    auto start = std::chrono::steady_clock::now(); CHECK(!p.requestEditorAssets("", ""));
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::milliseconds(100));
    setGain(p, 3); lock.release(); waitEditor(p);
    auto loaded = PresetBank(directory.bank()).readSlot(40); CHECK(loaded);
    CHECK_NEAR(slotValue(loaded.value->preset), normalized(2), 1e-7);
    const auto state = p.readEditorState(); CHECK(!state.activePresetSlot); CHECK_NEAR(state.requestedGain, 3, 1e-6);
    CHECK(state.bank->slots[40]); CHECK(state.bank->slots[40]->token == loaded.value->token);
}

BESSEL_TEST(editor_presets_save_io_and_host_restore_do_not_deadlock_or_rebind_new_sound, "editor_presets") {
    PresetDirectory directory; BesselProcessor p; setGain(p, 2); chooseBank(p, directory.bank());
    BankLock lock(directory.bank()); CHECK(p.requestEditorSavePreset(119, "Saved old sound", {}, false));
    auto incoming = HostState{nativeRig(3, "host-after-save")}; incoming.hostValues[0] = normalized(3);
    auto encoded = encodeHostState(incoming); CHECK(encoded);
    std::thread release([&] { std::this_thread::sleep_for(std::chrono::milliseconds(10)); lock.release(); });
    try { p.setStateInformation(encoded.value->data(), static_cast<int>(encoded.value->size())); }
    catch (...) { release.join(); throw; }
    release.join(); waitEditor(p); CHECK(p.lastError().empty());
    auto loaded = PresetBank(directory.bank()).readSlot(119); CHECK(loaded);
    CHECK_NEAR(slotValue(loaded.value->preset), normalized(2), 1e-7);
    auto state = p.readEditorState(); CHECK(state.rigName == "host-after-save");
    CHECK(!state.activePresetSlot); CHECK_NEAR(state.requestedGain, 3, 1e-6);
    CHECK(state.bank->slots[119]); CHECK(state.bank->slots[119]->token == loaded.value->token);
}

BESSEL_TEST(editor_presets_off_daw_frame_uses_new_requested_gain_in_snapshot, "editor_presets") {
    PresetDirectory directory; BesselProcessor p; p.prepareToPlay(48000, 128);
    juce::AudioBuffer<float> audio(2, 128); setGain(p, 2); settle(p, audio); output(audio, .5f);
    p.releaseResources(); setGain(p, 3);
    auto snapshot = p.snapshotEditorPresetForSave(); CHECK(snapshot);
    CHECK_NEAR(slotValue(*snapshot.value), normalized(3), 1e-7);
    chooseBank(p, directory.bank()); CHECK(p.requestEditorSavePreset(0, "Requested after stop", {}, false)); waitEditor(p);
    auto stored = PresetBank(directory.bank()).readSlot(0); CHECK(stored);
    CHECK_NEAR(slotValue(stored.value->preset), normalized(3), 1e-7);
    CHECK(!p.readEditorState().prepared); CHECK(p.readMeters().sequence == 0);
}

BESSEL_TEST(editor_presets_bad_library_selection_keeps_original_bank_sound_and_binding, "editor_presets") {
    PresetDirectory directory; BesselProcessor p; setGain(p, 2); chooseBank(p, directory.bank());
    CHECK(p.requestEditorSavePreset(0, "Keep", {}, false)); waitEditor(p);
    const auto before = p.readEditorState(); const auto bad = directory.path / "broken-library";
    CHECK(PresetBank(bad).refresh());
    { std::ofstream index(bad / "index.bessel-bank", std::ios::binary | std::ios::trunc); index << "BROKEN INDEX"; CHECK(index); }
    CHECK(p.requestEditorBank(bad.string())); waitEditor(p); CHECK(!p.lastError().empty());
    const auto after = p.readEditorState(); CHECK(after.bankRoot == before.bankRoot);
    CHECK(after.activePresetSlot == before.activePresetSlot); CHECK(after.activePresetToken == before.activePresetToken);
    CHECK(after.activePresetName == "Keep"); CHECK_NEAR(after.requestedGain, 2, 1e-6);
    CHECK(after.bank->slots[0]->token == before.bank->slots[0]->token);
    std::ifstream index(bad / "index.bessel-bank", std::ios::binary);
    CHECK(std::string(std::istreambuf_iterator<char>(index), {}) == "BROKEN INDEX");
}

#if BESSEL_TEST_EDITOR_USER_ASSETS
BESSEL_TEST(editor_presets_host_write_during_native_model_preparation_survives_recall, "editor_presets") {
    PresetDirectory directory; BesselProcessor source;
    CHECK(source.requestEditorAssets(BESSEL_USER_NAM_FIXTURE_PATH, BESSEL_USER_IR_FIXTURE_PATH)); waitEditor(source);
    CHECK(source.lastError().empty()); auto snapshot = source.snapshotEditorPresetForSave(); CHECK(snapshot);
    const auto token = store(directory.bank(), 0, *snapshot.value, "Full model");
    BesselProcessor p; p.prepareToPlay(48000, 128); chooseBank(p, directory.bank());
    juce::AudioBuffer<float> audio(2, 128); setGain(p, 3); settle(p, audio);
    CHECK(p.requestEditorLoadPreset(0, token));
    bool wrote = false; const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(25);
    while (std::chrono::steady_clock::now() < end) {
        const auto state = p.readEditorState();
        if (!state.editorBusy) break;
        // Pending while still busy includes the serialized heavy preparation
        // section, before its background task has returned to the editor.
        if (state.pending) { setGain(p, 4); wrote = true; break; }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(wrote); waitEditor(p); CHECK(p.lastError().empty()); settle(p, audio);
    const auto state = p.readEditorState(); CHECK(state.activePresetSlot == 0);
    CHECK(state.ampPath == BESSEL_USER_NAM_FIXTURE_PATH); CHECK_NEAR(state.requestedGain, 4, 1e-6);
    CHECK(state.appliedGain); CHECK_NEAR(*state.appliedGain, 4, 1e-6);
    for (int c = 0; c < audio.getNumChannels(); ++c)
        for (int n = 0; n < audio.getNumSamples(); ++n) CHECK(std::isfinite(audio.getSample(c, n)));
}
#endif

BESSEL_TEST(editor_presets_bound_save_advances_own_token_after_gain_changes_during_io, "editor_presets") {
    PresetDirectory directory; BesselProcessor p; p.prepareToPlay(48000, 128);
    juce::AudioBuffer<float> audio(2, 128); setGain(p, 2); settle(p, audio); chooseBank(p, directory.bank());
    CHECK(p.requestEditorSavePreset(40, "Bound two", {}, false)); waitEditor(p);
    const auto original = p.readEditorState().activePresetToken; CHECK(p.readEditorState().activePresetSlot == 40);
    BankLock lock(directory.bank());
    CHECK(p.requestEditorSavePreset(40, "Own committed version", original, true));
    setGain(p, 3); settle(p, audio); output(audio, .75f);
    lock.release(); waitEditor(p);
    auto disk = PresetBank(directory.bank()).readSlot(40); CHECK(disk); CHECK(disk.value->token != original);
    CHECK_NEAR(slotValue(disk.value->preset), normalized(2), 1e-7);
    auto current = p.readEditorState(); CHECK(current.activePresetSlot == 40);
    CHECK(current.activePresetToken == disk.value->token); CHECK_NEAR(current.requestedGain, 3, 1e-6);
    CHECK(p.requestEditorSavePreset(40, "Now three", current.activePresetToken, true)); waitEditor(p);
    auto next = PresetBank(directory.bank()).readSlot(40); CHECK(next);
    CHECK_NEAR(slotValue(next.value->preset), normalized(3), 1e-7);
    CHECK(p.readEditorState().activePresetToken == next.value->token);
}

BESSEL_TEST(editor_presets_stopped_unapplied_native_load_restores_owned_cache_and_binding, "editor_presets") {
    PresetDirectory directory; BesselProcessor p; p.prepareToPlay(48000, 128);
    juce::AudioBuffer<float> audio(2, 128); chooseBank(p, directory.bank());
    setGain(p, 2); settle(p, audio);
    CHECK(p.requestEditorSavePreset(40, "Two at 041", {}, false)); waitEditor(p);
    const auto two = p.readEditorState().activePresetToken;
    setGain(p, 3); settle(p, audio); output(audio, .75f);
    CHECK(p.requestEditorSavePreset(49, "Three at 050", {}, false)); waitEditor(p);
    const auto three = p.readEditorState().activePresetToken;
    CHECK(p.readEditorState().activePresetSlot == 49);
    CHECK(p.requestEditorLoadPreset(40, two)); waitEditor(p);
    CHECK(p.readEditorState().pending); CHECK(p.readEditorState().activePresetSlot == 49);
    // No audio callback has claimed the 041 candidate. Stop must keep 050,
    // including the Gain3 request that its native-load cache update displaced.
    p.releaseResources();
    auto state = p.readEditorState(); CHECK(!state.prepared); CHECK(!state.pending);
    CHECK(state.activePresetSlot == 49); CHECK(state.activePresetToken == three);
    CHECK_NEAR(state.requestedGain, 3, 1e-6);
    auto snapshot = p.snapshotEditorPresetForSave(); CHECK(snapshot);
    CHECK_NEAR(slotValue(*snapshot.value), .59375f, 1e-7);
    CHECK(juce::String(state.presetStatus).containsIgnoreCase("cancel"));
    // The rollback owns only its own cached update; a later host write survives.
    p.prepareToPlay(48000, 128); settle(p, audio); output(audio, .75f);
    CHECK(p.requestEditorLoadPreset(40, two)); waitEditor(p);
    CHECK(p.readEditorState().pending); setGain(p, 4);
    p.releaseResources(); state = p.readEditorState();
    CHECK(state.activePresetSlot == 49); CHECK(state.activePresetToken == three);
    CHECK_NEAR(state.requestedGain, 4, 1e-6);
    snapshot = p.snapshotEditorPresetForSave(); CHECK(snapshot);
    CHECK_NEAR(slotValue(*snapshot.value), normalized(4), 1e-7);
    CHECK(juce::String(state.presetStatus).containsIgnoreCase("cancel"));
}

BESSEL_TEST(editor_presets_delayed_save_as_uses_off_dialog_capture_without_rebinding_new_gain, "editor_presets") {
    PresetDirectory directory; BesselProcessor p; chooseBank(p, directory.bank()); setGain(p, 2);
    auto captured = p.captureEditorPresetSaveSnapshot(); CHECK(captured); CHECK(*captured.value);
    const auto snapshot = *captured.value;
    auto opening = p.snapshotEditorPresetForSave(); CHECK(opening);
    CHECK_NEAR(slotValue(*opening.value), normalized(2), 1e-7);
    const auto oldGraph = opening.value->graph.rigId;
    setGain(p, 3); // Host/UI change while Save As is open, before confirmation.
    CHECK(p.requestEditorSavePresetSnapshot(snapshot, 40, "Dialog captured two", {}, false)); waitEditor(p);
    auto stored = PresetBank(directory.bank()).readSlot(40); CHECK(stored);
    CHECK_NEAR(slotValue(stored.value->preset), normalized(2), 1e-7);
    CHECK(stored.value->preset.graph.rigId == oldGraph);
    const auto state = p.readEditorState(); CHECK_NEAR(state.requestedGain, 3, 1e-6);
    CHECK(!state.activePresetSlot); CHECK(!state.prepared); CHECK(p.readMeters().sequence == 0);
}

BESSEL_TEST(editor_presets_delayed_save_as_preserves_captured_live_graph_across_gain_and_host_restore, "editor_presets") {
    for (bool hostRestore : {false, true}) {
        PresetDirectory directory; BesselProcessor p; p.prepareToPlay(48000, 128);
        juce::AudioBuffer<float> audio(2, 128); chooseBank(p, directory.bank());
        setGain(p, 2); settle(p, audio); output(audio, .5f);
        auto captured = p.captureEditorPresetSaveSnapshot(); CHECK(captured); CHECK(*captured.value);
        const auto snapshot = *captured.value;
        auto opening = p.snapshotEditorPresetForSave(); CHECK(opening);
        const auto oldGraph = opening.value->graph.rigId;
        auto encodedCapture = encodePreset(*opening.value); CHECK(encodedCapture);
        if (hostRestore) {
            auto incoming = HostState{nativeRig(3, "new-host-sound")}; incoming.hostValues[0] = normalized(3);
            restore(p, incoming); CHECK(p.lastError().empty());
        } else setGain(p, 3);
        settle(p, audio); output(audio, .75f);
        const auto currentGraph = p.readEditorState().rigName;
        if (hostRestore) CHECK(currentGraph == "new-host-sound" && currentGraph != oldGraph);
        CHECK(p.requestEditorSavePresetSnapshot(snapshot, 40, "Previous live sound", {}, false)); waitEditor(p);
        auto stored = PresetBank(directory.bank()).readSlot(40); CHECK(stored);
        CHECK_NEAR(slotValue(stored.value->preset), normalized(2), 1e-7);
        CHECK(stored.value->preset.graph.rigId == oldGraph);
        auto encodedStored = encodePreset(stored.value->preset); CHECK(encodedStored);
        CHECK(*encodedStored.value == *encodedCapture.value);
        const auto state = p.readEditorState(); CHECK(state.rigName == currentGraph);
        CHECK_NEAR(state.requestedGain, 3, 1e-6); CHECK(!state.activePresetSlot);
        settle(p, audio); output(audio, .75f);
    }
}

BESSEL_TEST(editor_presets_opaque_capture_rejects_changed_library_and_null, "editor_presets") {
    PresetDirectory directory; BesselProcessor p; chooseBank(p, directory.bank()); setGain(p, 2);
    auto oldCapture = p.captureEditorPresetSaveSnapshot(); CHECK(oldCapture); CHECK(*oldCapture.value);
    const auto other = directory.path / "other-library"; chooseBank(p, other);
    auto before = PresetBank(other).refresh(); CHECK(before);
    CHECK(!p.requestEditorSavePresetSnapshot(*oldCapture.value, 40, "Wrong library", {}, false));
    CHECK(!p.requestEditorSavePresetSnapshot({}, 41, "Null snapshot", {}, false));
    auto after = PresetBank(other).refresh(); CHECK(after);
    CHECK(after.value->revision == before.value->revision);
    CHECK(!after.value->slots[40] && !after.value->slots[41]);
    auto original = PresetBank(directory.bank()).refresh(); CHECK(original); CHECK(!original.value->slots[40]);
    CHECK(!p.readEditorState().activePresetSlot); CHECK_NEAR(p.readEditorState().requestedGain, 2, 1e-6);
}

BESSEL_TEST(editor_presets_unchanged_captured_save_binds_and_own_delayed_update_advances_token, "editor_presets") {
    PresetDirectory directory; BesselProcessor p; p.prepareToPlay(48000, 128);
    juce::AudioBuffer<float> audio(2, 128); chooseBank(p, directory.bank());
    setGain(p, 2); settle(p, audio);
    auto initial = p.captureEditorPresetSaveSnapshot(); CHECK(initial); CHECK(*initial.value);
    CHECK(p.requestEditorSavePresetSnapshot(*initial.value, 40, "Captured two", {}, false)); waitEditor(p);
    auto state = p.readEditorState(); CHECK(state.activePresetSlot == 40);
    const auto first = state.activePresetToken;
    auto disk = PresetBank(directory.bank()).readSlot(40, first); CHECK(disk);
    CHECK_NEAR(slotValue(disk.value->preset), normalized(2), 1e-7);
    auto delayed = p.captureEditorPresetSaveSnapshot(); CHECK(delayed); CHECK(*delayed.value);
    setGain(p, 3); settle(p, audio); output(audio, .75f);
    CHECK(p.requestEditorSavePresetSnapshot(*delayed.value, 40, "Own old captured version", first, true)); waitEditor(p);
    disk = PresetBank(directory.bank()).readSlot(40); CHECK(disk); CHECK(disk.value->token != first);
    CHECK_NEAR(slotValue(disk.value->preset), normalized(2), 1e-7);
    state = p.readEditorState(); CHECK(state.activePresetSlot == 40);
    CHECK(state.activePresetToken == disk.value->token); CHECK_NEAR(state.requestedGain, 3, 1e-6);
    CHECK(p.requestEditorSavePreset(40, "Latest three", state.activePresetToken, true)); waitEditor(p);
    disk = PresetBank(directory.bank()).readSlot(40); CHECK(disk);
    CHECK_NEAR(slotValue(disk.value->preset), normalized(3), 1e-7);
    CHECK(p.readEditorState().activePresetToken == disk.value->token);
}

BESSEL_TEST(editor_presets_captured_save_rejects_foreign_processor_same_library, "editor_presets") {
    PresetDirectory directory;
    EditorPresetSaveSnapshotPtr foreign;
    {
        BesselProcessor source; chooseBank(source, directory.bank()); setGain(source, 2);
        auto captured = source.captureEditorPresetSaveSnapshot(); CHECK(captured);
        foreign = *captured.value;
    }
    BesselProcessor recipient; chooseBank(recipient, directory.bank()); setGain(recipient, 3);
    const auto before = PresetBank(directory.bank()).refresh(); CHECK(before);
    if (recipient.requestEditorSavePresetSnapshot(foreign, 40, "Foreign owner", {}, false)) waitEditor(recipient);
    const auto after = PresetBank(directory.bank()).refresh(); CHECK(after);
    CHECK(after.value->revision == before.value->revision); CHECK(!after.value->slots[40]);
    CHECK_NEAR(recipient.readEditorState().requestedGain, 3, 1e-6);
    CHECK(!recipient.readEditorState().activePresetSlot);
}

BESSEL_TEST(editor_presets_exported_payload_mutation_cannot_change_opaque_capture, "editor_presets") {
    PresetDirectory directory; BesselProcessor p; chooseBank(p, directory.bank()); setGain(p, 2);
    auto original = p.captureEditorPresetSaveSnapshot(); CHECK(original);
    auto exported = p.snapshotEditorPresetForSave(); CHECK(exported);
    auto encodedOriginal = encodePreset(*exported.value); CHECK(encodedOriginal);
    exported.value->controls.hostSlots[0].normalizedValue = normalized(9);
    auto encodedChanged = encodePreset(*exported.value); CHECK(encodedChanged);
    CHECK_NEAR(slotValue(*exported.value), normalized(9), 1e-7);
    CHECK(sha256(*encodedChanged.value) != sha256(*encodedOriginal.value));
    // The mutable ordinary export and its new digest cannot be attached to the
    // opaque capture. Its original immutable payload remains Gain2.
    CHECK(p.requestEditorSavePresetSnapshot(*original.value, 43, "Original opaque two", {}, false));
    waitEditor(p);
    const auto stored = PresetBank(directory.bank()).readSlot(43); CHECK(stored);
    CHECK_NEAR(slotValue(stored.value->preset), normalized(2), 1e-7);
    auto encodedStored = encodePreset(stored.value->preset); CHECK(encodedStored);
    CHECK(*encodedStored.value == *encodedOriginal.value);
    CHECK_NEAR(p.readEditorState().requestedGain, 2, 1e-6);
}

namespace {
// Keeps audio and the editor going until `ready` (an action of the footswitch thread has landed),
// for at most five seconds; slow builds (TSan) take longer than a fixed wait would allow.
template <class Ready> bool until(BesselProcessor &p, juce::AudioBuffer<float> &audio, Ready ready) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < end) {
        waitEditor(p);
        juce::MidiBuffer none;
        p.processBlock(audio, none);
        if (ready(p.readEditorState())) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}
RigPreset scenedRig(float gain, std::string id) {
    auto p = nativeRig(gain, std::move(id));
    for (int i = 1; i <= 4; ++i) p.controls.scenes.push_back({"scene" + std::to_string(i), {}, {}});
    p.controls.defaultScene = "scene1";
    return p;
}
PerformanceSet songsFor(std::uint32_t a, std::uint32_t b) {
    PerformanceSet set;
    set.songs = {{"s1", "Opener", {{"Intro", a, 1}, {"Verse", a, 2}, {"Chorus", b, 3}}},
                 {"s2", "Empty", {}},
                 {"s3", "Closer", {{"Solo", b, 0}}}};
    set.setlists = {{"Friday", {"s1", "s2", "s3"}}};
    return set;
}
} // namespace

// Song sections recall a preset position in a Scene: another preset opens straight in that
// Scene, the preset playing only changes Scene. Next / previous section and Song walk the
// Setlist (Songs without sections passed over). The set is kept in the library folder.
BESSEL_TEST(editor_presets_setlist_sections_recall_presets_in_scenes, "editor_presets") {
    PresetDirectory directory;
    store(directory.bank(), 4, scenedRig(2, "first"), "First");
    store(directory.bank(), 9, scenedRig(4, "second"), "Second");
    BesselProcessor p; chooseBank(p, directory.bank());
    CHECK(p.readEditorState().performance && p.readEditorState().performance->songs.empty());
    CHECK(p.readEditorState().performanceError.empty());
    p.prepareToPlay(48000, 64);
    juce::AudioBuffer<float> audio(2, 64);
    settle(p, audio);
    CHECK(p.requestEditorPerformanceSet(songsFor(4, 9)));
    CHECK(std::filesystem::exists(directory.bank() / performanceSetFile));
    const auto at = [&] {
        for (int i = 0; i < 20; ++i) { waitEditor(p); settle(p, audio); }
        const auto s = p.readEditorState();
        return std::pair{s.activePresetSlot.value_or(999), s.scenesEnabled ? s.scene : -1};
    };
    std::string why;
    // Nothing played yet: the first Song's first section.
    CHECK(p.requestEditorNavigate(SwitchAction::nextSection, &why));
    CHECK(at() == std::pair<std::uint32_t, std::int32_t>{4, 1});
    CHECK(p.readEditorState().setlistPosition == SetlistPosition{0, 0, 0});
    CHECK(p.requestEditorNavigate(SwitchAction::nextSection, &why)); // Same preset: Scene 3.
    CHECK(at() == std::pair<std::uint32_t, std::int32_t>{4, 2});
    CHECK(p.requestEditorNavigate(SwitchAction::nextSection, &why)); // Another preset, opened in Scene 4.
    CHECK(at() == std::pair<std::uint32_t, std::int32_t>{9, 3});
    CHECK(p.requestEditorNavigate(SwitchAction::nextSection, &why)); // The empty Song passed over.
    CHECK(p.readEditorState().setlistPosition == SetlistPosition{0, 2, 0});
    CHECK(at() == std::pair<std::uint32_t, std::int32_t>{9, 0});
    CHECK(!p.requestEditorNavigate(SwitchAction::nextSection, &why) && !why.empty()); // The end.
    CHECK(p.requestEditorNavigate(SwitchAction::previousSection, &why)); // Back into the Opener's last.
    CHECK(p.readEditorState().setlistPosition == SetlistPosition{0, 0, 2});
    CHECK(at() == std::pair<std::uint32_t, std::int32_t>{9, 3});
    CHECK(p.requestEditorNavigate(SwitchAction::songStart, &why));
    CHECK(at() == std::pair<std::uint32_t, std::int32_t>{4, 1});
    CHECK(p.requestEditorNavigate(SwitchAction::nextSong, &why));
    CHECK(p.readEditorState().setlistPosition == SetlistPosition{0, 2, 0});
    CHECK(at() == std::pair<std::uint32_t, std::int32_t>{9, 0});
    // A section naming an empty position is refused and the place does not move.
    auto broken = songsFor(4, 9);
    broken.songs[2].sections[0].slot = 50;
    CHECK(p.requestEditorPerformanceSet(broken));
    CHECK(!p.requestEditorSetlistPosition({0, 2, 0}, &why) && why.find("empty") != std::string::npos);
    // Invalid sets are refused and leave the stored one.
    auto bad = songsFor(4, 9);
    bad.setlists[0].songs.push_back("nobody");
    CHECK(!p.requestEditorPerformanceSet(bad));
    CHECK(*p.readEditorState().performance == broken);
    // Another window on the library reads the same set; which sections use a position.
    BesselProcessor other; chooseBank(other, directory.bank());
    CHECK(other.readEditorState().performance && *other.readEditorState().performance == broken);
    CHECK(sectionsUsing(broken, 4) == std::vector<std::string>{"Opener: Intro", "Opener: Verse"});
    CHECK(sectionsUsing(broken, 50) == std::vector<std::string>{"Closer: Solo"});
    // A damaged file: the library still opens, with an empty set and the reason.
    {
        std::ofstream damaged(directory.bank() / performanceSetFile, std::ios::trunc);
        damaged << "{ not json";
    }
    BesselProcessor third; chooseBank(third, directory.bank());
    CHECK(third.readEditorState().performance->songs.empty());
    CHECK(!third.readEditorState().performanceError.empty());
    CHECK(third.readEditorState().bank->slots[4].has_value());
    p.releaseResources();
}

// The set's file: written and read back the same; damaged or newer files are refused.
BESSEL_TEST(editor_presets_performance_set_file_round_trips_and_refuses_damage, "editor_presets") {
    auto set = songsFor(0, 119);
    FootswitchLayout layout{"Main", {FootswitchPage{}, FootswitchPage{}}};
    layout.pages[0].switches[0] = {"Next", 0xff336699, {SwitchAction::nextSection, 0, {}}, {SwitchAction::songStart, 0, {}}};
    layout.pages[0].switches[1] = {"Drive", 0xffaa3300, {SwitchAction::bypass, 0, "drive"}, {SwitchAction::channel, 2, "drive"}};
    layout.pages[1].switches[7] = {"Pg", 0xff000000, {SwitchAction::previousPage, 0, {}}, {}};
    set.layouts = {layout};
    set.switchChannel = 3;
    set.switchControllers = {80, 81, 82, 83, -1, -1, -1, 1};
    CHECK(validate(set).empty());
    const auto bytes = encodePerformanceSet(set);
    auto back = decodePerformanceSet(bytes);
    CHECK(back && *back == set);
    CHECK(decodePerformanceSet("") && decodePerformanceSet("")->songs.empty());
    std::string why;
    CHECK(!decodePerformanceSet(R"({"format": 2})", &why) && why.find("newer") != std::string::npos);
    CHECK(!decodePerformanceSet(R"({"format": 1, "songs": [{"id": "a", "sections": [{"slot": 120, "scene": 0}]}]})"));
    CHECK(!decodePerformanceSet(R"({"format": 1, "switchControllers": [1, 1, -1, -1, -1, -1, -1, -1]})", &why) &&
          why.find("same controller") != std::string::npos);
    CHECK(switchForController(set, 3, 82) == std::optional<std::size_t>{2});
    for (int bad : {0, 32, 120, 123}) {
        auto cc = set;
        cc.switchControllers[4] = bad;
        CHECK(!validate(cc).empty());
    }
    CHECK(!switchForController(set, 1, 82) && !switchForController(set, 3, 84));
    auto unnamed = set;
    unnamed.layouts[0].pages[0].switches[1].press.instanceId.clear();
    CHECK(!validate(unnamed).empty());
}

// The foot controller's CCs work the layout's switches (through the program thread, never the
// Control Map): a switch without a hold action acts on its down, one with a hold action acts
// on its up, or holds after holdMilliseconds; page switches change the page; a CC is either a
// switch or in the Control Map, refused both ways.
BESSEL_TEST(editor_presets_footswitches_press_hold_and_page, "editor_presets") {
    PresetDirectory directory;
    store(directory.bank(), 4, scenedRig(2, "first"), "First");
    store(directory.bank(), 9, scenedRig(4, "second"), "Second");
    auto mapped = scenedRig(3, "mapped");
    mapped.graph.nodes.insert(mapped.graph.nodes.begin() + 2, {"drive", "drive.overdrive", 2});
    mapped.graph.nodes[2].layoutSlot = 0;
    mapped.graph.connections = {{"in", "out", "g", "in"}, {"g", "out", "drive", "in"}, {"drive", "out", "out", "in"}};
    ControlBinding map;
    map.id = "map1";
    map.sourceId = midiCcSourceId(1, 21);
    map.target = {{"drive", "drive"}, 0, 10, 1};
    mapped.controls.bindings = {map};
    store(directory.bank(), 12, mapped, "Mapped");
    BesselProcessor p(BesselProcessor::Interfaces::plugin, true);
    chooseBank(p, directory.bank());
    p.prepareToPlay(48000, 64);
    juce::AudioBuffer<float> audio(2, 64);
    settle(p, audio);
    auto set = songsFor(4, 9);
    FootswitchLayout layout{"Main", {FootswitchPage{}, FootswitchPage{}}};
    layout.pages[0].switches[0] = {"Next", 0xff336699, {SwitchAction::nextSection, 0, {}}, {SwitchAction::songStart, 0, {}}};
    layout.pages[0].switches[1] = {"Sc3", 0xff336699, {SwitchAction::scene, 2, {}}, {}};
    layout.pages[0].switches[3] = {"Page", 0xff336699, {SwitchAction::nextPage, 0, {}}, {}};
    layout.pages[1].switches[3] = {"Back", 0xff336699, {SwitchAction::previousPage, 0, {}}, {}};
    layout.pages[1].switches[0] = {"Tuner", 0xff336699, {SwitchAction::tuner, 0, {}}, {}};
    set.layouts = {layout};
    set.switchControllers = {20, 21, 22, 23, -1, -1, -1, -1};
    CHECK(p.requestEditorPerformanceSet(set));
    const auto pump = [&](int milliseconds) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
        do { waitEditor(p); settle(p, audio); std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
        while (std::chrono::steady_clock::now() < end);
    };
    const auto cc = [&](int controller, int value) {
        for (int c = 0; c < 2; ++c) std::fill_n(audio.getWritePointer(c), 64, .25f);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::controllerEvent(1, controller, value), 0);
        p.processBlock(audio, midi);
    };
    const auto at = [&] {
        const auto s = p.readEditorState();
        return std::pair{s.activePresetSlot.value_or(999), s.scenesEnabled ? s.scene : -1};
    };
    // Next (has a hold): nothing on the down, the first section on the up.
    cc(20, 127); pump(60);
    CHECK(!p.readEditorState().setlistPosition);
    cc(20, 0);
    const auto position = [&](SetlistPosition want) {
        return until(p, audio, [want](const EditorState &s) { return s.setlistPosition == want; });
    };
    CHECK(position({0, 0, 0}));
    pump(100);
    CHECK(at() == std::pair<std::uint32_t, std::int32_t>{4, 1});
    cc(20, 127); cc(20, 0); // A quick press: the next section.
    CHECK(position({0, 0, 1}));
    // Held past holdMilliseconds: the Song's start, and the up does nothing more.
    cc(20, 127);
    CHECK(position({0, 0, 0}));
    cc(20, 0); pump(200);
    CHECK(p.readEditorState().setlistPosition == SetlistPosition{0, 0, 0});
    // No hold action: acts on the down; repeats of the same value do nothing.
    cc(21, 127); cc(21, 127);
    CHECK(until(p, audio, [](const EditorState &s) { return s.scenesEnabled && s.scene == 2; }));
    CHECK(at() == std::pair<std::uint32_t, std::int32_t>{4, 2});
    cc(21, 0);
    // Pages: switch 4 moves to page 2, where it moves back; switch 1 there shows the tuner.
    cc(23, 127); cc(23, 0);
    CHECK(until(p, audio, [](const EditorState &s) { return s.footPage == 1; }));
    const auto toggles = p.readEditorState().tunerToggles;
    {
        // The editor follows (12-08): the full tuner and Mute on, then both off.
        BesselEditor editor(p);
        editor.refreshFromProcessor();
        CHECK(!editor.tunerMuted());
        cc(20, 127); cc(20, 0);
        CHECK(until(p, audio, [toggles](const EditorState &s) { return s.tunerToggles == toggles + 1; }));
        editor.refreshFromProcessor();
        CHECK(editor.tunerMuted() && editor.tunerOpen());
        cc(20, 127); cc(20, 0);
        CHECK(until(p, audio, [toggles](const EditorState &s) { return s.tunerToggles == toggles + 2; }));
        editor.refreshFromProcessor();
        CHECK(!editor.tunerMuted() && !editor.tunerOpen());
    }
    cc(23, 127); cc(23, 0);
    CHECK(until(p, audio, [](const EditorState &s) { return s.footPage == 0; }));
    // On screen: the same switches.
    std::string why;
    CHECK(p.requestEditorSwitch(0, false, &why)); pump(300);
    CHECK(p.readEditorState().setlistPosition == SetlistPosition{0, 0, 1});
    // One owner: a switch CC cannot be mapped; a sound mapping a switch CC refuses the set.
    CHECK(!p.requestEditorMidiMap("g", "gain", 1, 22, *p.readEditorState().editToken));
    CHECK(p.lastError().find("footswitch") != std::string::npos);
    CHECK(p.requestEditorRecall(12, -1, &why)); pump(400);
    CHECK(at().first == 12);
    auto clash = set;
    CHECK(!p.requestEditorPerformanceSet(clash)); // CC 21 is mapped in this sound.
    CHECK(p.lastError().find("Control Map") != std::string::npos);
    clash.switchControllers[1] = 25;
    CHECK(p.requestEditorPerformanceSet(clash));
    p.releaseResources();
}

// The Live window: Songs made from the sound playing, a Setlist of them and its navigation,
// a footswitch given an action and a CC, and the Performance page, all through its controls.
BESSEL_TEST(editor_presets_live_window_builds_songs_setlists_and_switches, "editor_presets") {
    juce::ScopedJuceInitialiser_GUI gui;
    PresetDirectory directory;
    store(directory.bank(), 4, scenedRig(2, "first"), "First");
    store(directory.bank(), 9, scenedRig(4, "second"), "Second");
    BesselProcessor p(BesselProcessor::Interfaces::plugin, true);
    chooseBank(p, directory.bank());
    p.prepareToPlay(48000, 64);
    juce::AudioBuffer<float> audio(2, 64);
    settle(p, audio);
    auto editor = std::make_unique<BesselEditor>(p);
    editor->setVisible(true);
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
    const auto pump = [&] { for (int i = 0; i < 10; ++i) { waitEditor(p); settle(p, audio); } editor->refreshFromProcessor(); };
    const auto click = [&](const juce::String &id) { dynamic_cast<juce::Button *>(find(id))->onClick(); pump(); };
    const auto choose = [&](const juce::String &id, int item) {
        dynamic_cast<juce::ComboBox *>(find(id))->setSelectedId(item, juce::sendNotificationSync);
        pump();
    };
    click("live");
    auto *panel = dynamic_cast<LivePanel *>(find("livePanel"));
    CHECK(panel && panel->isVisible());
    // A Song with two sections, made from the sounds playing.
    choose("liveSong", 1000);
    CHECK(p.readEditorState().performance->songs.size() == 1);
    CHECK(p.requestEditorRecall(4, 1)); pump();
    click("liveAddSection");
    CHECK(p.requestEditorRecall(9, 3)); pump();
    click("liveAddSection");
    const auto songs = p.readEditorState().performance->songs;
    CHECK(songs.size() == 1 && songs[0].sections.size() == 2);
    CHECK(songs[0].sections[0].slot == 4 && songs[0].sections[0].scene == 1);
    CHECK(songs[0].sections[1].slot == 9 && songs[0].sections[1].scene == 3);
    // A section renamed in its field.
    auto *name = dynamic_cast<juce::TextEditor *>(find("liveSectionName1"));
    name->setText("Verse", juce::dontSendNotification);
    name->onReturnKey(); pump();
    CHECK(p.readEditorState().performance->songs[0].sections[0].name == "Verse");
    // A Setlist with the Song, and Next section from the start.
    choose("liveSetlist", 1000);
    choose("liveAddEntry", 1);
    CHECK(p.readEditorState().performance->setlists.size() == 1 &&
          p.readEditorState().performance->setlists[0].songs.size() == 1);
    click("liveNextSection");
    CHECK(p.readEditorState().setlistPosition == SetlistPosition{0, 0, 0});
    CHECK(p.readEditorState().activePresetSlot == 4u && p.readEditorState().scene == 1);
    CHECK(dynamic_cast<juce::Label *>(find("livePosition"))->getText().contains("Verse"));
    // A footswitch: Next section, CC 20 on channel 1; its label follows the action.
    CHECK(panel->assignSwitch(0, false, {SwitchAction::nextSection, 0, {}})); pump();
    CHECK(p.readEditorState().performance->layouts.size() == 1);
    CHECK(dynamic_cast<juce::Button *>(find("footswitch1"))->getButtonText() == "Next section");
    auto *cc = dynamic_cast<juce::TextEditor *>(find("footswitchCc1"));
    cc->setText("20", juce::dontSendNotification);
    cc->onReturnKey(); pump();
    CHECK(p.readEditorState().performance->switchControllers[0] == 20);
    cc->setText("32", juce::dontSendNotification); // Not a switch CC: refused, the field restored.
    cc->onReturnKey(); pump();
    CHECK(p.readEditorState().performance->switchControllers[0] == 20 && !panel->status().isEmpty());
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 20, 127), 0);
    p.processBlock(audio, midi);
    std::this_thread::sleep_for(std::chrono::milliseconds(150)); pump();
    CHECK(p.readEditorState().setlistPosition == SetlistPosition{0, 0, 1});
    CHECK(p.readEditorState().activePresetSlot == 9u);
    // The menu offers the sound's Scenes and the Setlist moves.
    const auto choices = panel->switchChoices();
    CHECK(std::any_of(choices.begin(), choices.end(), [](const auto &c) { return c.second == "Scene 3"; }));
    CHECK(std::any_of(choices.begin(), choices.end(), [](const auto &c) { return c.second == "Song start"; }));
    // Removing the Song takes its Setlist entry with it.
    click("liveRemoveSongButton");
    CHECK(p.readEditorState().performance->songs.empty());
    CHECK(p.readEditorState().performance->setlists[0].songs.empty());
    editor.reset();
    p.releaseResources();
}

// Backup and import: a backup holds the chosen presets, the Songs and layouts and Global Setup;
// importing always previews first: free positions are taken, occupied ones are kept unless the
// user chooses to replace them, a position changed after the preview is not replaced, and a
// backup of another format changes nothing.
BESSEL_TEST(editor_presets_backup_and_import_preview_conflicts, "editor_presets") {
    PresetDirectory a, b;
    store(a.bank(), 4, scenedRig(2, "first"), "First");
    store(a.bank(), 9, scenedRig(4, "second"), "Second");
    store(a.bank(), 30, scenedRig(5, "outside"), "Outside");
    CHECK(PresetBank(a.bank()).writeExtra(performanceSetFile, encodePerformanceSet(songsFor(4, 9))).empty());
    const juce::File globalA(juce::String((a.path / "Global Setup.json").string()));
    GlobalSettings settings;
    settings.tunerReference = 438;
    CHECK(GlobalSetup(globalA).write(settings));
    const juce::File folder(juce::String((a.path / "Friday.besselbackup").string()));
    auto written = writeBackup(a.bank(), globalA, folder, {0, 19, true, true, true});
    CHECK(written.failed.empty());
    CHECK(written.done.size() == 4); // Two presets (30 is outside 1-20), the set, Global Setup.
    CHECK(!writeBackup(a.bank(), globalA, folder, {}).failed.empty()); // Never over an existing folder.
    // Another library: position 5 holds something else, 10 is free; its own Global Setup.
    const auto otherToken = store(b.bank(), 4, scenedRig(7, "other"), "Other");
    const juce::File globalB(juce::String((b.path / "Global Setup.json").string()));
    CHECK(GlobalSetup(globalB).write(GlobalSettings{}));
    auto preview = previewImport(folder, b.bank(), globalB);
    CHECK(preview.error.empty() && preview.items.size() == 4);
    const auto item = [&](ImportItem::Kind kind, std::uint32_t slot = 0) -> ImportItem & {
        for (auto &i : preview.items) if (i.kind == kind && (kind != ImportItem::Kind::preset || i.slot == slot)) return i;
        throw std::runtime_error("no item");
    };
    CHECK(item(ImportItem::Kind::preset, 4).conflict && !item(ImportItem::Kind::preset, 4).take);
    CHECK(!item(ImportItem::Kind::preset, 9).conflict && item(ImportItem::Kind::preset, 9).take);
    CHECK(item(ImportItem::Kind::performance).take);
    CHECK(item(ImportItem::Kind::global).conflict && !item(ImportItem::Kind::global).take);
    auto report = applyImport(folder, b.bank(), globalB, preview);
    CHECK(report.failed.empty() && report.done.size() == 2 && report.skipped.size() == 2);
    const auto library = PresetBank(b.bank()).refresh();
    CHECK(library && library.value->slots[9] && library.value->slots[9]->name == "Second");
    CHECK(library.value->slots[4]->name == "Other" && library.value->slots[4]->token == otherToken);
    CHECK(decodePerformanceSet(*PresetBank(b.bank()).readExtra(performanceSetFile).value) == songsFor(4, 9));
    CHECK(GlobalSetup(globalB).read().tunerReference == 440.0);
    // Chosen to replace: position 5 and Global Setup. The preview is stale for position 5 once
    // it changes, so that one fails.
    preview = previewImport(folder, b.bank(), globalB);
    CHECK(item(ImportItem::Kind::preset, 9).same && !item(ImportItem::Kind::preset, 9).take);
    item(ImportItem::Kind::preset, 4).take = true;
    item(ImportItem::Kind::global).take = true;
    {
        auto replace = PresetBank(b.bank()).saveSlot({4, "Meanwhile 2", scenedRig(9, "meanwhile2"),
                                                       PresetBank(b.bank()).refresh().value->slots[4]->token, true});
        CHECK(replace);
    }
    report = applyImport(folder, b.bank(), globalB, preview);
    CHECK(report.failed.size() == 1 && report.done.size() == 1); // Global Setup done, position 5 refused.
    CHECK(GlobalSetup(globalB).read().tunerReference == 438.0);
    preview = previewImport(folder, b.bank(), globalB);
    item(ImportItem::Kind::preset, 4).take = true;
    report = applyImport(folder, b.bank(), globalB, preview);
    CHECK(report.failed.empty());
    CHECK(PresetBank(b.bank()).refresh().value->slots[4]->name == "First");
    // Another format: an error, and nothing to import.
    CHECK(folder.getChildFile("backup.json").replaceWithText(R"({"format": 2, "presets": []})"));
    preview = previewImport(folder, b.bank(), globalB);
    CHECK(!preview.error.empty() && preview.items.empty());
    CHECK(!applyImport(folder, b.bank(), globalB, preview).failed.empty());
}

// The Live window's backup and import: a backup of the library, then imported into another
// library after ticking a replacement in the preview; the window shows what was done.
BESSEL_TEST(editor_presets_live_window_backs_up_and_imports, "editor_presets") {
    juce::ScopedJuceInitialiser_GUI gui;
    PresetDirectory a, b;
    store(a.bank(), 4, scenedRig(2, "first"), "First");
    store(a.bank(), 40, scenedRig(4, "far"), "Far");
    store(b.bank(), 4, scenedRig(7, "other"), "Other");
    BesselProcessor p;
    chooseBank(p, a.bank());
    auto editor = std::make_unique<BesselEditor>(p);
    editor->refreshFromProcessor();
    LivePanel *panel = nullptr;
    for (auto *child : editor->getChildren()) if (auto *l = dynamic_cast<LivePanel *>(child)) panel = l;
    CHECK(panel);
    panel->sync(p.readEditorState());
    const juce::File folder(juce::String((a.path / "Set.besselbackup").string()));
    panel->backUpTo(folder); // Every position (the window's 001-120).
    CHECK(panel->shownReport().contains("Backup Set.besselbackup"));
    CHECK(folder.getChildFile("presets").getChildFile("005.preset").existsAsFile());
    CHECK(folder.getChildFile("presets").getChildFile("041.preset").existsAsFile());
    chooseBank(p, b.bank());
    panel->sync(p.readEditorState());
    panel->previewFrom(folder);
    const auto &preview = panel->shownPreview();
    CHECK(preview.error.empty());
    std::size_t five = preview.items.size();
    for (std::size_t i = 0; i < preview.items.size(); ++i)
        if (preview.items[i].kind == ImportItem::Kind::preset && preview.items[i].slot == 4) five = i;
    CHECK(five < preview.items.size() && preview.items[five].conflict && !preview.items[five].take);
    panel->tickImport(five, true);
    panel->applyImport();
    waitEditor(p);
    CHECK(panel->shownReport().contains("0 failed"));
    const auto library = PresetBank(b.bank()).refresh();
    CHECK(library.value->slots[4]->name == "First" && library.value->slots[40]->name == "Far");
    editor.reset();
}

namespace {
RigPreset driveRig() {
    auto rig = scenedRig(3, "mapped");
    rig.graph.nodes.insert(rig.graph.nodes.begin() + 2, {"drive", "drive.overdrive", 2});
    rig.graph.nodes[2].layoutSlot = 0;
    rig.graph.connections = {{"in", "out", "g", "in"}, {"g", "out", "drive", "in"}, {"drive", "out", "out", "in"}};
    return rig;
}
} // namespace

// Review fixes: a recall of the preset playing never turns Scenes on, and is refused (not
// reported done) while its Scene cannot change; a set is refused while a Control Map edit is
// still to apply; an unreadable set file is kept aside, never written over.
BESSEL_TEST(editor_presets_recall_and_set_refusals_after_review, "editor_presets") {
    PresetDirectory directory;
    store(directory.bank(), 4, nativeRig(2, "plain"), "Plain");
    store(directory.bank(), 5, driveRig(), "Drive");
    BesselProcessor p; chooseBank(p, directory.bank());
    p.prepareToPlay(48000, 64);
    juce::AudioBuffer<float> audio(2, 64);
    settle(p, audio);
    const auto pump = [&] { for (int i = 0; i < 20; ++i) { waitEditor(p); settle(p, audio); } };
    std::string why;
    CHECK(p.requestEditorRecall(4, 2, &why)); pump();
    CHECK(!p.readEditorState().scenesEnabled); // A preset without Scenes opens as it is...
    CHECK(p.requestEditorRecall(4, 2, &why)); pump();
    CHECK(!p.readEditorState().scenesEnabled); // ...and stays so when its section plays again.
    CHECK(p.requestEditorRecall(5, 0, &why)); pump();
    CHECK(p.requestEditorMidiMap("drive", "drive", 1, 30, *p.readEditorState().editToken)); // A rig edit to apply.
    why.clear();
    CHECK(!p.requestEditorRecall(5, 3, &why) && why.find("busy") != std::string::npos);
    PerformanceSet set;
    set.switchControllers[0] = 30;
    CHECK(!p.requestEditorPerformanceSet(set)); // Its Control Map is not known yet.
    pump();
    CHECK(!p.requestEditorPerformanceSet(set)); // Applied: CC 30 is in the Control Map.
    CHECK(p.lastError().find("Control Map") != std::string::npos);
    p.releaseResources();
    // An unreadable (newer) set file: kept beside the new one.
    PresetDirectory other;
    store(other.bank(), 4, scenedRig(2, "first"), "First");
    const std::string newer = R"({"format": 2, "songs": []})";
    { std::ofstream f(other.bank() / performanceSetFile, std::ios::trunc); f << newer; }
    BesselProcessor q; chooseBank(q, other.bank());
    CHECK(!q.readEditorState().performanceError.empty());
    PerformanceSet next;
    next.setlists = {{"x", {}}};
    CHECK(q.requestEditorPerformanceSet(next));
    bool kept = false;
    for (const auto &entry : std::filesystem::directory_iterator(other.bank()))
        if (entry.path().filename().string().rfind(std::string(performanceSetFile) + ".unreadable-", 0) == 0) {
            std::ifstream f(entry.path());
            kept = std::string((std::istreambuf_iterator<char>(f)), {}) == newer;
        }
    CHECK(kept);
    CHECK(q.readEditorState().performanceError.empty() && q.readEditorState().performance->setlists.size() == 1);
}

// Two windows on one library: an edit made from an older copy of the Songs and layouts is
// refused and that window shows the file as it is now, so nothing another window (or an
// import) wrote is lost.
BESSEL_TEST(editor_presets_two_windows_never_overwrite_each_others_set, "editor_presets") {
    PresetDirectory directory;
    store(directory.bank(), 4, scenedRig(2, "first"), "First");
    BesselProcessor a, b;
    chooseBank(a, directory.bank());
    chooseBank(b, directory.bank());
    auto withSong = *a.readEditorState().performance;
    withSong.songs.push_back({"s1", "From A", {}});
    CHECK(a.requestEditorPerformanceSet(withSong));
    auto fromB = *b.readEditorState().performance; // Read before A's Song.
    fromB.setlists.push_back({"From B", {}});
    CHECK(!b.requestEditorPerformanceSet(fromB));
    CHECK(b.lastError().find("Another window") != std::string::npos);
    CHECK(*b.readEditorState().performance == withSong); // Shown again as A left it.
    auto again = *b.readEditorState().performance;
    again.setlists.push_back({"From B", {}});
    CHECK(b.requestEditorPerformanceSet(again)); // Made again on the current one.
    const auto stored = decodePerformanceSet(*PresetBank(directory.bank()).readExtra(performanceSetFile).value);
    CHECK(stored && stored->songs.size() == 1 && stored->setlists.size() == 1);
    // A file written outside (an import) is not overwritten from the old copy either.
    PerformanceSet imported;
    imported.songs = {{"s9", "Imported", {}}};
    CHECK(PresetBank(directory.bank()).writeExtra(performanceSetFile, encodePerformanceSet(imported)).empty());
    auto stale = *a.readEditorState().performance;
    stale.songs.clear();
    CHECK(!a.requestEditorPerformanceSet(stale));
    CHECK(*a.readEditorState().performance == imported);
}

// A backup naming one position twice, or a file outside its presets folder: those entries are
// shown as damaged and never imported.
BESSEL_TEST(editor_presets_import_refuses_duplicate_and_outside_entries, "editor_presets") {
    PresetDirectory a, b;
    store(a.bank(), 4, scenedRig(2, "first"), "First");
    const juce::File folder(juce::String((a.path / "One.besselbackup").string()));
    CHECK(writeBackup(a.bank(), juce::File(), folder, {0, 119, true, false, false}).failed.empty());
    CHECK(folder.getChildFile("backup.json").replaceWithText(R"({"format": 1, "presets": [
        {"slot": 4, "name": "First", "file": "presets/005.preset"},
        {"slot": 4, "name": "Again", "file": "presets/005.preset"},
        {"slot": 6, "name": "Out", "file": "presets/../../x.preset"}], "assets": []})"));
    const juce::File global(juce::String((b.path / "Global Setup.json").string()));
    auto preview = previewImport(folder, b.bank(), global);
    CHECK(preview.error.empty() && preview.items.size() == 3);
    CHECK(preview.items[0].take && preview.items[1].problem.find("second entry") != std::string::npos);
    CHECK(!preview.items[2].problem.empty() && !preview.items[2].take);
    preview.items[1].take = preview.items[2].take = true; // Ticked anyway: still refused.
    const auto report = applyImport(folder, b.bank(), global, preview);
    CHECK(report.done.size() == 1 && report.failed.size() == 2);
    const auto library = PresetBank(b.bank()).refresh();
    CHECK(library.value->slots[4]->name == "First" && !library.value->slots[6]);
}

// Second review fixes: a row edit made on rows built from an older set is refused (its index may
// name another item); a backup changed after the preview is not imported; a switch held down
// through an unrelated edit of the set still has its release heard.
BESSEL_TEST(editor_presets_stale_rows_changed_backups_and_held_switches, "editor_presets") {
    juce::ScopedJuceInitialiser_GUI gui;
    PresetDirectory directory;
    store(directory.bank(), 4, scenedRig(2, "first"), "First");
    BesselProcessor p(BesselProcessor::Interfaces::plugin, true);
    chooseBank(p, directory.bank());
    p.prepareToPlay(48000, 64);
    juce::AudioBuffer<float> audio(2, 64);
    settle(p, audio);
    auto set = songsFor(4, 4);
    CHECK(p.requestEditorPerformanceSet(set));
    auto editor = std::make_unique<BesselEditor>(p);
    LivePanel *panel = nullptr;
    for (auto *child : editor->getChildren()) if (auto *l = dynamic_cast<LivePanel *>(child)) panel = l;
    CHECK(panel);
    panel->setVisible(true);
    editor->refreshFromProcessor();
    // Rows for the Opener's three sections; another window removes two of them.
    std::function<juce::Component *(juce::Component *, const juce::String &)> walk =
        [&](juce::Component *c, const juce::String &id) -> juce::Component * {
        if (c->getComponentID() == id) return c;
        for (auto *child : c->getChildren()) if (auto *f = walk(child, id)) return f;
        return nullptr;
    };
    auto *third = dynamic_cast<juce::TextEditor *>(walk(editor.get(), "liveSectionName3"));
    CHECK(third);
    BesselProcessor other; chooseBank(other, directory.bank());
    auto shorter = *other.readEditorState().performance;
    shorter.songs[0].sections.resize(1);
    CHECK(other.requestEditorPerformanceSet(shorter));
    CHECK(!p.requestEditorPerformanceSet(set)); // p now holds the shorter set; the rows are still the old ones.
    third->setText("Bridge", juce::dontSendNotification);
    third->onFocusLost(); // Refused, not written past the end.
    CHECK(panel->status().contains("changed meanwhile"));
    CHECK(*p.readEditorState().performance == shorter);
    editor.reset();
    // A held switch, then an edit that leaves the foot controller as it was.
    auto pedal = shorter;
    FootswitchLayout layout{"Main", {FootswitchPage{}}};
    layout.pages[0].switches[0] = {"Next", 0xff336699, {SwitchAction::nextSection, 0, {}}, {SwitchAction::songStart, 0, {}}};
    pedal.layouts = {layout};
    pedal.switchControllers[0] = 20;
    CHECK(p.requestEditorPerformanceSet(pedal));
    CHECK(p.requestEditorSetlistPosition({0, 0, 0}));
    for (int i = 0; i < 20; ++i) { waitEditor(p); settle(p, audio); } // Loaded and applied.
    const auto cc = [&](int value) {
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 20, value), 0);
        p.processBlock(audio, midi);
    };
    cc(127);
    auto renamed = pedal;
    renamed.songs[0].name = "Renamed";
    CHECK(setAccepted(p, renamed, audio)); // Right after a press: the switch thread may hold the lock.
    cc(0); // Released within the hold time: the press (next section), not the hold.
    for (int i = 0; i < 30; ++i) { waitEditor(p); settle(p, audio); std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
    CHECK(p.readEditorState().setlistPosition == SetlistPosition{0, 2, 0}); // Past the one-section Opener.
    p.releaseResources();
    // A backup changed after its preview: not imported.
    PresetDirectory target;
    const juce::File folder(juce::String((directory.path / "B.besselbackup").string()));
    CHECK(writeBackup(directory.bank(), juce::File(), folder, {0, 119, true, true, false}).failed.empty());
    const juce::File global(juce::String((target.path / "Global Setup.json").string()));
    auto preview = previewImport(folder, target.bank(), global);
    CHECK(preview.error.empty() && preview.items.size() == 2);
    store(target.bank(), 30, scenedRig(5, "x"), "X"); // Unrelated: the library itself is fine.
    const auto bytes = folder.getChildFile("presets").getChildFile("005.preset");
    CHECK(bytes.replaceWithText("changed"));
    const auto report = applyImport(folder, target.bank(), global, preview);
    CHECK(report.failed.size() == 1 && report.failed[0].find("backup changed") != std::string::npos);
    CHECK(!PresetBank(target.bank()).refresh().value->slots[4]);
}

// Latching pedals (every change is a press), alias switches (doing what another switch does) and
// per-preset layouts (loading a position shows its own layout, others the startup one); the set
// file keeps them, and a file written before them reads as none.
BESSEL_TEST(editor_presets_latching_alias_and_per_preset_layouts, "editor_presets") {
    PresetDirectory directory;
    store(directory.bank(), 4, scenedRig(2, "first"), "First");
    store(directory.bank(), 9, scenedRig(4, "second"), "Second");
    BesselProcessor p(BesselProcessor::Interfaces::plugin, true);
    chooseBank(p, directory.bank());
    p.prepareToPlay(48000, 64);
    juce::AudioBuffer<float> audio(2, 64);
    settle(p, audio);
    auto set = songsFor(4, 9);
    FootswitchLayout main{"Main", {FootswitchPage{}, FootswitchPage{}}}, solo{"Solo", {FootswitchPage{}}};
    main.pages[0].switches[0] = {"Next", 0xff336699, {SwitchAction::nextSection, 0, {}}, {}}; // Latching: no hold.
    main.pages[0].switches[1] = {"Start", 0xff336699, {SwitchAction::songStart, 0, {}}, {SwitchAction::tuner, 0, {}}};
    main.pages[1].switches[2] = {"Alias", 0xff336699, {SwitchAction::alias, 0, {}}, {SwitchAction::alias, 1, {}}};
    main.pages[0].switches[3] = {"Page", 0xff336699, {SwitchAction::nextPage, 0, {}}, {}};
    set.layouts = {main, solo};
    set.switchControllers = {20, -1, 22, 23, -1, -1, -1, -1};
    set.switchLatching[0] = true;
    set.presetLayouts = {{9, 1}};
    CHECK(validate(set).empty());
    auto back = decodePerformanceSet(encodePerformanceSet(set));
    CHECK(back && *back == set);
    CHECK(switchBinding(main, 1, 2, false).action == SwitchAction::nextSection); // The alias followed.
    CHECK(switchBinding(main, 1, 2, true).action == SwitchAction::tuner); // Switch 2's hold.
    auto bad = set;
    bad.layouts[0].pages[0].switches[1].press = {SwitchAction::alias, 1 * switchesPerPage + 2, {}}; // To an alias.
    CHECK(!validate(bad).empty());
    bad = set;
    bad.presetLayouts = {{9, 5}};
    CHECK(!validate(bad).empty());
    CHECK(decodePerformanceSet(R"({"format": 1, "switchControllers": [20, -1, -1, -1, -1, -1, -1, -1]})")->switchLatching ==
          std::array<bool, switchesPerPage>{}); // Written before latching: none.
    CHECK(p.requestEditorPerformanceSet(set));
    const auto pump = [&](int ms) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        do { waitEditor(p); settle(p, audio); std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
        while (std::chrono::steady_clock::now() < end);
    };
    const auto cc = [&](int controller, int value) {
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::controllerEvent(1, controller, value), 0);
        p.processBlock(audio, midi);
    };
    // Latching: on, then off, each a press (next section); never a hold however long.
    cc(20, 127);
    CHECK(until(p, audio, [](const EditorState &s) { return s.setlistPosition == SetlistPosition{0, 0, 0}; }));
    pump(holdMilliseconds + 100);
    CHECK(p.readEditorState().setlistPosition == SetlistPosition{0, 0, 0}); // Never a hold.
    cc(20, 0);
    CHECK(until(p, audio, [](const EditorState &s) { return s.setlistPosition == SetlistPosition{0, 0, 1}; }));
    // Position 9 has its own layout: the next section loads it and shows "Solo".
    cc(20, 127);
    CHECK(until(p, audio, [](const EditorState &s) { return s.activePresetSlot == 9u && s.footLayout == 1; }));
    // The Opener's first section (position 5, no layout of its own): back to the startup layout.
    CHECK(p.requestEditorSetlistPosition({0, 0, 0})); pump(300);
    CHECK(p.readEditorState().footLayout == 0 && p.readEditorState().footPage == 0);
    // Page 2's alias does what switch 1 does.
    cc(23, 127); cc(23, 0);
    CHECK(until(p, audio, [](const EditorState &s) { return s.footPage == 1; }));
    CHECK(p.requestEditorSwitch(2, false)); pump(300);
    CHECK(p.readEditorState().setlistPosition == SetlistPosition{0, 0, 1});
    std::string why;
    CHECK(!p.requestEditorSwitchAction({SwitchAction::alias, 0, {}}, &why));
    p.releaseResources();
}

// 12-02 intermittent: a pedal press is acted on by the switch thread, so the load it starts may
// begin after any read the test makes, and that thread may hold the main lock just when a set edit
// comes. Many presses, each loading another position, every "next" one followed at once by a set edit: the
// helpers must judge on one read (waitEditor) and take a busy refusal as "try again" (setAccepted).
BESSEL_TEST(editor_presets_pedal_loads_race_the_test_reads, "editor_presets") {
    PresetDirectory directory;
    store(directory.bank(), 4, scenedRig(2, "first"), "First");
    store(directory.bank(), 9, scenedRig(4, "second"), "Second");
    BesselProcessor p(BesselProcessor::Interfaces::plugin, true);
    chooseBank(p, directory.bank());
    p.prepareToPlay(48000, 64);
    juce::AudioBuffer<float> audio(2, 64);
    settle(p, audio);
    auto set = songsFor(4, 9); // Verse (0, 0, 1) is position 5, Chorus (0, 0, 2) position 10.
    FootswitchLayout main{"Main", {FootswitchPage{}}};
    main.pages[0].switches[0] = {"Next", 0xff336699, {SwitchAction::nextSection, 0, {}}, {}};
    main.pages[0].switches[1] = {"Back", 0xff336699, {SwitchAction::previousSection, 0, {}}, {}};
    set.layouts = {main};
    set.switchControllers = {20, 21, -1, -1, -1, -1, -1, -1};
    set.switchLatching[0] = set.switchLatching[1] = true; // Every change a press: no hold timing.
    CHECK(setAccepted(p, set, audio));
    const auto cc = [&](int controller, int value) {
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::controllerEvent(1, controller, value), 0);
        p.processBlock(audio, midi);
    };
    const auto at = [](SetlistPosition want) { return [want](const EditorState &s) { return s.setlistPosition == want; }; };
    cc(20, 127);
    CHECK(until(p, audio, at({0, 0, 0})));
    cc(20, 0);
    CHECK(until(p, audio, at({0, 0, 1})));
    for (int i = 0; i < 20; ++i) {
        set.songs[0].name = "Opener " + std::to_string(i);
        cc(20, i % 2 ? 0 : 127);
        CHECK(setAccepted(p, set, audio));
        CHECK(until(p, audio, at({0, 0, 2})));
        CHECK(until(p, audio, [](const EditorState &s) { return s.activePresetSlot == 9u; }));
        cc(21, i % 2 ? 0 : 127);
        CHECK(until(p, audio, at({0, 0, 1})));
        CHECK(until(p, audio, [](const EditorState &s) { return s.activePresetSlot == 4u; }));
    }
    CHECK(p.readEditorState().performance->songs[0].name == "Opener 19");
    p.releaseResources();
}

// Third review fixes: a preset without its own layout leaves the chosen layout alone (unless the
// last one had its own); a load that fails leaves the layout; a latching pedal left latched (its
// first message "up") still acts; a latching switch has no hold.
BESSEL_TEST(editor_presets_layout_follows_only_own_layouts_and_latching_starts_anywhere, "editor_presets") {
    PresetDirectory directory;
    const auto first = store(directory.bank(), 4, scenedRig(2, "first"), "First");
    store(directory.bank(), 9, scenedRig(4, "second"), "Second");
    store(directory.bank(), 12, scenedRig(5, "third"), "Third");
    BesselProcessor p(BesselProcessor::Interfaces::plugin, true);
    chooseBank(p, directory.bank());
    p.prepareToPlay(48000, 64);
    juce::AudioBuffer<float> audio(2, 64);
    settle(p, audio);
    const auto pump = [&](int ms) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        do { waitEditor(p); settle(p, audio); std::this_thread::sleep_for(std::chrono::milliseconds(5)); }
        while (std::chrono::steady_clock::now() < end);
    };
    PerformanceSet set;
    FootswitchLayout a{"A", {FootswitchPage{}, FootswitchPage{}}}, b{"B", {FootswitchPage{}}};
    a.pages[0].switches[0] = {"Page", 0xff336699, {SwitchAction::nextPage, 0, {}}, {}};
    set.layouts = {a, b};
    set.switchControllers[0] = 20;
    set.switchLatching[0] = true;
    CHECK(p.requestEditorPerformanceSet(set));
    // No position has its own layout: a load keeps the layout chosen.
    CHECK(p.requestEditorFootLayout(1, 0));
    CHECK(p.requestEditorRecall(4, -1)); pump(300);
    CHECK(p.readEditorState().activePresetSlot == 4u && p.readEditorState().footLayout == 1);
    // Position 10 has layout A of its own... a load of it that fails leaves the layout.
    set.presetLayouts = {{9, 0}};
    CHECK(p.requestEditorPerformanceSet(set));
    CHECK(p.requestEditorLoadPreset(9, first)); pump(300); // The token of another position: refused in the job.
    CHECK(p.readEditorState().activePresetSlot == 4u && p.readEditorState().footLayout == 1);
    CHECK(p.requestEditorRecall(9, -1)); pump(300);
    CHECK(p.readEditorState().footLayout == 0);
    // ...and position 13 (none of its own) after it: back to the startup layout (A, as it happens).
    CHECK(p.requestEditorFootLayout(0, 1));
    CHECK(p.requestEditorRecall(12, -1)); pump(300);
    CHECK(p.readEditorState().footLayout == 0); // The startup layout was already shown: its page stays.
    CHECK(p.requestEditorFootLayout(0, 0));
    // Latching pedal left latched: its first message is "up", and it still turns the page.
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 20, 0), 0);
    p.processBlock(audio, midi);
    CHECK(until(p, audio, [](const EditorState &s) { return s.footPage == 1; }));
    // A hold on a latching switch is refused.
    auto held = set;
    held.layouts[0].pages[0].switches[0].hold = {SwitchAction::tuner, 0, {}};
    CHECK(!validate(held).empty());
    CHECK(!decodePerformanceSet(R"({"format": 1, "switchLatching": "yes"})"));
    p.releaseResources();
}

// Fourth review fixes: a file giving a latching switch a hold opens (the hold dropped); a load of
// a preset whose own layout is the one shown keeps the page; a layout chosen by hand stays when a
// preset without its own layout loads.
BESSEL_TEST(editor_presets_latching_file_page_kept_and_hand_choice_kept, "editor_presets") {
    PerformanceSet old;
    FootswitchLayout a{"A", {FootswitchPage{}, FootswitchPage{}}}, b{"B", {FootswitchPage{}}};
    a.pages[0].switches[0] = {"X", 0xff336699, {SwitchAction::nextPage, 0, {}}, {SwitchAction::tuner, 0, {}}};
    old.layouts = {a, b};
    old.switchLatching[0] = true; // As an earlier build could write it: latching, with a hold.
    const auto bytes = encodePerformanceSet(old);
    const auto opened = decodePerformanceSet(bytes);
    CHECK(opened && opened->switchLatching[0] && opened->layouts[0].pages[0].switches[0].hold.action == SwitchAction::none);

    PresetDirectory directory;
    store(directory.bank(), 4, scenedRig(2, "first"), "First");
    store(directory.bank(), 9, scenedRig(4, "second"), "Second");
    store(directory.bank(), 12, scenedRig(5, "third"), "Third");
    BesselProcessor p;
    chooseBank(p, directory.bank());
    p.prepareToPlay(48000, 64);
    juce::AudioBuffer<float> audio(2, 64);
    settle(p, audio);
    const auto pump = [&] { for (int i = 0; i < 20; ++i) { waitEditor(p); settle(p, audio); } };
    PerformanceSet set;
    set.layouts = {a, b};
    set.layouts[0].pages[0].switches[0].hold = {};
    set.presetLayouts = {{4, 0}, {9, 0}};
    CHECK(p.requestEditorPerformanceSet(set));
    CHECK(p.requestEditorRecall(4, -1)); pump();
    CHECK(p.requestEditorFootLayout(0, 1));
    CHECK(p.requestEditorRecall(9, -1)); pump(); // Its own layout is A, shown: the page stays.
    CHECK(p.readEditorState().footLayout == 0 && p.readEditorState().footPage == 1);
    CHECK(p.requestEditorFootLayout(1, 0)); // Chosen by hand...
    CHECK(p.requestEditorRecall(12, -1)); pump(); // ...and kept by a preset without a layout of its own.
    CHECK(p.readEditorState().footLayout == 1);
    p.releaseResources();
}

// The Live window's layout controls: Latch (refused while the switch has a hold), the startup
// layout, this preset's own layout, and removing a layout renumbers what pointed past it.
BESSEL_TEST(editor_presets_live_window_latch_and_layout_controls, "editor_presets") {
    juce::ScopedJuceInitialiser_GUI gui;
    PresetDirectory directory;
    store(directory.bank(), 4, scenedRig(2, "first"), "First");
    BesselProcessor p;
    chooseBank(p, directory.bank());
    p.prepareToPlay(48000, 64);
    juce::AudioBuffer<float> audio(2, 64);
    settle(p, audio);
    CHECK(p.requestEditorRecall(4, -1));
    for (int i = 0; i < 20; ++i) { waitEditor(p); settle(p, audio); }
    PerformanceSet set;
    FootswitchLayout a{"A", {FootswitchPage{}}}, b{"B", {FootswitchPage{}}}, c{"C", {FootswitchPage{}}};
    a.pages[0].switches[0] = {"X", 0xff336699, {SwitchAction::nextPage, 0, {}}, {SwitchAction::tuner, 0, {}}};
    set.layouts = {a, b, c};
    set.startupLayout = 2;
    set.presetLayouts = {{4, 2}};
    CHECK(p.requestEditorPerformanceSet(set));
    auto editor = std::make_unique<BesselEditor>(p);
    LivePanel *panel = nullptr;
    for (auto *child : editor->getChildren()) if (auto *l = dynamic_cast<LivePanel *>(child)) panel = l;
    panel->setVisible(true);
    const auto find = [&](const juce::String &id) -> juce::Component * {
        std::function<juce::Component *(juce::Component *)> walk = [&](juce::Component *x) -> juce::Component * {
            if (x->getComponentID() == id) return x;
            for (auto *child : x->getChildren()) if (auto *f = walk(child)) return f;
            return nullptr;
        };
        auto *found = walk(editor.get());
        if (!found) throw std::runtime_error("no component " + id.toStdString());
        return found;
    };
    const auto pump = [&] { for (int i = 0; i < 5; ++i) { waitEditor(p); settle(p, audio); } editor->refreshFromProcessor(); };
    CHECK(p.requestEditorFootLayout(0, 0)); pump();
    // Latch on switch 1: refused (it has a hold), nothing removed.
    auto *latch = dynamic_cast<juce::ToggleButton *>(find("footswitchLatch1"));
    latch->setToggleState(true, juce::dontSendNotification);
    latch->onClick(); pump();
    CHECK(!p.readEditorState().performance->switchLatching[0] && !latch->getToggleState());
    CHECK(p.readEditorState().performance->layouts[0].pages[0].switches[0].hold.action == SwitchAction::tuner);
    CHECK(panel->status().contains("hold"));
    // Latch on switch 2 (no hold): taken.
    auto *latch2 = dynamic_cast<juce::ToggleButton *>(find("footswitchLatch2"));
    latch2->setToggleState(true, juce::dontSendNotification);
    latch2->onClick(); pump();
    CHECK(p.readEditorState().performance->switchLatching[1]);
    // Startup layout B; this preset's own layout A.
    dynamic_cast<juce::ComboBox *>(find("liveStartupLayout"))->setSelectedId(2, juce::sendNotificationSync); pump();
    CHECK(p.readEditorState().performance->startupLayout == 1);
    dynamic_cast<juce::ComboBox *>(find("livePresetLayout"))->setSelectedId(2, juce::sendNotificationSync); pump();
    CHECK(p.readEditorState().performance->presetLayouts == std::vector<PerformanceSet::PresetLayout>{{4, 0}});
    // Remove layout A (its only page): position 5's own layout goes; the startup layout B becomes 1.
    dynamic_cast<juce::Button *>(find("liveRemovePage"))->onClick(); pump();
    const auto after = *p.readEditorState().performance;
    CHECK(after.layouts.size() == 2 && after.layouts[0].name == "B" && after.startupLayout == 0);
    CHECK(after.presetLayouts.empty());
    editor.reset();
    p.releaseResources();
}

// Preset tags and the browser's filter (12-08): any tag within a group, every group chosen;
// Factory / User exclusive (neither: both); Favorites and the search narrow; a number is a
// position. The tags file round-trips, and a damaged one is never overwritten.
BESSEL_TEST(preset_tags_filter_and_tags_file, "editor_presets") {
    const auto bit = [](std::string_view name) { return tagMaskOf({std::string(name)}); };
    CHECK(presetTagCount() == 18 && bit("Clean") == 1u && bit("Indie") == (1u << 17) && bit("Nope") == 0u);
    const PresetRow clean{false, 4, "Glass Clean", bit("Clean") | bit("Guitar") | bit("Jazz"), true};
    const PresetRow lead{false, 9, "Big Lead", bit("Lead") | bit("Guitar") | bit("Metal"), false};
    const PresetRow empty{false, 10, {}, 0, false};
    const PresetRow factory{true, 0, "Factory One", bit("Crunch"), false};
    PresetFilter f;
    CHECK(presetMatches(f, clean) && presetMatches(f, factory) && !presetMatches(f, empty)); // Empty: User view only.
    f.side = PresetFilter::Side::user;
    CHECK(presetMatches(f, empty) && presetMatches(f, lead) && !presetMatches(f, factory));
    f.side = PresetFilter::Side::factory;
    CHECK(presetMatches(f, factory) && !presetMatches(f, clean));
    f = {};
    f.tags = bit("Clean") | bit("Lead"); // Either, within Character.
    CHECK(presetMatches(f, clean) && presetMatches(f, lead) && !presetMatches(f, factory));
    f.tags |= bit("Metal"); // And Genre Metal.
    CHECK(!presetMatches(f, clean) && presetMatches(f, lead));
    f = {};
    f.favorites = true;
    CHECK(presetMatches(f, clean) && !presetMatches(f, lead));
    f = {};
    f.search = "lead";
    CHECK(presetMatches(f, lead) && !presetMatches(f, clean));
    f.search = "5";
    CHECK(presetMatches(f, clean) && !presetMatches(f, lead));
    f.search = "005";
    CHECK(presetMatches(f, clean));
    f.side = PresetFilter::Side::user;
    f.search = "11";
    CHECK(presetMatches(f, empty));

    PresetTagSet set;
    set.slots[4] = clean.tags;
    set.slots[119] = bit("Ambient");
    CHECK(decodePresetTags(encodePresetTags(set)) == set);
    CHECK(decodePresetTags("") == PresetTagSet{});
    CHECK(!decodePresetTags("{not json"));
    PresetDirectory d;
    store(d.bank(), 4, nativeRig(2, "one"), "One");
    CHECK(storePresetTags(d.bank(), 4, clean.tags));
    CHECK(storePresetTags(d.bank(), 9, lead.tags));
    const auto read = readPresetTags(d.bank());
    CHECK(read && read->slots[4] == clean.tags && read->slots[9] == lead.tags);
    CHECK(PresetBank(d.bank()).writeExtra(presetTagsFile, "{damaged").empty());
    std::string why;
    CHECK(!storePresetTags(d.bank(), 4, 0, &why) && !why.empty());
    CHECK(*PresetBank(d.bank()).readExtra(presetTagsFile).value == "{damaged"); // Left as it was.
}

// One preset as a file: written and read back the same (name, tags and the preset's bytes).
BESSEL_TEST(preset_file_round_trips_and_refuses_others, "editor_presets") {
    PresetDirectory d;
    const juce::File file(juce::String((d.path / "One.besselpreset").string()));
    PresetFileContents contents{"Glass Clean", tagMaskOf({"Clean", "Jazz"}), scenedRig(3, "glass")};
    CHECK(writePresetFile(file, contents));
    const auto back = readPresetFile(file);
    CHECK(back && back->name == "Glass Clean" && back->tags == contents.tags);
    CHECK(*encodePreset(back->preset).value == *encodePreset(contents.preset).value);
    const juce::File other(juce::String((d.path / "Other.besselpreset").string()));
    CHECK(other.replaceWithText("{\"format\":\"something\"}"));
    std::string why;
    CHECK(!readPresetFile(other, &why) && !why.empty());
}

// Rename (12-08): the preset in the library gets the new name and tags; edits not saved stay
// unsaved, the window stays bound to it, and the next Save is not refused as stale. Save then
// keeps the tags.
BESSEL_TEST(editor_presets_rename_keeps_unsaved_edits_and_binding, "editor_presets") {
    PresetDirectory directory;
    BesselProcessor p;
    setGain(p, 2);
    chooseBank(p, directory.bank());
    CHECK(p.requestEditorSavePresetSnapshot(*p.captureEditorPresetSaveSnapshot().value, 40, "Clean two", {}, false,
                                            tagMaskOf({"Clean"})));
    waitEditor(p);
    auto state = p.readEditorState();
    CHECK(state.activePresetSlot == 40 && state.presetTags && state.presetTags->slots[40] == tagMaskOf({"Clean"}));
    const auto token = state.activePresetToken;
    setGain(p, 3); // Not saved.
    std::string why;
    CHECK(!p.requestEditorStorePreset(41, "Nothing there", {}, std::nullopt, std::nullopt, &why) && !why.empty());
    CHECK(p.requestEditorStorePreset(40, "Renamed", token, std::nullopt, tagMaskOf({"Lead", "Rock"}), &why));
    waitEditor(p);
    state = p.readEditorState();
    CHECK(state.bank->slots[40]->name == "Renamed" && state.activePresetName == "Renamed");
    CHECK(state.activePresetSlot == 40 && state.activePresetToken == state.bank->slots[40]->token &&
          state.activePresetToken != token);
    CHECK(state.presetTags->slots[40] == tagMaskOf({"Lead", "Rock"}));
    CHECK_NEAR(state.requestedGain, 3, 1e-6); // The edit stays, unsaved.
    CHECK_NEAR(slotValue(PresetBank(directory.bank()).readSlot(40).value->preset), .5625f, 1e-7); // Saved as it was.
    CHECK(p.requestEditorSavePreset(40, state.activePresetName, state.activePresetToken, true));
    waitEditor(p);
    state = p.readEditorState();
    CHECK(state.error.empty() && state.activePresetSlot == 40);
    CHECK_NEAR(slotValue(PresetBank(directory.bank()).readSlot(40).value->preset), normalized(3), 1e-6);
    CHECK(state.presetTags->slots[40] == tagMaskOf({"Lead", "Rock"})); // Save keeps them.
    // A stale token (renamed elsewhere since) is refused by the library.
    CHECK(p.requestEditorStorePreset(40, "Again", token, std::nullopt, std::nullopt));
    waitEditor(p);
    CHECK(p.readEditorState().bank->slots[40]->name == "Renamed" && !p.readEditorState().error.empty());
}

// Import preset: only into an empty position, and the sound playing stays as it is.
BESSEL_TEST(editor_presets_import_only_into_an_empty_position, "editor_presets") {
    PresetDirectory directory;
    store(directory.bank(), 4, nativeRig(2, "four"), "Four");
    BesselProcessor p;
    setGain(p, 5);
    chooseBank(p, directory.bank());
    std::string why;
    CHECK(!p.requestEditorStorePreset(4, "Over", {}, nativeRig(1, "x"), std::nullopt, &why) && !why.empty());
    CHECK(p.requestEditorStorePreset(7, "Imported", {}, scenedRig(4, "imp"), tagMaskOf({"Bass"}), &why));
    waitEditor(p);
    const auto state = p.readEditorState();
    CHECK(state.bank->slots[7] && state.bank->slots[7]->name == "Imported" && state.bank->slots[4]->name == "Four");
    CHECK(state.presetTags->slots[7] == tagMaskOf({"Bass"}));
    CHECK(!state.activePresetSlot);
    CHECK_NEAR(state.requestedGain, 5, 1e-6);
    CHECK(*encodePreset(PresetBank(directory.bank()).readSlot(7).value->preset).value ==
          *encodePreset(*validatePreset(scenedRig(4, "imp")).value).value);
}

// A library backup carries each preset's tags.
BESSEL_TEST(editor_presets_backup_keeps_tags, "editor_presets") {
    PresetDirectory a, b;
    store(a.bank(), 4, scenedRig(2, "first"), "First");
    CHECK(storePresetTags(a.bank(), 4, tagMaskOf({"Crunch", "Blues"})));
    const juce::File global(juce::String((a.path / "Global Setup.json").string()));
    const juce::File folder(juce::String((a.path / "Tags.besselbackup").string()));
    CHECK(writeBackup(a.bank(), global, folder, {0, 119, true, false, false}).failed.empty());
    auto preview = previewImport(folder, b.bank(), global);
    CHECK(preview.error.empty() && preview.items.size() == 1 && preview.items[0].take);
    CHECK(applyImport(folder, b.bank(), global, preview).failed.empty());
    const auto tags = readPresetTags(b.bank());
    CHECK(tags && tags->slots[4] == tagMaskOf({"Crunch", "Blues"}));
    // The same preset there with other tags: not the same, so not taken unless ticked.
    CHECK(storePresetTags(b.bank(), 4, 0));
    preview = previewImport(folder, b.bank(), global);
    CHECK(!preview.items[0].same && preview.items[0].conflict);
}

// The preset browser: the Preset button opens it over the editor; a click loads a preset, a
// double click (after its first click) closes it without loading again; a click on an empty
// position only selects it; User lists all 120 positions; Favorites are this user's.
BESSEL_TEST(editor_presets_browser_clicks_filters_and_favorites, "editor_presets") {
    juce::ScopedJuceInitialiser_GUI gui;
    PresetDirectory directory;
    const auto four = store(directory.bank(), 4, nativeRig(2, "four"), "Four");
    store(directory.bank(), 9, nativeRig(4, "nine"), "Nine");
    BesselProcessor p;
    chooseBank(p, directory.bank());
    auto editor = std::make_unique<BesselEditor>(p);
    editor->refreshFromProcessor();
    const auto find = [&](const juce::String &id) -> juce::Component * {
        std::function<juce::Component *(juce::Component *)> walk = [&](juce::Component *c) -> juce::Component * {
            if (c->getComponentID() == id) return c;
            for (auto *child : c->getChildren()) if (auto *f = walk(child)) return f;
            return nullptr;
        };
        return walk(editor.get());
    };
    auto *button = dynamic_cast<juce::Button *>(find("presetSelector"));
    CHECK(button && button->getButtonText() == "Preset");
    button->onClick();
    auto *browser = dynamic_cast<PresetBrowser *>(find("presetBrowser"));
    CHECK(browser && browser->isVisible() && browser->getBounds() == editor->getLocalBounds());
    CHECK(browser->shown().size() == 2); // All: the saved ones.
    browser->clickRow(0, false);
    waitEditor(p);
    CHECK(p.readEditorState().activePresetSlot == 4 && p.readEditorState().activePresetToken == four);
    CHECK(browser->isVisible());
    editor->refreshFromProcessor();
    CHECK(button->getButtonText() == "005 / Four");
    // A double click as JUCE sends it: clicked, clicked again, then double-clicked. Neither the
    // second click nor the double click loads again; the double click closes.
    browser->clickRow(1, false); // 010 Nine
    browser->clickRow(1, false);
    CHECK(browser->isVisible());
    browser->clickRow(1, true);
    CHECK(!browser->isVisible());
    waitEditor(p);
    CHECK(p.readEditorState().activePresetSlot == 9 && p.readEditorState().error.empty());
    // Another preset played since (not from the browser): a click on the first one loads it.
    CHECK(p.requestEditorLoadPreset(4, four)); waitEditor(p); editor->refreshFromProcessor();
    button->onClick();
    browser->clickRow(1, false);
    waitEditor(p);
    CHECK(p.readEditorState().activePresetSlot == 9);
    browser->setVisible(false);
    button->onClick();
    PresetFilter user;
    user.side = PresetFilter::Side::user;
    browser->setFilter(user);
    CHECK(browser->shown().size() == 120);
    browser->clickRow(2, false); // Position 003, empty: selected only.
    CHECK(browser->selected() && browser->selected()->slot == 2 && !p.readEditorState().editorBusy);
    CHECK(p.readEditorState().activePresetSlot == 9);
    // Favourites: per user (AssetLibrary), by library and position.
    CHECK(AssetLibrary().setFavorite(juce::String(directory.bank().string()), 9, true));
    browser->setVisible(false);
    button->onClick();
    PresetFilter favorites;
    favorites.favorites = true;
    browser->setFilter(favorites);
    CHECK(browser->shown().size() == 1 && browser->shown()[0].slot == 9);
    CHECK(AssetLibrary().setFavorite(juce::String(directory.bank().string()), 9, false));
    editor.reset();
}

// Unsaved changes (12-09): a click on another preset while the sound differs from the preset as
// loaded or saved asks first. Cancel (or Esc) keeps the sound; Don't Save loads; Save saves (Save
// As for a sound with no position) and loads once that is done, and nothing loads when the save
// is cancelled. A change undone by hand is no change. The rest of a double click asks no more.
BESSEL_TEST(editor_presets_click_asks_before_dropping_unsaved_changes, "editor_presets") {
    juce::ScopedJuceInitialiser_GUI gui;
    PresetDirectory directory;
    store(directory.bank(), 4, nativeRig(2, "four"), "Four");
    store(directory.bank(), 9, nativeRig(4, "nine"), "Nine");
    BesselProcessor p;
    chooseBank(p, directory.bank());
    auto editor = std::make_unique<BesselEditor>(p);
    editor->refreshFromProcessor();
    const auto find = [&](const juce::String &id) -> juce::Component * {
        std::function<juce::Component *(juce::Component *)> walk = [&](juce::Component *c) -> juce::Component * {
            if (c->getComponentID() == id) return c;
            for (auto *child : c->getChildren()) if (auto *f = walk(child)) return f;
            return nullptr;
        };
        return walk(editor.get());
    };
    const auto settled = [&] { waitEditor(p); editor->refreshFromProcessor(); waitEditor(p); editor->refreshFromProcessor(); };
    dynamic_cast<juce::Button *>(find("presetSelector"))->onClick();
    auto *browser = dynamic_cast<PresetBrowser *>(find("presetBrowser"));
    CHECK(browser && browser->isVisible() && browser->shown().size() == 2);
    const auto click = [&](std::uint32_t slot, bool twice = false) {
        for (int i = 0; i < static_cast<int>(browser->shown().size()); ++i)
            if (browser->shown()[static_cast<std::size_t>(i)].slot == slot) browser->clickRow(i, twice);
    };
    // The sound at start, changed, with no position: Save opens Save As; cancelling it loads nothing.
    setGain(p, 5);
    click(4);
    CHECK(browser->asking() && !p.readEditorState().editorBusy && editor->dialogOpen());
    browser->answerUnsaved(PresetBrowser::Unsaved::save);
    auto *form = find("presetDialog");
    CHECK(form && form->isVisible());
    dynamic_cast<juce::Button *>(find("presetCancel"))->onClick();
    settled();
    CHECK(!p.readEditorState().activePresetSlot && !browser->asking());
    CHECK_NEAR(p.readEditorState().requestedGain, 5, 1e-5);
    CHECK(dynamic_cast<juce::Label *>(find("presetBrowserNote"))->getText().startsWith("Not loaded"));
    // Again, saved this time (the first empty position, 001): then 005 loads.
    click(4);
    CHECK(browser->asking());
    browser->answerUnsaved(PresetBrowser::Unsaved::save);
    dynamic_cast<juce::Button *>(find("presetConfirm"))->onClick();
    settled();
    auto state = p.readEditorState();
    CHECK(state.bank->slots[0] && state.activePresetSlot == 4 && !browser->asking());
    CHECK_NEAR(slotValue(PresetBank(directory.bank()).readSlot(0, state.bank->slots[0]->token).value->preset), normalized(5), 1e-6);
    // As loaded: no question.
    click(9);
    CHECK(!browser->asking());
    settled();
    CHECK(p.readEditorState().activePresetSlot == 9);
    // Changed and changed back: no question either.
    setGain(p, 6);
    setGain(p, 4);
    click(4);
    CHECK(!browser->asking());
    settled();
    CHECK(p.readEditorState().activePresetSlot == 4);
    // Changed: a double click asks once; Esc cancels the question only.
    setGain(p, 7);
    click(9);
    click(9);
    click(9, true);
    CHECK(browser->asking() && browser->isVisible());
    auto *prompt = find("presetUnsaved");
    CHECK(prompt && prompt->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    CHECK(!browser->asking() && browser->isVisible() && !editor->dialogOpen());
    settled();
    CHECK(p.readEditorState().activePresetSlot == 4);
    CHECK_NEAR(p.readEditorState().requestedGain, 7, 1e-5);
    // Don't Save: loads at once (a double click: closes too).
    click(9);
    click(9, true);
    browser->answerUnsaved(PresetBrowser::Unsaved::discard);
    settled();
    CHECK(p.readEditorState().activePresetSlot == 9 && !browser->isVisible());
    CHECK_NEAR(p.readEditorState().requestedGain, 4, 1e-5);
    CHECK_NEAR(slotValue(PresetBank(directory.bank()).readSlot(4, p.readEditorState().bank->slots[4]->token).value->preset), normalized(2), 1e-6);
    // Save of a preset with a position: saved there, then the other one loads.
    dynamic_cast<juce::Button *>(find("presetSelector"))->onClick();
    setGain(p, 8);
    click(4);
    CHECK(browser->asking());
    browser->answerUnsaved(PresetBrowser::Unsaved::save);
    settled();
    state = p.readEditorState();
    CHECK(state.activePresetSlot == 4);
    CHECK_NEAR(slotValue(PresetBank(directory.bank()).readSlot(9, state.bank->slots[9]->token).value->preset), normalized(8), 1e-6);
    // The question open when the browser closes: nothing loads.
    setGain(p, 9);
    click(9);
    CHECK(browser->asking());
    browser->setVisible(false);
    settled();
    CHECK(!editor->dialogOpen() && p.readEditorState().activePresetSlot == 4);
    // A click while another load still applies: not asked (that load is refused as busy, if at all).
    setGain(p, 2); // As 005 was stored: no change.
    dynamic_cast<juce::Button *>(find("presetSelector"))->onClick();
    click(9);
    CHECK(!browser->asking());
    click(4);
    CHECK(!browser->asking());
    settled();
    editor.reset();
}

// What counts as unsaved (12-09): a load that fails leaves the edited sound edited; a sound still
// applying cannot be told (and a click on another preset then is not asked about).
BESSEL_TEST(editor_presets_unsaved_changes_survive_a_failed_load, "editor_presets") {
    PresetDirectory directory;
    const auto good = store(directory.bank(), 0, nativeRig(), "Good");
    auto cab = halfCab(directory);
    std::ifstream file(cab, std::ios::binary);
    std::string bytes{std::istreambuf_iterator<char>(file), {}};
    file.close();
    auto bad = nativeRig();
    bad.graph.nodes.push_back({"cab", "cab.ir", 2});
    bad.graph.connections = {{"in", "out", "g", "in"}, {"g", "out", "cab", "in"}, {"cab", "out", "out", "in"}};
    bad.assets = {{"cab", cab, sha256(bytes)}};
    const auto missing = store(directory.bank(), 1, bad, "Now missing");
    BesselProcessor p;
    p.prepareToPlay(48000, 128);
    chooseBank(p, directory.bank());
    juce::AudioBuffer<float> audio(2, 128);
    CHECK(p.requestEditorLoadPreset(0, good));
    CHECK(!p.editorSoundEdited()); // Loading: cannot be told yet.
    waitEditor(p);
    settle(p, audio);
    CHECK(p.readEditorState().activePresetSlot == 0 && p.editorSoundEdited() == false);
    setGain(p, 5);
    settle(p, audio);
    CHECK(p.editorSoundEdited() == true);
    CHECK(std::filesystem::remove(cab));
    CHECK(p.requestEditorLoadPreset(1, missing));
    waitEditor(p);
    CHECK(!p.lastError().empty());
    settle(p, audio);
    CHECK(p.readEditorState().activePresetSlot == 0 && p.editorSoundEdited() == true);
}

// Two windows: a tag ticked in one does not undo a tag the other set meanwhile (only the bits
// asked are written); a rename while this window's load still waits for audio binds the window
// to the renamed version once audio comes.
BESSEL_TEST(editor_presets_tags_and_rename_with_another_window_or_a_pending_load, "editor_presets") {
    PresetDirectory directory;
    const auto four = store(directory.bank(), 4, nativeRig(2, "four"), "Four");
    CHECK(storePresetTags(directory.bank(), 4, tagMaskOf({"Metal"}), nullptr, tagMaskOf({"Metal"})));
    CHECK(storePresetTags(directory.bank(), 4, tagMaskOf({"Clean"}), nullptr, tagMaskOf({"Clean"})));
    CHECK(readPresetTags(directory.bank())->slots[4] == tagMaskOf({"Metal", "Clean"}));
    CHECK(storePresetTags(directory.bank(), 4, 0, nullptr, tagMaskOf({"Metal"})));
    CHECK(readPresetTags(directory.bank())->slots[4] == tagMaskOf({"Clean"}));

    BesselProcessor p;
    p.prepareToPlay(48000, 128);
    juce::AudioBuffer<float> audio(2, 128);
    chooseBank(p, directory.bank());
    CHECK(p.requestEditorLoadPreset(4, four));
    waitEditor(p); // Loaded, not yet bound: no audio has run.
    CHECK(!p.readEditorState().activePresetSlot);
    CHECK(p.requestEditorStorePreset(4, "Renamed", four, std::nullopt, std::nullopt));
    waitEditor(p);
    settle(p, audio);
    const auto state = p.readEditorState();
    CHECK(state.activePresetSlot == 4 && state.activePresetName == "Renamed" &&
          state.activePresetToken == state.bank->slots[4]->token);
}

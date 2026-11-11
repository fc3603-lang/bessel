#include "BesselProcessor.hpp"
#include "support/test_modules.hpp"
#include "wav.hpp"
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <thread>
#include <unistd.h>

using namespace bessel::desktop;
using namespace bessel::test;
namespace {
constexpr unsigned prefix = 128, frames = 2049, channels = 2;
void reference(const juce::StringArray &arguments) {
    juce::ChildProcess child;
    CHECK(child.start(arguments));
    const auto output = child.readAllProcessOutput();
    CHECK(child.waitForProcessToFinish(30000));
    if (child.getExitCode() != 0) std::cerr << output;
    CHECK(child.getExitCode() == 0);
}
offline::Wav actualAssetReference() {
    // The adapter deliberately pre-rolls 128 silent frames before host input.
    // Include that exact documented prefix in the independent reference.
    offline::Wav input{48000, channels, std::vector<float>((prefix + frames) * channels)};
    for (unsigned n = 0; n < 257; ++n) {
        const auto sample = static_cast<float>(.02 * std::sin(n * .13));
        input.samples[(prefix + n) * channels] = sample * 2;
    }
    juce::TemporaryFile inputFile(".wav"), ampFile(".wav"), expectedFile(".wav");
    const auto name = [](const juce::TemporaryFile &file) { return file.getFile().getFullPathName(); };
    offline::writeWav(name(inputFile).toStdString(), input);
    reference({BESSEL_EDITOR_NAM_REFERENCE, BESSEL_USER_NAM_FIXTURE_PATH,
               name(inputFile), name(ampFile), "128"});
    reference({BESSEL_EDITOR_CAB_REFERENCE, name(ampFile), BESSEL_USER_IR_FIXTURE_PATH,
               name(expectedFile)});
    const auto expected = offline::readWav(name(expectedFile).toStdString());
    CHECK(expected.frames() == prefix + frames);
    return expected;
}
void compareActualAssetAudio(BesselProcessor &processor, const offline::Wav &expected,
                             const char *operation) {
    float error = 0, peak = 0;
    for (unsigned at = 0; at < frames;) {
        const auto count = std::min(128u, frames - at);
        juce::AudioBuffer<float> audio(channels, static_cast<int>(count));
        audio.clear();
        for (unsigned n = 0; n < count && at + n < 257; ++n)
            audio.setSample(0, static_cast<int>(n), static_cast<float>(.02 * std::sin((at + n) * .13)));
        juce::MidiBuffer midi;
        processor.processBlock(audio, midi);
        for (unsigned c = 0; c < channels; ++c)
            for (unsigned n = 0; n < count; ++n) {
                const auto actual = audio.getSample(static_cast<int>(c), static_cast<int>(n));
                CHECK(std::isfinite(actual));
                error = std::max(error, std::abs(actual - expected.samples[(prefix + at + n) * channels + c]));
                peak = std::max(peak, std::abs(actual));
            }
        at += count;
    }
    CHECK(peak > .001f);
    CHECK(error <= 1e-5f);
    std::cout << operation << " vs pristine NAM/direct Cab: frames=" << frames
              << ", channels=2, gain=2, preRoll=128, maxAbsError=" << error << ", threshold=1e-5\n";
}
void waitEditor(BesselProcessor &processor) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(25);
    while ((processor.readEditorState().assetLoading || processor.readEditorState().editorBusy) &&
           std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    const auto state = processor.readEditorState();
    CHECK(!state.assetLoading && !state.editorBusy);
    CHECK(processor.lastError().empty());
}
struct TemporaryBank {
    std::filesystem::path root;
    TemporaryBank() {
        auto pattern = (std::filesystem::temp_directory_path() / "bessel-bank-audio-XXXXXX").string();
        std::vector<char> bytes(pattern.begin(), pattern.end()); bytes.push_back(0);
        CHECK(::mkdtemp(bytes.data()));
        root = bytes.data();
    }
    ~TemporaryBank() { std::error_code ignored; std::filesystem::remove_all(root, ignored); }
};
}
BESSEL_TEST(editor_selected_actual_assets_match_independent_audio_reference, "editor_assets") {
    const auto expected = actualAssetReference();
    BesselProcessor processor;
    processor.getParameters()[0]->setValue(.5625f); // Existing host slot: 2 x gain.
    CHECK(processor.requestEditorAssets(BESSEL_USER_NAM_FIXTURE_PATH, BESSEL_USER_IR_FIXTURE_PATH));
    waitEditor(processor);
    processor.prepareToPlay(48000, 128);
    CHECK(processor.lastError().empty());
    compareActualAssetAudio(processor, expected, "Actual editor-selected assets");
}

// Exercise the public bank path with actual assets, independently of the
// selector-only reference above. The first real input block is checked too:
// the offline prepared restore must settle its new plan on 128 silent frames,
// rather than discard input to satisfy the protected live-restore gate.
BESSEL_TEST(editor_bank_actual_assets_restore_gain_and_audio_in_new_processor, "editor_presets") {
    const auto expected = actualAssetReference();
    TemporaryBank directory;
    const auto root = directory.root / "library";
    BesselProcessor source;
    source.getParameters()[0]->setValue(.5625f);
    CHECK(source.requestEditorAssets(BESSEL_USER_NAM_FIXTURE_PATH, BESSEL_USER_IR_FIXTURE_PATH));
    waitEditor(source);
    auto captured = source.snapshotEditorPresetForSave(); CHECK(captured);
    auto capturedBytes = bessel::encodePreset(*captured.value); CHECK(capturedBytes);
    CHECK(source.requestEditorBank(root.string())); waitEditor(source);
    CHECK(source.requestEditorSavePreset(40, "Actual full amp and cab", {}, false)); waitEditor(source);
    auto saved = bessel::PresetBank(root).readSlot(40); CHECK(saved);
    CHECK(saved.value->name == "Actual full amp and cab");
    auto savedBytes = bessel::encodePreset(saved.value->preset); CHECK(savedBytes);
    CHECK(*savedBytes.value == *capturedBytes.value);
    CHECK(saved.value->preset.assets.size() == 2);
    const auto token = saved.value->token;

    for (const bool prepared : {false, true}) {
        BesselProcessor restored;
        restored.getParameters()[0]->setValue(.59375f); // Existing sound is 3 x.
        if (prepared) {
            restored.setNonRealtime(true);
            restored.prepareToPlay(48000, 128);
            CHECK(restored.lastError().empty());
            juce::AudioBuffer<float> previous(2, 128);
            juce::MidiBuffer midi;
            for (int block = 0; block < 2; ++block) {
                for (int c = 0; c < previous.getNumChannels(); ++c)
                    std::fill_n(previous.getWritePointer(c), previous.getNumSamples(), .25f);
                restored.processBlock(previous, midi);
            }
            CHECK_NEAR(previous.getSample(0, 127), .75f, 1e-6);
        }
        CHECK(restored.requestEditorBank(root.string())); waitEditor(restored);
        CHECK_NEAR(restored.readEditorState().requestedGain, 3, 1e-6);
        CHECK(!restored.readEditorState().activePresetSlot);
        CHECK(restored.requestEditorLoadPreset(40, token)); waitEditor(restored);
        if (prepared) {
            CHECK(restored.readEditorState().pending);
            CHECK(!restored.readEditorState().activePresetSlot);
        } else {
            CHECK(!restored.readEditorState().prepared);
            CHECK(restored.readEditorState().activePresetSlot == 40);
            restored.prepareToPlay(48000, 128);
        }
        CHECK(restored.lastError().empty());
        compareActualAssetAudio(restored, expected,
            prepared ? "Actual bank prepared offline recall" : "Actual bank OFF recall then prepare");
        const auto state = restored.readEditorState();
        CHECK(!state.pending && state.prepared);
        CHECK(state.activePresetSlot == 40 && state.activePresetToken == token);
        CHECK(state.ampPath == BESSEL_USER_NAM_FIXTURE_PATH);
        CHECK(state.cabPath == BESSEL_USER_IR_FIXTURE_PATH);
        CHECK_NEAR(state.requestedGain, 2, 1e-6);
        CHECK(state.appliedGain); CHECK_NEAR(*state.appliedGain, 2, 1e-6);
    }
}

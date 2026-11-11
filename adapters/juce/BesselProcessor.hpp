#pragma once
#include "bessel/application/rig_service.hpp"
#include "bessel/application/preset_bank.hpp"
#include "bessel/application/serial_asset_order.hpp"
#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>

namespace bessel::desktop {
struct MeterFrame {
    float inputPeak{}, inputRms{}, outputPeak{}, outputRms{};
    std::uint64_t sequence{};
};
// Processor-issued opaque capture; callers can retain/pass the immutable handle
// but cannot construct, copy or edit its payload or provenance.
class EditorPresetSaveSnapshot;
using EditorPresetSaveSnapshotPtr = std::shared_ptr<const EditorPresetSaveSnapshot>;
struct NativeEditToken {
    std::uint64_t owner{}, epoch{}, editEpoch{}, generation{}, requestId{};
    bool operator==(const NativeEditToken &) const = default;
};
struct EditorState {
    SerialAssetOrder assetOrder{SerialAssetOrder::ampThenCab};
    std::optional<NativeEditToken> swapToken;
    bool prepared{}, supportedGain{}, pending{};
    bool assetEditingAvailable{}, assetLoading{}, namAvailable{}, editorBusy{};
    float requestedGain{1};
    std::optional<float> appliedGain;
    std::string rigName, error;
    std::string ampPath, cabPath, requestedAmpPath, requestedCabPath;
    std::string bankRoot, activePresetName, presetStatus;
    std::shared_ptr<const PresetBankSnapshot> bank;
    std::optional<std::uint32_t> activePresetSlot;
    PresetSlotToken activePresetToken;
};
// prepare/release/destruction require externally stopped and joined callbacks.
// Non-RT application/state calls are serialized internally; process has one consumer.
class BesselProcessor final : public juce::AudioProcessor {
  public:
    BesselProcessor();
    ~BesselProcessor() override;
    const juce::String getName() const override;
    void prepareToPlay(double, int) override;
    void releaseResources() override;
    void processBlock(juce::AudioBuffer<float> &, juce::MidiBuffer &) override;
    bool isBusesLayoutSupported(const BusesLayout &) const override;
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor *createEditor() override;
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String &) override {}
    void getStateInformation(juce::MemoryBlock &) override;
    void setStateInformation(const void *, int) override;
    std::optional<DawState> readAppliedState() const;
    std::string lastError() const;
    MeterFrame readMeters() const noexcept; // Bounded lock-free read; sequence 0 = unavailable.
    EditorState readEditorState() const; // Non-RT only; never called by processBlock.
    // Non-RT: empty paths remove modules. Accepted means background work only;
    // readEditorState distinguishes loading, queued, configured and applied.
    bool requestEditorAssets(std::string ampPath, std::string cabPath);
    bool requestEditorSwapAssets(NativeEditToken expected);
    bool requestEditorBank(std::string root);
    bool requestEditorSavePreset(std::uint32_t slot, std::string name, PresetSlotToken expected,
                                 bool replaceOccupied);
    bool requestEditorLoadPreset(std::uint32_t slot, PresetSlotToken expected);
    CodecResult<RigPreset> snapshotEditorPresetForSave() const;
    CodecResult<EditorPresetSaveSnapshotPtr> captureEditorPresetSaveSnapshot() const;
    bool requestEditorSavePresetSnapshot(EditorPresetSaveSnapshotPtr snapshot, std::uint32_t slot,
                                         std::string name, PresetSlotToken expected,
                                         bool replaceOccupied);
    BeginResult loadPreset(RigPreset, RigLoadMode = RigLoadMode::replaceRig,
                           bool adoptPresetHostBindings = false);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace bessel::desktop

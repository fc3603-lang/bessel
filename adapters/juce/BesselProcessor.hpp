#pragma once
#include "bessel/application/rig_service.hpp"
#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>

namespace bessel::desktop {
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
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor *createEditor() override { return nullptr; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String &) override {}
    void getStateInformation(juce::MemoryBlock &) override;
    void setStateInformation(const void *, int) override;
    std::optional<DawState> readAppliedState() const;
    std::string lastError() const;
    BeginResult loadPreset(RigPreset, RigLoadMode = RigLoadMode::replaceRig,
                           bool adoptPresetHostBindings = false);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace bessel::desktop

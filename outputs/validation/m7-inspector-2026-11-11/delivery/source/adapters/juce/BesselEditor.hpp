#pragma once
#include "BesselProcessor.hpp"
#include "PresetSaveForm.hpp"
#include <functional>

namespace bessel::desktop {
class BesselEditor final : public juce::AudioProcessorEditor, private juce::Timer {
  public:
    explicit BesselEditor(BesselProcessor &);
    ~BesselEditor() override;
    void refreshFromProcessor();
    void setGlobalSetupCallback(std::function<void()> callback);
    void paint(juce::Graphics &) override;
    void resized() override;

  private:
    enum class Module { gain, amp, cab };
    class ModuleButton final : public juce::Button {
      public:
        explicit ModuleButton(const juce::String &title);
        bool hitTest(int x, int y) override;
      private:
        void paintButton(juce::Graphics &, bool over, bool down) override;
        bool keyPressed(const juce::KeyPress &) override;
    };
    void timerCallback() override { refreshFromProcessor(); }
    void selectModule(Module);
    void sendGain();
    void chooseAsset(bool amp);
    void requestAssets(std::string amp, std::string cab);
    void chooseLibrary();
    void showPresets();
    void savePreset();
    void showSaveAs(std::optional<std::uint32_t> slot = {});
    BesselProcessor &processor_;
    juce::LookAndFeel_V4 look_;
    juce::Slider gain_;
    ModuleButton moduleGain_{"GAIN"}, moduleAmp_{"AMP"}, moduleCab_{"CAB"};
    Module selectedModule_{Module::gain};
    juce::TextButton setup_{"Global Setup"}, tap_{"Tap"}, tuner_{"Tuner"}, midi_{"MIDI"},
        save_{"Save"}, saveAs_{"Save As"}, library_{"Library..."}, preset_{"Choose library..."};
    juce::TextButton selectAmp_{"Choose NAM..."}, selectCab_{"Choose IR..."},
        removeAmp_{"Remove"}, removeCab_{"Remove"};
    juce::Label stateLabel_, meterIn_, meterOut_, setupNote_, ampFile_, cabFile_, assetState_, presetState_, inspectorTitle_;
    std::unique_ptr<juce::FileChooser> chooser_;
    std::unique_ptr<juce::AlertWindow> presetDialog_;
    std::unique_ptr<PresetSaveForm> saveForm_;
    juce::String assetNote_;
    juce::String presetNote_;
    std::function<void()> setupCallback_;
    EditorState state_;
    MeterFrame meters_;
    std::uint64_t lastSequence_{};
    double lastCallbackMs_{};
    bool callbackFresh_{}, observedCallback_{}, gesture_{}, chooserActive_{}, closing_{}, presetDialogOpen_{};
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BesselEditor)
};
}

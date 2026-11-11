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
    void paintOverChildren(juce::Graphics &) override;
    void resized() override;
    // Sends a graph edit for the rig currently shown. False when it was not
    // accepted; accepted work is confirmed only by a later processor readback.
    bool requestGraphEdit(EditorGraphEdit edit);

  private:
    // One button per module of the shown rig, identified by instance ID.
    class ModuleButton final : public juce::Button {
      public:
        ModuleButton(BesselEditor &, std::string instanceId);
        bool hitTest(int x, int y) override;
        const std::string instanceId;
      private:
        void paintButton(juce::Graphics &, bool over, bool down) override;
        bool keyPressed(const juce::KeyPress &) override;
        void mouseDown(const juce::MouseEvent &) override;
        void mouseDrag(const juce::MouseEvent &) override;
        void mouseUp(const juce::MouseEvent &) override;
        BesselEditor &owner_;
    };
    void timerCallback() override { refreshFromProcessor(); }
    void selectModule(const std::string &instanceId);
    ModuleButton &moduleButton(const std::string &instanceId);
    const EditorNode *shownNode(std::string_view instanceId) const;
    void syncModuleButtons();
    void removeModule(bool amp);
    void swapSelected(int direction);
    bool sendGraphEdit(EditorGraphEdit edit, std::optional<NativeEditToken> token);
    // Grid geometry in the 1000 x 760 design space.
    static juce::Point<float> cellCentre(std::int32_t slot);
    std::int32_t cellAt(juce::Point<int> position) const;
    ModuleButton *moduleAt(juce::Point<int> position, const ModuleButton *except);
    void beginDrag(ModuleButton &);
    void dragTo(ModuleButton &, juce::Point<int> position);
    void endDrag(ModuleButton &, juce::Point<int> position);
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
    std::vector<std::unique_ptr<ModuleButton>> modules_;
    std::string selected_{"g"};
    // The edit token is captured when a drag starts, so a drop can never edit
    // a rig that changed underneath the pointer.
    std::string dragId_;
    std::optional<NativeEditToken> dragToken_;
    juce::Point<int> dragAt_;
    bool dragging_{};
    juce::TextButton swapPrev_{"< Move"}, swapNext_{"Move >"};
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

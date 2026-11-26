#pragma once

#include "BesselProcessor.hpp"
#include "GlobalSetup.hpp"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>

namespace bessel::desktop {
// Global Setup inside the editor (a plug-in's host need not pass keys to a window of its own):
// the tuner's A4 and Mute / Thru, the window size and the small tuner, and Restore defaults.
// Audio devices belong to the host in a plug-in (the Standalone has its own device page).
class GlobalPanel final : public juce::Component {
  public:
    // applyDisplay: the editor takes the display settings now.
    GlobalPanel(BesselProcessor &, std::function<void(const GlobalSettings &)> applyDisplay);
    ~GlobalPanel() override; // Closes the accent picker if it is open.
    void visibilityChanged() override;
    void sync(); // From Global Setup and the processor.
    void sync(const GlobalSettings &); // Shows these settings (an appearance being previewed).
    void paint(juce::Graphics &) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent &) override {}
    juce::Rectangle<int> panel() const;

  private:
    void store(const std::function<void(GlobalSettings &)> &change);
    BesselProcessor &processor_;
    std::function<void(const GlobalSettings &)> applyDisplay_;
    juce::Label devices_, tunerTitle_, displayTitle_, maintenance_;
    juce::ComboBox reference_, scale_;
    // Appearance: Night, Day, Follow system or Custom; Custom's base, accent and background tint.
    void storeAppearance(const std::function<void(GlobalSettings &)> &change, bool write = true);
    juce::ComboBox appearance_, base_, tint_;
    std::array<juce::TextButton, 8> accents_;
    juce::TextButton moreAccent_{"More..."};
    juce::Slider tintStrength_;
    juce::Label customNote_;
    juce::Component::SafePointer<juce::CallOutBox> picker_; // The accent picker while open.
    juce::ToggleButton mutes_{"Silence the output while the tuner is shown (else Thru)"},
        smallTuner_{"Small tuner reading in the top bar"};
    juce::TextButton defaults_{"Restore defaults"}, close_{"Close"};
};
} // namespace bessel::desktop

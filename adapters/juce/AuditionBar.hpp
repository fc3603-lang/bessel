#pragma once

#include "BesselProcessor.hpp"
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace bessel::desktop {
// DI Audition (Phase 6): a compact strip over the bottom of the grid, opened from Tools. Load a
// DI, play it in a loop in place of the live input, capture the sounding rig as A or B, switch
// between them, match B's level to A's with a trim at the end of the chain, then Adopt (the trim
// goes into OUT 1's level and the sounding rig stays) or Reset (the rig from before comes back).
// Closing it is Reset. All of it lives in the processor and none of it is saved.
class AuditionBar final : public juce::Component, private juce::Timer {
  public:
    explicit AuditionBar(BesselProcessor &);
    ~AuditionBar() override;
    void open();
    void close(); // Reset, then hidden.
    void loadFile(const juce::File &); // What the file chooser does (tests call it directly).
    enum class Action { play, captureA, captureB, toggle, match, reset, adopt };
    void press(Action); // What each button does.
    void refresh();     // From the processor (the timer does this while shown).
    juce::String noteText() const { return note_.getText(); }
    juce::String levelText() const { return level_.getText(); }
    void paint(juce::Graphics &) override;
    void resized() override;

  private:
    void timerCallback() override { refresh(); }
    void say(const std::string &refusal);
    BesselProcessor &processor_;
    std::unique_ptr<juce::FileChooser> chooser_;
    juce::TextButton load_{"Load DI..."}, play_{"Play"}, captureA_{"Capture A"}, captureB_{"Capture B"},
        toggle_{"A/B"}, reset_{"Reset"}, adopt_{"Adopt"}, close_{"x"};
    juce::ToggleButton match_{"Match"};
    juce::Slider loop_{juce::Slider::TwoValueHorizontal, juce::Slider::NoTextBox};
    juce::Label info_, level_, note_;
    std::uint64_t shownHash_{};
    bool updating_{};
};
} // namespace bessel::desktop

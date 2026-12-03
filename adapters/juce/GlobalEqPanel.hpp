#pragma once

#include "EqCurveView.hpp"
#include "GlobalSetup.hpp"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>

namespace bessel::desktop {
// Global EQ (Phase 5): this machine's five-band EQ on each output pair, kept in Global Setup and
// never in a preset or a project. Two of these live in the editor: the panel over the whole
// window (Tools > Global EQ..., with OUT1-OUT4 tabs and Close) and the card inside an OUT
// marker's inspector (its own pair). Each edits one pair: an edit goes to onLive at once (the
// Standalone's audio), and to the file when no gesture is open (a drag is written once, when it
// ends). Only the pair edited is written; the rest of the file stays as it was read just then.
// In a plug-in it is shown and edited but plays nowhere (a project must sound the same on every
// machine); its note says so.
class GlobalEqPanel final : public juce::Component, private juce::Timer {
  public:
    enum class Mode { overlay, card };
    GlobalEqPanel(Mode, bool standalone);
    ~GlobalEqPanel() override;
    // One pair's settings changed (an edit here): to be played at once. Only that pair: the rest
    // are not this panel's to send.
    std::function<void(std::size_t pair, const OutputEq &)> onLive;
    bool editing() const noexcept { return gestures_ > 0; } // A drag is open (the file is not yet written).
    void setSampleRate(double); // The rate the output plays at: the curve and spectrum are drawn for it.
    std::function<bool(std::size_t pair, std::vector<float> &left, std::vector<float> &right)> spectrum;
    void showOutput(std::size_t pair); // The pair shown and edited.
    std::size_t output() const noexcept { return pair_; }
    void sync(); // From Global Setup.
    const OutputEq &shown() const { return eq_[pair_]; }
    EqCurveView &curve() noexcept { return curve_; }
    void cancelDrag(); // Ends a curve or knob drag in progress (and writes what it changed).
    juce::Rectangle<int> panel() const; // The overlay's own area (the card: all of it).
    void paint(juce::Graphics &) override;
    void resized() override;
    void visibilityChanged() override;
    void mouseDown(const juce::MouseEvent &) override {} // Nothing behind takes the click.

  private:
    void timerCallback() override;
    void edit(int band, const std::string &id, float value);
    void store();
    void refreshControls();
    const Mode mode_;
    const bool standalone_;
    std::array<OutputEq, devicePairs> eq_{};
    std::size_t pair_{};
    int gestures_{};  // Open gestures (curve and knobs): the file waits for the last to end.
    bool unsaved_{};
    bool updating_{}; // Controls being set from the settings: their callbacks send nothing.
    juce::Time seen_; // The file's time when last read or written here.
    juce::String noteText_;
    juce::Label title_, note_;
    std::array<juce::TextButton, devicePairs> outputs_;
    juce::ToggleButton on_{"EQ on"};
    juce::TextButton reset_{"Reset"}, close_{"Close"};
    EqCurveView curve_;
    static constexpr std::size_t controlCount = 6; // Freq, Gain, Q, Type, Slope, On of the selected band.
    std::array<juce::Slider, controlCount> controls_;
    std::array<juce::Label, controlCount> captions_;
};
} // namespace bessel::desktop

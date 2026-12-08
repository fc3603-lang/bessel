#pragma once

#include "BesselProcessor.hpp"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <optional>

namespace bessel::desktop {
// The tuner in the top bar (12-08): always on, a row of LEDs either side of the note name (five
// flat, five sharp, 10 cents each; the two inner ones light in the "in tune" colour within
// inTuneCents). A click opens the full tuner. Colours come from the palette.
class InlineTuner final : public juce::Component, public juce::TooltipClient {
  public:
    static constexpr double inTuneCents = 3.0;
    static constexpr int ledsEachSide = 5;
    std::function<void()> onOpen;
    void show(const std::optional<TunerReading> &);
    // The LED lit for a reading: 0 for in tune, -1..-5 flat, 1..5 sharp (10 cents a step; none: 6).
    static int ledFor(double cents);
    void paint(juce::Graphics &) override;
    void mouseUp(const juce::MouseEvent &) override;
    juce::String getTooltip() override { return "Tuner: what the main input plays, before any processing. Click for the full tuner"; }

  private:
    std::optional<TunerReading> reading_;
};
} // namespace bessel::desktop

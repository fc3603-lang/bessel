#include "InlineTuner.hpp"
#include "Appearance.hpp"
#include <cmath>

namespace bessel::desktop {
void InlineTuner::show(const std::optional<TunerReading> &reading) {
    const auto same = [](const std::optional<TunerReading> &a, const std::optional<TunerReading> &b) {
        if (a.has_value() != b.has_value()) return false;
        return !a || (a->note == b->note && a->octave == b->octave && ledFor(a->cents) == ledFor(b->cents));
    };
    if (same(reading, reading_)) return;
    reading_ = reading;
    repaint();
}
int InlineTuner::ledFor(double cents) {
    if (!std::isfinite(cents)) return ledsEachSide + 1; // None lit.
    if (std::abs(cents) <= inTuneCents) return 0;
    const int step = juce::jlimit(1, ledsEachSide, static_cast<int>(std::ceil((std::abs(cents) - inTuneCents) / 10.0)));
    return cents < 0 ? -step : step;
}
void InlineTuner::paint(juce::Graphics &g) {
    const auto &pal = currentPalette();
    auto area = getLocalBounds().toFloat();
    g.setColour(pal.field);
    g.fillRoundedRectangle(area, 4);
    g.setColour(pal.line);
    g.drawRoundedRectangle(area.reduced(.5f), 4, 1);
    const int lit = reading_ ? ledFor(reading_->cents) : 99;
    const float noteWidth = juce::jmin(40.0f, area.getWidth() * .3f);
    const auto note = area.withSizeKeepingCentre(noteWidth, area.getHeight());
    g.setColour(!reading_ ? pal.muted : lit == 0 ? pal.ok : pal.text);
    g.setFont(juce::FontOptions(juce::jmax(10.0f, area.getHeight() * .55f), juce::Font::bold));
    g.drawText(reading_ ? juce::String(reading_->note) + juce::String(reading_->octave) : juce::String("--"), note,
               juce::Justification::centred, false);
    // LEDs: thin bars, the inner ones nearest the note.
    const float side = (area.getWidth() - noteWidth) / 2 - 4, step = side / ledsEachSide, h = area.getHeight() * .5f;
    for (int i = 1; i <= ledsEachSide; ++i)
        for (const int sign : {-1, 1}) {
            const float centre = note.getCentreX() + static_cast<float>(sign) * (noteWidth / 2 + (static_cast<float>(i) - .5f) * step);
            const auto led = juce::Rectangle<float>(juce::jmax(2.0f, step * .45f), h).withCentre({centre, area.getCentreY()});
            const bool on = lit == sign * i || (lit == 0 && i == 1);
            g.setColour(on ? (lit == 0 ? pal.ok : pal.accent) : pal.line.withAlpha(.6f));
            g.fillRoundedRectangle(led, 1.5f);
        }
}
void InlineTuner::mouseUp(const juce::MouseEvent &e) {
    if (e.mouseWasClicked() && onOpen) onOpen();
}
} // namespace bessel::desktop

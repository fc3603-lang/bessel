#include "CabStageView.hpp"
#include "Appearance.hpp"

#include <cmath>

namespace bessel::desktop {
namespace {
constexpr float markerRadius = 7, hitRadius = 12;
// A row of its own for each microphone (A above the axis line, B below), in both views.
constexpr std::array<float, 2> rowOffset{-.22f, .22f};
}

CabStageView::CabStageView() {
    setComponentID("cabStage");
    setRepaintsOnMouseActivity(false);
}

void CabStageView::cancelDrag() {
    if (dragging_.mic < 0) return;
    const auto ended = dragging_;
    dragging_ = {};
    if (onGesture) onGesture(parameterOf(ended), false);
}

void CabStageView::show(const State &s) {
    if (!s.enabled) cancelDrag();
    auto next = s;
    // The parameter under the pointer follows the pointer, not the readback.
    if (dragging_.mic >= 0) {
        auto &shown = dragging_.mic == 0 ? (dragging_.view == 0 ? next.axisA : next.distanceA)
                                         : (dragging_.view == 0 ? next.axisB : next.distanceB);
        shown = dragging_.mic == 0 ? (dragging_.view == 0 ? state_.axisA : state_.distanceA)
                                   : (dragging_.view == 0 ? state_.axisB : state_.distanceB);
    }
    if (next.axisA == state_.axisA && next.distanceA == state_.distanceA && next.axisB == state_.axisB &&
        next.distanceB == state_.distanceB && next.dual == state_.dual && next.enabled == state_.enabled)
        return;
    state_ = next;
    repaint();
}

juce::Rectangle<float> CabStageView::front() const {
    auto area = getLocalBounds().toFloat().reduced(4);
    const float side = std::min(area.getHeight(), area.getWidth() * .58f);
    return area.removeFromLeft(side).withSizeKeepingCentre(side, side);
}
juce::Rectangle<float> CabStageView::side() const {
    const auto f = front();
    auto area = getLocalBounds().toFloat().reduced(4);
    return {f.getRight() + 10, f.getY(), std::max(20.f, area.getRight() - f.getRight() - 10), f.getHeight()};
}

juce::Point<float> CabStageView::markerAt(int mic, int view) const {
    const auto axis = mic == 0 ? state_.axisA : state_.axisB, distance = mic == 0 ? state_.distanceA : state_.distanceB;
    if (view == 0) {
        const auto f = front();
        const float radius = f.getWidth() * .5f - markerRadius;
        return {f.getCentreX() + radius * axis / 100, f.getCentreY() + f.getHeight() * rowOffset[static_cast<std::size_t>(mic)]};
    }
    const auto s = side();
    const float left = s.getX() + 8, right = s.getRight() - markerRadius;
    return {left + (right - left) * distance / 100, s.getCentreY() + s.getHeight() * rowOffset[static_cast<std::size_t>(mic)]};
}

CabStageView::Marker CabStageView::markerNear(juce::Point<float> p) const {
    Marker best;
    float nearest = hitRadius;
    for (int mic = 0; mic < (state_.dual ? 2 : 1); ++mic)
        for (int view = 0; view < 2; ++view)
            if (const auto d = markerAt(mic, view).getDistanceFrom(p); d <= nearest) { nearest = d; best = {mic, view}; }
    return best;
}

std::string CabStageView::parameterOf(Marker m) {
    return std::string(m.mic == 0 ? "mic_a" : "mic_b") + (m.view == 0 ? "_axis" : "_distance");
}

float CabStageView::valueAt(Marker m, juce::Point<float> p) const {
    float v;
    if (m.view == 0) {
        const auto f = front();
        const float radius = f.getWidth() * .5f - markerRadius;
        v = (p.x - f.getCentreX()) / radius * 100;
    } else {
        const auto s = side();
        const float left = s.getX() + 8, right = s.getRight() - markerRadius;
        v = (p.x - left) / (right - left) * 100;
    }
    return std::round(juce::jlimit(0.f, 100.f, v));
}

void CabStageView::paint(juce::Graphics &g) {
    const auto &pal = currentPalette();
    g.setColour(pal.panel);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 6);
    const auto f = front(), s = side();
    // The speaker: cone, its surround, the dust cap; the Axis line from the cap to the edge.
    g.setColour(pal.field);
    g.fillEllipse(f);
    g.setColour(pal.line);
    g.drawEllipse(f.reduced(1), 1.5f);
    g.drawEllipse(f.reduced(f.getWidth() * .08f), 1);
    const auto cap = f.withSizeKeepingCentre(f.getWidth() * .28f, f.getHeight() * .28f);
    g.setColour(pal.raised);
    g.fillEllipse(cap);
    g.setColour(pal.line);
    g.drawEllipse(cap, 1);
    g.drawLine(f.getCentreX(), f.getCentreY(), f.getRight() - 2, f.getCentreY(), 1);
    // The side: the grille at the left, the distance ruler.
    g.setColour(pal.line);
    g.fillRect(s.getX(), s.getY(), 4.f, s.getHeight());
    g.drawLine(s.getX() + 8, s.getCentreY(), s.getRight() - 2, s.getCentreY(), 1);
    g.setColour(pal.muted);
    g.setFont(juce::FontOptions(10.f));
    g.drawText("Cap", juce::Rectangle<float>(f.getX(), f.getBottom() - 12, f.getWidth() * .5f, 12), juce::Justification::centredLeft);
    g.drawText("Edge", juce::Rectangle<float>(f.getCentreX(), f.getBottom() - 12, f.getWidth() * .5f, 12), juce::Justification::centredRight);
    g.drawText("Grille", juce::Rectangle<float>(s.getX() + 6, s.getBottom() - 12, s.getWidth() * .5f, 12), juce::Justification::centredLeft);
    g.drawText("24 in", juce::Rectangle<float>(s.getCentreX(), s.getBottom() - 12, s.getWidth() * .5f, 12), juce::Justification::centredRight);
    g.drawText("Axis", juce::Rectangle<float>(f.getX(), f.getY(), f.getWidth(), 12), juce::Justification::centredTop);
    g.drawText("Distance", juce::Rectangle<float>(s.getX(), s.getY(), s.getWidth(), 12), juce::Justification::centredTop);
    // The markers: A filled in the accent, B outlined.
    for (int mic = 0; mic < (state_.dual ? 2 : 1); ++mic)
        for (int view = 0; view < 2; ++view) {
            const auto at = markerAt(mic, view);
            const auto dot = juce::Rectangle<float>(markerRadius * 2, markerRadius * 2).withCentre(at);
            const auto colour = state_.enabled ? pal.accent : pal.muted;
            if (mic == 0) {
                g.setColour(colour);
                g.fillEllipse(dot);
                g.setColour(pal.onAccent);
            } else {
                g.setColour(pal.background);
                g.fillEllipse(dot);
                g.setColour(colour);
                g.drawEllipse(dot.reduced(1), 2);
            }
            g.setFont(juce::FontOptions(10.f, juce::Font::bold));
            g.drawText(mic == 0 ? "A" : "B", dot, juce::Justification::centred);
        }
}

void CabStageView::mouseDown(const juce::MouseEvent &e) {
    if (!state_.enabled) return;
    dragging_ = markerNear(e.position);
    if (dragging_.mic < 0) return;
    if (onGesture) onGesture(parameterOf(dragging_), true);
}
void CabStageView::mouseDrag(const juce::MouseEvent &e) {
    if (dragging_.mic < 0 || !state_.enabled) return;
    const auto value = valueAt(dragging_, e.position);
    auto &shown = dragging_.mic == 0 ? (dragging_.view == 0 ? state_.axisA : state_.distanceA)
                                     : (dragging_.view == 0 ? state_.axisB : state_.distanceB);
    if (value == shown) return;
    shown = value;
    repaint();
    if (onChange) onChange(parameterOf(dragging_), value);
}
void CabStageView::mouseUp(const juce::MouseEvent &) { cancelDrag(); }
} // namespace bessel::desktop

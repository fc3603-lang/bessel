#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>
#include <string>

namespace bessel::desktop {
// A catalogue cab's microphone placement (Phase 4), in its knob card: the speaker seen from the
// front (cone and dust cap; a microphone's marker left-right is its Axis, from the cap at 0 % to
// the cone's edge at 100 %) and from the side (the grille at the left; a marker's distance from it
// is its Distance). A drag on a marker in one view moves that one parameter, A or B (B shows
// only in Dual). It only asks: onChange sends a request, between onGesture(begin) and
// onGesture(end) as a knob does; the markers follow show(), the values the editor reads back
// (so knobs, Scenes, undo and the host move them too). Flat, in the palette in use.
class CabStageView final : public juce::Component {
  public:
    struct State {
        float axisA{}, distanceA{}, axisB{}, distanceB{}; // 0..100 (%).
        bool dual{}, enabled{};
    };
    // A marker: microphone (0 A, 1 B) and view (0 front: Axis, 1 side: Distance).
    struct Marker { int mic{-1}, view{}; };
    std::function<void(const std::string &id, float value)> onChange;
    std::function<void(const std::string &id, bool begin)> onGesture;

    CabStageView();
    void show(const State &); // Disabled, it ends a drag in progress.
    void cancelDrag(); // Ends a drag in progress (its gesture ends) without another change.
    const State &state() const { return state_; }
    // Where a marker is drawn (component coordinates), and which one is at a point.
    juce::Point<float> markerAt(int mic, int view) const;
    Marker markerNear(juce::Point<float>) const;
    static std::string parameterOf(Marker);
    void paint(juce::Graphics &) override;
    void mouseDown(const juce::MouseEvent &) override;
    void mouseDrag(const juce::MouseEvent &) override;
    void mouseUp(const juce::MouseEvent &) override;

  private:
    juce::Rectangle<float> front() const; // The speaker's square.
    juce::Rectangle<float> side() const;  // The distance strip.
    float valueAt(Marker, juce::Point<float>) const;
    State state_;
    Marker dragging_;
};
} // namespace bessel::desktop

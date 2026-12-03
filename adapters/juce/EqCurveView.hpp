#pragma once

#include "bessel/modules/effects.hpp"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>
#include <string>
#include <vector>

namespace bessel::desktop {
// A five-band EQ drawn and edited as a curve (Phase 5): a Parametric EQ module's card and Global
// EQ both use it. Frequency on a log axis (20 Hz-20 kHz), gain -18..+18 dB; each band's own
// response dashed, all five together solid, from peqBandResponseDb (the module's own filters).
// Behind them, softly, the spectrum of what passes (spectrum: read about 15 times a second on
// the message thread, only while the view and its parents are visible; never on the audio thread).
//
// It only asks: an edit is onEdit(band, id, value) with id one of the Parametric EQ's band
// parameter names ("on", "type", "slope", "freq", "q", "gain"), bracketed by onGesture(begin)
// and onGesture(end) as a knob's drag is; the curve follows show() (the values read back), except
// for what the pointer is moving.
//  - Drag a band's dot: left-right its frequency, up-down its gain (a shelf's or a peak's).
//  - Option-drag up-down, or the wheel: the selected band's Q (a peak's).
//  - Double-click where no dot is: the nearest band that is off comes on there (or, all on, the
//    nearest band moves there).
//  - Right-click a dot: one flat menu (type, slope, on, reset).
class EqCurveView final : public juce::Component, private juce::Timer {
  public:
    struct Band {
        bool on{true};
        int type{}, slope{};
        float freq{1000}, gain{}, q{1};
        friend bool operator==(const Band &, const Band &) = default;
    };
    using Bands = std::array<Band, peqBands>;
    std::function<void(int band, const std::string &id, float value)> onEdit;
    std::function<void(int band, const std::string &id, bool begin)> onGesture;
    std::function<void(int band)> onSelect;
    // Fills one block of left and right samples (a power of two long); false when there is none.
    std::function<bool(std::vector<float> &left, std::vector<float> &right)> spectrum;
    std::function<Band(int band)> bandDefault; // What Reset sets.
    float gainLimit{18}; // A dot's gain is limited to +-this (Global EQ: 12).
    double sampleRate{48000};

    EqCurveView();
    ~EqCurveView() override; // Ends no gesture: its owner calls cancelDrag first.
    void show(const Bands &, bool enabled);
    const Bands &bands() const noexcept { return bands_; }
    void select(int band);
    int selected() const noexcept { return selected_; }
    bool enabled() const noexcept { return enabled_; }
    // Ends a drag in progress (its gestures end) without another change.
    void cancelDrag();
    bool dragging() const noexcept { return drag_.band >= 0; }
    bool spectrumRunning() const { return isTimerRunning() && shown(); } // Being read (not only ticking).

    // Geometry, in component coordinates: the plot, a frequency's x and back, a gain's y and back,
    // a band's dot, and the dot at a point (-1: none).
    juce::Rectangle<float> plot() const;
    float xOf(double hz) const;
    double hzAt(float x) const;
    float yOf(double db) const;
    double dbAt(float y) const;
    juce::Point<float> dotAt(int band) const;
    int dotNear(juce::Point<float>) const;

    // The right-click menu of a band, flat (Logic does not report a choice in a nested menu):
    // ids 1-5 the type, 11-12 the slope, 21 on / off, 31 reset. runMenu does what an id says.
    juce::PopupMenu menuFor(int band) const;
    void runMenu(int band, int id);
    int menuBand() const noexcept { return menuBand_; } // The band the last right-click opened.

    void paint(juce::Graphics &) override;
    void mouseDown(const juce::MouseEvent &) override;
    void mouseDrag(const juce::MouseEvent &) override;
    void mouseUp(const juce::MouseEvent &) override;
    void mouseDoubleClick(const juce::MouseEvent &) override;
    void mouseWheelMove(const juce::MouseEvent &, const juce::MouseWheelDetails &) override;
    void visibilityChanged() override { updateTimer(); }
    void parentHierarchyChanged() override { updateTimer(); }

  private:
    void timerCallback() override;
    void updateTimer();
    bool shown() const;
    // One edit outside a drag: its gesture begins, the value goes, the gesture ends.
    void editOnce(int band, const std::string &id, float value);
    static bool hasGain(const Band &b) { return b.type <= 2; } // Peak and shelves.
    static PeqBand peqOf(const Band &b);
    Bands bands_{};
    bool enabled_{};
    int selected_{0}, menuBand_{-1};
    struct Drag {
        int band{-1};
        bool q{};           // An Option-drag: Q only.
        float startY{}, startQ{1};
    } drag_;
    std::vector<float> left_, right_, average_;
};
} // namespace bessel::desktop

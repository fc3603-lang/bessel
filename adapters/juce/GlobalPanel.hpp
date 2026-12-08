#pragma once

#include "BesselProcessor.hpp"
#include "GlobalSetup.hpp"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>
#include <memory>
#include <vector>

namespace bessel::desktop {
// Global Setup inside the editor (a plug-in's host need not pass keys to a window of its own),
// 12-08: a panel centred over the dimmed editor, closed by its x or a click beside it. A rail of
// section names on the left; the sections, each a heading over a divider, scroll on the right.
// Its own sections: Tuner (A4), Display (window size, appearance), General (Restore defaults).
// The Standalone puts its device sections (audio, channels, MIDI, trims) before them. Every
// control applies and saves at once (no Apply).
class GlobalPanel final : public juce::Component {
  public:
    // A section: a heading and a body laid out by the body itself, height() tall.
    struct Body final : juce::Component {
        std::function<void(juce::Rectangle<int>)> layout;
        void resized() override { if (layout) layout(getLocalBounds()); }
    };
    // Adds a section (before the panel's own ones), with its body's height.
    void addSection(const juce::String &title, juce::Component &body, std::function<int()> height);
    void showSection(int index); // Scrolls to it (a rail button).
    int sectionCount() const { return static_cast<int>(sections_.size()); }
    // A line in the danger colour at the top (an audio device not found), or none.
    void setNotice(const juce::String &);
    juce::String notice() const { return notice_.getText(); }
    void layoutSections(); // After a body's height changed.
    // applyDisplay: the editor takes the display settings now.
    GlobalPanel(BesselProcessor &, std::function<void(const GlobalSettings &)> applyDisplay);
    ~GlobalPanel() override; // Closes the accent picker if it is open.
    void visibilityChanged() override;
    void sync(); // From Global Setup and the processor.
    void sync(const GlobalSettings &); // Shows these settings (an appearance being previewed).
    void paint(juce::Graphics &) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent &) override; // Beside the panel: closes it.
    juce::Rectangle<int> panel() const;

  private:
    struct Section {
        juce::String title;
        juce::Component *body{};
        std::function<int()> height;
        std::unique_ptr<juce::TextButton> tab;
        std::unique_ptr<juce::Label> heading;
        int top{};
    };
    std::vector<Section> sections_;
    std::size_t ownFirst_{}; // Where the panel's own sections start (added ones go before).
    struct Content final : juce::Component {
        std::vector<int> dividers;
        void paint(juce::Graphics &) override;
    } content_;
    juce::Viewport viewport_;
    juce::Label notice_;
    Body tunerBody_, displayBody_, generalBody_;
    void store(const std::function<void(GlobalSettings &)> &change);
    BesselProcessor &processor_;
    std::function<void(const GlobalSettings &)> applyDisplay_;
    juce::Label devices_, maintenance_;
    juce::ComboBox reference_, scale_;
    // Appearance: Night, Day, Follow system or Custom; Custom's base, accent and background tint.
    void storeAppearance(const std::function<void(GlobalSettings &)> &change, bool write = true);
    juce::ComboBox appearance_, base_, tint_;
    std::array<juce::TextButton, 8> accents_;
    juce::TextButton moreAccent_{"More..."};
    juce::Slider tintStrength_;
    juce::Label customNote_;
    juce::Component::SafePointer<juce::CallOutBox> picker_; // The accent picker while open.
    juce::TextButton defaults_{"Restore defaults"}, close_{"x"};
};
} // namespace bessel::desktop

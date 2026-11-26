#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>
#include <string>
#include <vector>

namespace bessel::desktop {
class BesselProcessor;

// RTA (28) display: the spectrum of what an analyser module passes on, read from the
// processor (never from the DSP objects) about 15 times a second. Settings are the module's
// display parameters; changing them changes only this view.
struct AnalyserSettings {
    int channel{2};      // Left, Right, Both.
    bool linear{};       // Frequency axis: log (default) or linear.
    float floorDb{-96};  // Bottom of the scale; the top is 0 dBFS.
    float averageMs{250};
    int hold{};          // Off, 1 s, until cleared.
};
// Power spectrum (dBFS) of a Hann-windowed block whose size is a power of two, bins 0..size/2.
std::vector<float> spectrumDb(const std::vector<float> &block);

class AnalyserView final : public juce::Component, private juce::Timer {
  public:
    AnalyserView(BesselProcessor &, std::function<AnalyserSettings()> settings);
    void show(std::string instanceId); // Empty hides it.
    const std::string &shown() const noexcept { return instanceId_; }
    void paint(juce::Graphics &) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent &) override;

  private:
    void timerCallback() override;
    BesselProcessor &processor_;
    std::function<AnalyserSettings()> settings_;
    std::string instanceId_;
    std::vector<float> left_, right_;
    std::array<std::vector<float>, 2> average_, peak_;
    std::array<std::vector<double>, 2> peakTime_;
    double lastMs_{};
    juce::TextButton close_{"Close"}, clear_{"Clear peaks"};
};
} // namespace bessel::desktop

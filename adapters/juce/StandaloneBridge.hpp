#pragma once

#include "BesselProcessor.hpp"
#include <juce_audio_devices/juce_audio_devices.h>
#include <array>
#include <atomic>
#include <string>

namespace bessel::desktop {
// One audio consumer. prepare/stop/destruction require stopped, joined callbacks.
class StandaloneBridge final : public juce::AudioIODeviceCallback {
  public:
    explicit StandaloneBridge(BesselProcessor &processor) noexcept;
    bool prepare(double rate, int frames, int inputs, int outputs);
    void stop() noexcept;
    bool ready() const noexcept;
    const std::string &error() const noexcept;
    void audioDeviceIOCallbackWithContext(const float *const *, int, float *const *, int, int,
                                          const juce::AudioIODeviceCallbackContext &) override;
    void audioDeviceAboutToStart(juce::AudioIODevice *) override;
    void audioDeviceStopped() override;

  private:
    BesselProcessor &processor_;
    juce::AudioBuffer<float> scratch_;
    juce::MidiBuffer midi_;
    int frames_{}, inputs_{}, outputs_{};
    std::atomic<bool> ready_{};
    std::string error_;
};
} // namespace bessel::desktop

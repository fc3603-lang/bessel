#pragma once

#include "StandaloneBridge.hpp"
#include "bessel/desktop/device_session.hpp"

namespace bessel::desktop {
// Construction does not enumerate or open devices. open/start are explicit NRT actions.
class JuceDeviceBackend final : public DeviceBackend {
  public:
    explicit JuceDeviceBackend(BesselProcessor &processor) noexcept;
    ~JuceDeviceBackend() override;
    std::string open(const DeviceSettings &) override;
    std::string start() override;
    void stop() noexcept override;
    void close() noexcept override;
    bool hasDevice() const noexcept;
    bool isOpen() const noexcept;
    bool isStreaming() const noexcept;
    juce::String description() const;

  private:
    StandaloneBridge bridge_;
    std::unique_ptr<juce::AudioIODeviceType> type_;
    std::unique_ptr<juce::AudioIODevice> device_;
};
} // namespace bessel::desktop

#pragma once

#include "StandaloneBridge.hpp"
#include "bessel/desktop/device_session.hpp"
#include <thread>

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
    // Peaks per logical pair and the open device's channel names (empty
    // while no device is open).
    StandaloneBridge &bridge() noexcept;
    const std::vector<std::string> &conflicts() const noexcept;
    juce::StringArray channelNames(bool input) const;
    // The CoreAudio input or output devices of this computer, by name. Only lists them: no
    // device is opened (asked at launch and when Global Setup opens).
    static juce::StringArray deviceNames(bool input);
    static juce::StringArray midiNames(bool input); // The MIDI inputs or outputs, by name (none opened).
    juce::String midiInputName() const; // The open MIDI input, or empty.
    juce::String midiOutputName() const; // The open MIDI output, or empty.

  private:
    StandaloneBridge bridge_;
    std::unique_ptr<juce::AudioIODeviceType> type_;
    std::unique_ptr<juce::AudioIODevice> device_;
    std::vector<std::string> conflicts_;
    std::unique_ptr<juce::MidiInput> midiInput_; // Opened with the audio device, when one is named.
    std::unique_ptr<juce::MidiOutput> midiOutput_;
    std::jthread midiSender_; // Sends the bridge's MIDI out queue while audio runs; joined on stop.
};
} // namespace bessel::desktop

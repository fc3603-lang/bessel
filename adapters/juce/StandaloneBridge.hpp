#pragma once

#include "BesselProcessor.hpp"
#include "bessel/desktop/device_session.hpp"
#include <juce_audio_devices/juce_audio_devices.h>
#include <array>
#include <atomic>
#include <string>

namespace bessel::desktop {
// One audio consumer. prepare/stop/destruction require stopped, joined callbacks.
// The processor must be the Standalone one (all interface pairs). Each
// logical pair IN1-IN4 / OUT1-OUT4 reads from / plays to the device channels
// a ChannelRouting gives it; device outputs no pair uses stay silent.
// MIDI from the input device (handleIncomingMidiMessage, its own thread) goes
// through a fixed lock-free queue to the next audio callback, which hands it
// to processBlock: one producer, one consumer, no lock and no allocation.
class StandaloneBridge final : public juce::AudioIODeviceCallback, public juce::MidiInputCallback {
  public:
    explicit StandaloneBridge(BesselProcessor &processor) noexcept;
    // The routing the next device start prepares with (set before start).
    void configure(ChannelRouting routing);
    bool prepare(double rate, int frames, const ChannelRouting &routing);
    // IN1 and OUT1 on device channels from 0, on a device with exactly these
    // many active channels: inputs / outputs are the main pair's width.
    bool prepare(double rate, int frames, int inputs, int outputs);
    void stop() noexcept;
    bool ready() const noexcept;
    const std::string &error() const noexcept;
    // Peaks per logical pair since the last read (and resets them). Non-RT.
    std::array<float, devicePairs> takeInputPeaks() noexcept;
    std::array<float, devicePairs> takeOutputPeaks() noexcept;
    void audioDeviceIOCallbackWithContext(const float *const *, int, float *const *, int, int,
                                          const juce::AudioIODeviceCallbackContext &) override;
    void audioDeviceAboutToStart(juce::AudioIODevice *) override;
    void audioDeviceStopped() override;
    void handleIncomingMidiMessage(juce::MidiInput *, const juce::MidiMessage &) override;
    // Short messages the queue dropped because it was full (non-RT read).
    std::uint64_t droppedMidi() const noexcept;

  private:
    BesselProcessor &processor_;
    juce::AudioBuffer<float> scratch_;
    juce::MidiBuffer midi_;
    ChannelRouting configured_, routing_;
    // Processor buffer channel of each channel of each pair, or -1.
    std::array<std::array<int, 2>, devicePairs> inputChannels_{}, outputChannels_{};
    int frames_{};
    std::array<std::atomic<float>, devicePairs> inputPeaks_{}, outputPeaks_{};
    static constexpr int midiCapacity = 1024;
    juce::AbstractFifo midiFifo_{midiCapacity};
    std::array<std::array<std::uint8_t, 3>, midiCapacity> midiQueue_{};
    std::array<std::uint8_t, midiCapacity> midiSizes_{};
    std::atomic<std::uint64_t> droppedMidi_{};
    std::atomic<bool> ready_{};
    std::string error_;
};
} // namespace bessel::desktop

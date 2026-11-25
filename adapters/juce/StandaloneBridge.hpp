#pragma once

#include "BesselProcessor.hpp"
#include "GlobalSetup.hpp"
#include "bessel/desktop/device_session.hpp"
#include <juce_audio_devices/juce_audio_devices.h>
#include <array>
#include <atomic>
#include <mutex>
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
    // Global Setup (any thread but audio): a trim per input pair (dB, before the processor and
    // its meters) and the monitor EQ on OUT1 (after the processor, before the device and the
    // output meter). The audio thread takes new settings when it can without waiting.
    void setInputTrims(const std::array<float, devicePairs> &db) noexcept;
    void setMonitorEq(bool on, const std::array<MonitorBand, monitorBands> &bands) noexcept;
    // Global Setup: silence every output (not kept: the app never opens silent).
    void setOutputMuted(bool muted) noexcept;
    // MIDI the processor sent (Scene MIDI), in order, short messages only: taken by one
    // consumer off the audio thread. False when none is waiting.
    bool takeMidiOut(std::array<std::uint8_t, 3> &message, int &size) noexcept;
    std::uint64_t droppedMidiOut() const noexcept;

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
    std::atomic<bool> outputMuted_{};
    juce::AbstractFifo midiOutFifo_{midiCapacity};
    std::array<std::array<std::uint8_t, 3>, midiCapacity> midiOutQueue_{};
    std::array<std::uint8_t, midiCapacity> midiOutSizes_{};
    std::atomic<std::uint64_t> droppedMidiOut_{};
    std::array<std::atomic<float>, devicePairs> trims_{1.f, 1.f, 1.f, 1.f}; // Linear.
    // Monitor EQ: settings handed over under eqMutex_ (the audio thread only try-locks it),
    // coefficients and per-channel state owned by the audio thread.
    std::mutex eqMutex_;
    bool eqOnPending_{};
    std::array<MonitorBand, monitorBands> eqPending_{};
    std::atomic<std::uint64_t> eqVersion_{1};
    std::uint64_t eqSeen_{};
    bool eqOn_{};
    struct Biquad {
        double b0{1}, b1{}, b2{}, a1{}, a2{};
    };
    std::array<Biquad, monitorBands> eq_{};
    std::array<std::array<std::array<double, 2>, monitorBands>, 2> eqState_{};
    double rate_{48000};
    void takeMonitorEq() noexcept;
    std::atomic<bool> ready_{};
    std::string error_;
};
} // namespace bessel::desktop

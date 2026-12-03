#pragma once

#include "BesselProcessor.hpp"
#include "GlobalSetup.hpp"
#include "bessel/desktop/device_session.hpp"
#include "bessel/engine/signal_tap.hpp"
#include <juce_audio_devices/juce_audio_devices.h>
#include <array>
#include <memory>
#include <atomic>
#include <mutex>
#include <string>
#include <vector>

namespace bessel::desktop {
// One audio consumer. prepare/stop/destruction require stopped, joined callbacks.
// The processor must be the Standalone one (all interface pairs). Each
// logical pair IN1-IN4 / OUT1-OUT4 reads from / plays to the device channels
// a ChannelRouting gives it; device outputs no pair uses stay silent.
// MIDI from the input device (handleIncomingMidiMessage, its own thread) goes
// through a fixed lock-free queue to the next audio callback, which hands it
// to processBlock: one producer, one consumer, no lock and no allocation.
inline constexpr double globalEqGlideMs = 30;
class StandaloneBridge final : public juce::AudioIODeviceCallback, public juce::MidiInputCallback {
  public:
    explicit StandaloneBridge(BesselProcessor &processor) noexcept;
    // The routing the next device start prepares with (set before start).
    void configure(ChannelRouting routing);
    bool prepare(double rate, int frames, const ChannelRouting &routing);
    double preparedRate() const noexcept { return preparedRate_.load(std::memory_order_relaxed); } // 0: never prepared.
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
    // its meters) and the Global EQ of each output pair (after the processor, before the device
    // and the output meter). The audio thread takes new settings when it can without waiting;
    // values glide (globalEqGlideMs) and an output switched on or off crossfades.
    void setInputTrims(const std::array<float, devicePairs> &db) noexcept;
    void setGlobalEq(const std::array<OutputEq, devicePairs> &eq) noexcept;
    // Non-RT: the latest frames each output pair played (after its Global EQ), oldest first, for
    // the spectrum behind the Global EQ curve. False while nothing has played.
    bool readOutput(std::size_t pair, std::vector<float> &left, std::vector<float> &right, std::size_t frames) const;
    // Global Setup: silence every output (not kept: the app never opens silent).
    void setOutputMuted(bool muted) noexcept;
    // MIDI the processor sent (Scene MIDI), in order, short messages only: taken by one
    // consumer off the audio thread. False when none is waiting.
    bool takeMidiOut(std::array<std::uint8_t, 3> &message, int &size) noexcept;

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
    std::array<std::atomic<float>, devicePairs> trims_{1.f, 1.f, 1.f, 1.f}; // Linear.
    // Global EQ: settings handed over under eqMutex_ (the audio thread only try-locks it); a
    // Parametric EQ per output pair (made in prepare), and what each was last given, owned by
    // the audio thread.
    std::mutex eqMutex_;
    std::array<OutputEq, devicePairs> eqPending_{};
    std::atomic<std::uint64_t> eqVersion_{1};
    std::uint64_t eqSeen_{};
    std::array<OutputEq, devicePairs> eqApplied_{};
    std::array<std::unique_ptr<Processor>, devicePairs> eq_;
    std::vector<float> eqSilent_; // The second channel of a one-channel output pair.
    std::array<SignalTap, devicePairs> outputTaps_;
    std::uint32_t eqGlideFrames_{};
    void applyGlobalEq(bool snap) noexcept;
    void takeGlobalEq() noexcept;
    std::atomic<bool> ready_{};
    std::atomic<double> preparedRate_{}; // The rate the device actually runs at (Global EQ curves).
    std::string error_;
};
} // namespace bessel::desktop

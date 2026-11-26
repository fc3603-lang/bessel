#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace bessel::desktop {
// The Standalone's logical interface pairs: IN1-IN4 / OUT1-OUT4.
inline constexpr std::size_t devicePairs = 4;
// The highest device channel a pair may start at (0-based), with room to spare.
inline constexpr std::int32_t deviceChannelLimit = 255;
// Device settings: what the Standalone opens, not part of any preset.
// inputChannels / outputChannels: the width of the main pair (IN1 / OUT1),
// 1 in 1 out, 1 in 2 out or 2 in 2 out. The other pairs are stereo.
// inputStarts / outputStarts: for IN n+1 / OUT n+1, the device channel
// (0-based) where its channels begin, or -1 when it is not connected. A pair
// takes as many device channels as it is wide; a second one the device lacks
// reads silence (input) or is dropped (output).
struct DeviceSettings {
    std::string inputName, outputName;
    double sampleRate{48000};
    std::uint32_t bufferFrames{128}, inputChannels{2}, outputChannels{2};
    std::array<std::int32_t, devicePairs> inputStarts{0, -1, -1, -1}, outputStarts{0, -1, -1, -1};
    // MIDI input device opened with the audio device (for the Control Map);
    // empty: none.
    std::string midiInputName;
    // MIDI output device for Scene MIDI (what the processor sends, never what came in); empty:
    // none. It may share the input's name (one interface's two ports); the Standalone warns that a
    // device echoing its input would bring a Scene's PC back as a preset change.
    std::string midiOutputName;
    friend bool operator==(const DeviceSettings &, const DeviceSettings &) = default;
};
// Device channels the settings need, for a device with this many channels:
// open these. error names the first pair that starts past the device.
struct RequiredChannels {
    std::vector<bool> inputs, outputs;
    std::string error;
};
RequiredChannels requiredChannels(const DeviceSettings &, std::uint32_t deviceInputs,
                                  std::uint32_t deviceOutputs);
// Where each channel of each logical pair is in the device callback, which
// lists only the active channels, in ascending order: the index there, or -1
// (silence in, dropped out). Built from the masks the device actually opened;
// error when one of them lacks a needed channel. Several outputs on the same
// device channel are summed; conflicts names them for the user.
struct ChannelRouting {
    std::uint32_t mainInputs{2}, mainOutputs{2};
    std::array<std::array<std::int32_t, 2>, devicePairs> inputs{}, outputs{};
    std::uint32_t activeInputs{}, activeOutputs{};
    std::vector<std::string> conflicts;
    std::string error;
};
ChannelRouting routeChannels(const DeviceSettings &, const std::vector<bool> &activeInputs,
                             const std::vector<bool> &activeOutputs);
enum class DeviceSessionState { closed, configured, opening, active, error };
class DeviceBackend {
  public:
    virtual ~DeviceBackend() = default;
    virtual std::string open(const DeviceSettings &) = 0;
    virtual std::string start() = 0;
    virtual void stop() noexcept = 0;
    virtual void close() noexcept = 0;
};

// NRT, single-owner operations only. The borrowed backend must outlive this session.
class DeviceSession {
  public:
    explicit DeviceSession(DeviceBackend &) noexcept;
    ~DeviceSession();
    DeviceSession(const DeviceSession &) = delete;
    DeviceSession &operator=(const DeviceSession &) = delete;
    DeviceSession(DeviceSession &&) = delete;
    DeviceSession &operator=(DeviceSession &&) = delete;
    bool configure(DeviceSettings);
    bool enable();
    void disable() noexcept;
    DeviceSessionState state() const noexcept;
    const DeviceSettings &settings() const noexcept;
    const std::string &error() const noexcept;

  private:
    void cleanup() noexcept;
    DeviceBackend &backend_;
    DeviceSettings settings_;
    std::string error_;
    DeviceSessionState state_{DeviceSessionState::closed};
    bool configured_{false};
    bool attempted_{false};
};
} // namespace bessel::desktop

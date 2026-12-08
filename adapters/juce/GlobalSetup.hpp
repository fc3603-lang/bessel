#pragma once

#include "bessel/desktop/device_session.hpp"
#include "bessel/modules/effects.hpp"
#include <juce_core/juce_core.h>
#include <array>
#include <cstdint>
#include <optional>

namespace bessel::desktop {
// Global EQ (Standalone only): a correction EQ for the room or monitors on each output pair,
// five bands as a Parametric EQ's (the same filters; gain limited to +-globalEqGainLimitDb).
struct GlobalEqBand {
    bool on{true};
    int type{}, slope{}; // Peak, Low shelf, High shelf, High-pass, Low-pass; 12 or 24 dB/oct.
    float frequencyHz{1000}, gainDb{}, q{1};
    friend bool operator==(const GlobalEqBand &, const GlobalEqBand &) = default;
};
inline constexpr std::size_t globalEqBands = peqBands;
inline constexpr float globalEqGainLimitDb = 12;
// A band's starting values: a flat peak at the Parametric EQ's starting frequency.
inline GlobalEqBand defaultGlobalEqBand(std::size_t band) { return {true, 0, 0, peqDefaultHz[band], 0, 1}; }
struct OutputEq {
    bool on{}; // Bypassed at first.
    std::array<GlobalEqBand, globalEqBands> bands{defaultGlobalEqBand(0), defaultGlobalEqBand(1), defaultGlobalEqBand(2),
                                                 defaultGlobalEqBand(3), defaultGlobalEqBand(4)};
    friend bool operator==(const OutputEq &, const OutputEq &) = default;
};
// The editor's colours: the dark (Night) or light (Day) preset, the system's choice, or the
// user's own accent and background tint on one of the two (Custom).
enum class Appearance { night, day, system, custom };
// Settings of this machine and user account, not of a project or preset
// (Global Setup). Read and written on the message thread, never by audio
// processing; a missing or unreadable file reads as the defaults, and an
// unreadable one is never overwritten.
struct GlobalSettings {
    // Tuner (every window): A4. (Mute is the tuner's own button, never kept: 12-08.)
    double tunerReference{440};
    // Standalone only: the device choice, saved as soon as it is made and opened again at
    // launch when every device it names is there (deviceStartup).
    std::optional<DeviceSettings> device;
    // Standalone only: a trim per input pair (dB), apart from any preset's input gain.
    std::array<float, devicePairs> inputTrimDb{};
    // Standalone only: Global EQ on OUT1-OUT4, after the processor, before the device. Never in a
    // preset or a project (a project sounds the same on every machine).
    std::array<OutputEq, devicePairs> outputEq{};
    // Display: the window's size on opening (percent of 1000 x 760: 100, 125 or 150).
    int displayScale{100};
    Appearance appearance{Appearance::night};
    // Custom: its base (Day when light), accent (0xffRRGGBB), and background tint hue
    // (0-359 degrees) and strength (0-100).
    bool customLight{};
    std::uint32_t customAccent{0xff5fb3a5};
    int customTintHue{210}, customTint{};
    friend bool operator==(const GlobalSettings &, const GlobalSettings &) = default;
};
inline constexpr float inputTrimLimitDb = 12;
// What the Standalone does at launch with the saved device choice (12-08): none saved (the first
// run), open Global Setup; a device it names is not on this computer now, open Global Setup with a
// notice naming it and stay silent (never another device in its place); otherwise start audio.
struct DeviceStartup {
    bool start{}, ask{};
    juce::String notice;
};
DeviceStartup deviceStartup(const std::optional<DeviceSettings> &saved, const juce::StringArray &inputs,
                            const juce::StringArray &outputs, const juce::StringArray &midiInputs,
                            const juce::StringArray &midiOutputs);
class GlobalSetup {
  public:
    // This account's file. BESSEL_GLOBAL_SETUP names another one; otherwise,
    // when BESSEL_ASSET_LIBRARY is set (tests), the file beside that index.
    static juce::File defaultFile();
    explicit GlobalSetup(juce::File file = defaultFile());
    // Values out of range are brought into range. A file from before Global EQ (a three-band
    // "monitorEq" on OUT1) reads as OUT1's first three bands (peaks), its last two off, and
    // OUT2-OUT4 bypassed; "outputEq", when present, is what counts.
    GlobalSettings read() const;
    // False when it cannot be written or the file exists but cannot be read.
    bool write(const GlobalSettings &) const;
    const juce::File &file() const noexcept { return file_; }

  private:
    juce::File file_;
};
} // namespace bessel::desktop

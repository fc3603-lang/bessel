#pragma once

#include "bessel/desktop/device_session.hpp"
#include <juce_core/juce_core.h>
#include <array>
#include <cstdint>
#include <optional>

namespace bessel::desktop {
// Settings of this machine and user account, not of a project or preset
// (Global Setup). Read and written on the message thread, never by audio
// processing; a missing or unreadable file reads as the defaults, and an
// unreadable one is never overwritten.
struct MonitorBand {
    float frequencyHz{1000}, gainDb{}, q{0.7f};
    friend bool operator==(const MonitorBand &, const MonitorBand &) = default;
};
inline constexpr std::size_t monitorBands = 3;
// The editor's colours: the dark (Night) or light (Day) preset, the system's choice, or the
// user's own accent and background tint on one of the two (Custom).
enum class Appearance { night, day, system, custom };
struct GlobalSettings {
    // Tuner (every window): A4 and whether the output is silenced while shown.
    double tunerReference{440};
    bool tunerMutes{true};
    // Standalone only. The device choice is put back in the settings panel at
    // launch; audio stays off until the user enables it.
    std::optional<DeviceSettings> device;
    // Standalone only: a trim per input pair (dB), apart from any preset's input gain.
    std::array<float, devicePairs> inputTrimDb{};
    // Standalone only: a correction EQ on OUT1 for the room or monitors; bypassed at first.
    bool monitorEqOn{};
    std::array<MonitorBand, monitorBands> monitorEq{
        MonitorBand{100, 0, 0.7f}, MonitorBand{1000, 0, 0.7f}, MonitorBand{6000, 0, 0.7f}};
    // Display: the window's size on opening (percent of 1000 x 760: 100, 125 or 150) and the
    // small tuner reading in the top bar.
    int displayScale{100};
    bool smallTuner{};
    Appearance appearance{Appearance::night};
    // Custom: its base (Day when light), accent (0xffRRGGBB), and background tint hue
    // (0-359 degrees) and strength (0-100).
    bool customLight{};
    std::uint32_t customAccent{0xff5fb3a5};
    int customTintHue{210}, customTint{};
    friend bool operator==(const GlobalSettings &, const GlobalSettings &) = default;
};
inline constexpr float inputTrimLimitDb = 12, monitorGainLimitDb = 12;
class GlobalSetup {
  public:
    // This account's file. BESSEL_GLOBAL_SETUP names another one; otherwise,
    // when BESSEL_ASSET_LIBRARY is set (tests), the file beside that index.
    static juce::File defaultFile();
    explicit GlobalSetup(juce::File file = defaultFile());
    // Values out of range are brought into range.
    GlobalSettings read() const;
    // False when it cannot be written or the file exists but cannot be read.
    bool write(const GlobalSettings &) const;
    const juce::File &file() const noexcept { return file_; }

  private:
    juce::File file_;
};
} // namespace bessel::desktop

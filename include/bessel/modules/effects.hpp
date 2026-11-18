#pragma once
#include <array>
#include "bessel/engine/engine.hpp"

#include <span>
#include <string_view>
#include <vector>

// Built-in effect modules without external assets. Every effect has plain
// "in"/"out" ports at the node's channel width, zero algorithmic latency and a
// click-free "bypass" parameter. All state is allocated when the module is
// created; process never allocates, locks or touches files.
namespace bessel {

struct EffectTypeInfo {
    // caption: short upper-case label for a grid cell; its lower-case form
    // names new instances ("delay", "delay2", ...).
    std::string_view typeId, title, category, caption;
};
// Effects a user can add, in menu order.
[[nodiscard]] std::span<const EffectTypeInfo> effectTypes();

// Parameter definitions of a built-in effect type in display order; empty for
// any other type. The single source for module descriptors and editors.
[[nodiscard]] std::vector<ParameterDefinition> effectParameters(std::string_view typeId);

// Names of the values 0, 1, ... of a discrete parameter that is a choice
// rather than a number or a switch; empty for every other parameter.
[[nodiscard]] std::span<const std::string_view> effectParameterChoices(std::string_view typeId,
                                                                      std::string_view parameterId);

// delay.digital "sync": 0 uses "time"; otherwise the delay is this many beats
// of the host tempo (quarter note = 1 beat), limited to delayMaximumMs.
inline constexpr std::array<double, 6> delaySyncBeats{0.0, 1.0, 0.75, 0.5, 1.0 / 3.0, 0.25};

// Fixed design constants of eq.three_band (sound version 1).
// Drive models: emphasis above 1.5 kHz in the hard clipper (times, +20 dB in
// all); the fuzz stage rests at fuzzBias, close to its lower limit (-fuzzFloor)
// and far from its upper one (1), so the lower half of a wave clips first.
inline constexpr float hardClipEmphasis = 9.f, fuzzBias = -.2f, fuzzFloor = .35f;
// Phaser: frames between corner updates. Flanger: longest manual delay (the
// sweep can double it).
inline constexpr std::uint32_t phaserUpdateFrames = 16;
inline constexpr double flangerMaximumMs = 5.0;
inline constexpr double eqLowShelfHz = 150.0, eqHighShelfHz = 4000.0, eqMidQ = 0.8;
// delay.digital: longest delay time and the frames a time change crossfades over.
inline constexpr double delayMaximumMs = 2000.0;
inline constexpr std::uint32_t delayCrossfadeFrames = 1024;

// drive.overdrive: fixed bass cut before the clipper and its oversampling factor.
inline constexpr double driveBassCutHz = 120.0;
// drive.overdrive: fixed gain ahead of the clipper, so that the drive knob
// works where a guitar's own level is (peaks around -30 to -12 dBFS); the
// knob adds 0..36 dB on top.
inline constexpr float overdriveInputDb = 20.f;
// All drive models: the output is scaled so that a 1 kHz sine of this peak
// (about -26 dBFS, a typical guitar peak) leaves the clipper at the same peak
// whatever the drive setting. The drive knob then changes the distortion far
// more than the loudness, and an engaged drive at level 0 dB sounds about as
// loud as bypassed. Worked out on the static clipping curve; of the filters
// only the hard clipper's fixed emphasis is counted (its gain at 1 kHz).
inline constexpr float driveReferencePeak = .05f;
// All drive models, Input = Line: for a drive placed after an amp, where the
// signal runs about this much above a guitar's own level. The input is
// lowered and the output raised by it, so the drive treats the line signal
// as it would a guitar and leaves at about line level. Input = Instrument
// (the default) changes nothing.
inline constexpr float driveLineDb = 20.f;
inline constexpr double driveReferenceHz = 1000.0;
inline constexpr std::uint32_t driveOversampling = 4;
// modulation.chorus: the delay the LFO swings around.
inline constexpr double chorusCentreMs = 7.0;
// reverb.room: longest pre-delay.
inline constexpr double reverbPredelayMaximumMs = 200.0;

void registerEffects(ModuleRegistry &);

} // namespace bessel

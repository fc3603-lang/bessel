#pragma once

#include "bessel/engine/engine.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace bessel {

// Catalogue cabs (Phase 4, "cab.m###"): fourteen built-in cabinets that sound with no file. Each
// is a voicing design (box low end, cone peaks and roll-off), not an emulation of, or compared
// with, any particular cabinet. Two microphones (A, B) each pick one of six microphone voicings
// and a placement: Axis (0 % at the dust cap, 100 % at the cone's edge) and Distance (0 % on the
// grille, 100 % at cabMicMaxInches). The mix (level, pan, polarity, delay, cuts, Single / Dual)
// is the Cab IR's (makeCabControls). cab.ir and ir.player are unchanged.
struct CabModel {
    std::string_view typeId, title;
    std::uint8_t group; // Index into cabModelGroups.
    // Box (biquads): the low corner (a high-pass; its Q is the box's bump at the corner), the box
    // resonance, an open back's cancellation dip (0 dB: closed back) and the low-mid body.
    float lowHz, lowQ, resonanceHz, resonanceDb, resonanceQ, dipHz, dipDb, lowMidHz, lowMidDb;
    // Cone (the body impulse): two peaks (Hz, dB), the breakup notch, the roll-off corner and
    // slope (dB / octave), the fine structure above 1 kHz (dB) and its seed.
    float peak1Hz, peak1Db, peak2Hz, peak2Db, notchHz, notchDb, rollHz, rollSlope, ripple;
    std::uint32_t seed;
};
inline constexpr std::array<std::string_view, 4> cabModelGroups{"1x12", "2x12", "4x12", "Bass"};
// The Cab IR (cab.ir, a WAV file) is the catalogue's fifteenth entry in the model browser.
inline constexpr std::string_view cabCustomIrTitle = "15 Custom IR";
inline constexpr std::array<std::string_view, 6> cabMicNames{"Dyn 57", "Dyn 421", "Rbn 121", "Rbn 160", "Cnd 87", "Cnd 414"};
[[nodiscard]] std::span<const CabModel> cabModels();
[[nodiscard]] const CabModel *findCabModel(std::string_view typeId);

// Placement. Sound travels cabMicMsPerInch; Distance 100 % is cabMicMaxInches from the grille.
// One early reflection (a floor bounce) arrives cabReflectionMs after the direct sound.
inline constexpr double cabMicMsPerInch = 0.074, cabMicMaxInches = 24, cabReflectionMs = 2.6;
// A microphone change crossfades; Axis and Distance glide (a drag or a knob never steps).
inline constexpr double cabMicFadeMs = 20, cabPlacementGlideMs = 30;
// The body impulse (the cone; the box is in biquads), at any rate.
inline constexpr double cabBodyMs = 12;
[[nodiscard]] std::vector<float> cabBodyImpulse(const CabModel &, double sampleRate);
[[nodiscard]] ModuleDefinition makeCatalogueCab(std::string_view typeId, const NodeSpec &, const ProcessSpec &);
[[nodiscard]] std::uint64_t catalogueCabStateSamples(const NodeSpec &, const ProcessSpec &);

// The minimum-phase response with the same magnitude (real cepstrum), as long as the input. Off
// the audio thread.
[[nodiscard]] std::vector<float> minimumPhase(std::span<const float>);

// Multi-point IR grid ("cab.grid"; for a future in-house or licensed set of IRs taken at several
// positions; no type uses it yet and no IR set is in the repository). Points are IRs taken at
// axis x distance positions (each list strictly increasing within 0..1), axis-major:
// points[a * distances.size() + d]. prepareCabGrid (off the audio thread) brings each to the host
// rate, to minimum phase (so neighbours line up and blend without combing) and to unit energy.
// The module convolves with the bilinear blend of the four points around (axis, distance): one
// shared input history, the blend applied per partition, the output crossfaded across each
// 64-sample block from the blend at its start to the blend at its end (exactly the convolution
// with an IR that moves smoothly). Its parameters are effectParameters("cab.grid").
struct CabGrid {
    double sampleRate{48000};
    std::vector<float> axes, distances;
    std::vector<std::vector<float>> points;
};
inline constexpr std::size_t cabGridMaximumPoints = 64, cabGridMaximumFrames = 4096;
[[nodiscard]] CabGrid prepareCabGrid(const CabGrid &, double sampleRate);
[[nodiscard]] ModuleDefinition makeCabGridModule(const NodeSpec &, const ProcessSpec &, const CabGrid &);

} // namespace bessel

#pragma once
#include "bessel/engine/engine.hpp"

namespace bessel {
struct CabImpulse {
    double sampleRate{48000};
    std::vector<std::vector<float>> channels;
};
inline constexpr std::size_t cabMaximumFrames = 65536;
// The same acoustic response at another sample rate (band-limited, off the
// audio thread). Returns the input unchanged when the rates already match; a
// response that would exceed cabMaximumFrames at the new rate is rejected.
// The IR at unit energy (white noise keeps its RMS level): every tap divided
// by the square root of the louder channel's energy, one gain for all
// channels, the energy measured as at cabReferenceRate (taps scale with the
// sampling period). Applied once, to the file before any resampling, so a
// file's own loudness does not set the rig's level, and neither the rate it
// was recorded at nor the host's rate changes the level. A near-silent IR
// (energy at most cabSilentEnergy) is left as it is.
inline constexpr double cabReferenceRate = 48000.0;
inline constexpr double cabSilentEnergy = 1e-12;
[[nodiscard]] CabImpulse normalizeCabImpulse(CabImpulse);
[[nodiscard]] CabImpulse resampleCabImpulse(const CabImpulse &, double sampleRate);
[[nodiscard]] std::uint64_t cabStateSamples(const NodeSpec &, const CabImpulse &);
// Prepare off the audio thread. Coefficients are copied and immutable thereafter.
[[nodiscard]] ModuleDefinition makeCabModule(const NodeSpec &, const ProcessSpec &, const CabImpulse &);
} // namespace bessel

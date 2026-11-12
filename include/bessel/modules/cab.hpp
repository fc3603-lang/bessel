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
[[nodiscard]] CabImpulse resampleCabImpulse(const CabImpulse &, double sampleRate);
[[nodiscard]] std::uint64_t cabStateSamples(const NodeSpec &, const CabImpulse &);
// Prepare off the audio thread. Coefficients are copied and immutable thereafter.
[[nodiscard]] ModuleDefinition makeCabModule(const NodeSpec &, const ProcessSpec &, const CabImpulse &);
} // namespace bessel

#pragma once
#include "bessel/engine/engine.hpp"

namespace bessel {
struct CabImpulse {
    double sampleRate{48000};
    std::vector<std::vector<float>> channels;
};
[[nodiscard]] std::uint64_t cabStateSamples(const NodeSpec &, const CabImpulse &);
// Prepare off the audio thread. Coefficients are copied and immutable thereafter.
[[nodiscard]] ModuleDefinition makeCabModule(const NodeSpec &, const ProcessSpec &, const CabImpulse &);
} // namespace bessel

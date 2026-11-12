#pragma once

#include "bessel/engine/engine.hpp"

#include <functional>

namespace bessel {

// Runs a module that only works at one sample rate inside a graph processed at
// another: host rate -> inner rate -> module -> host rate, with band-limited
// conversion both ways and one fixed, reported delay.
//
// The inner module is built for rateAdaptedSpec(). All conversion state is
// allocated when the module is made; process() and reset() neither allocate nor
// free. The added delay is constant for every block size and is included in
// the returned descriptor's latencyFrames.

// True when adaptation is needed: both rates are whole numbers, differ, and
// are within a factor of 16 of each other. Throws for rates it cannot handle.
[[nodiscard]] bool needsRateAdapter(const ProcessSpec &host, double innerRate);

// The specification the inner module must be prepared with (the host's own
// when no adaptation is needed).
[[nodiscard]] ProcessSpec rateAdaptedSpec(const ProcessSpec &host, double innerRate);

// Delay in host frames added by the two conversions (0 when not adapting).
[[nodiscard]] std::uint32_t rateAdapterLatencyFrames(const ProcessSpec &host, double innerRate);

// Conversion state in float samples, for state budgeting (0 when not adapting).
[[nodiscard]] std::uint64_t rateAdapterStateSamples(std::uint32_t channels, const ProcessSpec &host,
                                                    double innerRate);

// Wraps the module made by `make` (called once with rateAdaptedSpec()). The
// module must have one audio input and one audio output of `channels`. When no
// adaptation is needed the module is returned as made.
[[nodiscard]] ModuleDefinition makeRateAdaptedModule(
    std::uint32_t channels, const ProcessSpec &host, double innerRate,
    const std::function<ModuleDefinition(const ProcessSpec &inner)> &make);

} // namespace bessel

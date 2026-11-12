#pragma once

#include "bessel/engine/engine.hpp"

namespace bessel {

inline constexpr std::uint32_t bypassFadeFrames = 64;

// Gives a module with one input and one output of `channels` a click-free
// "bypass" parameter (0 or 1): a 64-frame crossfade between the module's output
// and its input delayed by the module's own latency, so nothing shifts in
// time. The module keeps running while bypassed, so switching back is seamless.
// Other parameters pass through. All state is allocated here; process() and
// reset() do not allocate.
[[nodiscard]] ModuleDefinition makeBypassable(std::uint32_t channels, const ProcessSpec &,
                                              ModuleDefinition inner);
// Bypass state in float samples, for state budgeting.
[[nodiscard]] std::uint64_t bypassStateSamples(std::uint32_t channels, const ProcessSpec &,
                                               std::uint32_t latencyFrames);

} // namespace bessel

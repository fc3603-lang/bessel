#pragma once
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
    std::string_view typeId, title, category;
};
// Effects a user can add, in menu order.
[[nodiscard]] std::span<const EffectTypeInfo> effectTypes();

// Parameter definitions of a built-in effect type in display order; empty for
// any other type. The single source for module descriptors and editors.
[[nodiscard]] std::vector<ParameterDefinition> effectParameters(std::string_view typeId);

// Fixed design constants of eq.three_band (sound version 1).
inline constexpr double eqLowShelfHz = 150.0, eqHighShelfHz = 4000.0, eqMidQ = 0.8;
// delay.digital: longest delay time and the frames a time change crossfades over.
inline constexpr double delayMaximumMs = 2000.0;
inline constexpr std::uint32_t delayCrossfadeFrames = 1024;

void registerEffects(ModuleRegistry &);

} // namespace bessel

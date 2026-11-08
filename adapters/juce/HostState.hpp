#pragma once

#include "bessel/persistence/state_codec.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>

namespace bessel::desktop {
inline constexpr std::size_t hostSlotCount = 128;
using HostValues = std::array<float, hostSlotCount>;
HostValues defaultHostValues() noexcept;
std::optional<std::string> hostParameterId(std::uint32_t slot);
struct HostState {
    std::variant<RigPreset, DawState> core;
    HostValues hostValues{defaultHostValues()};
};
CodecResult<std::string> encodeHostState(const HostState &);
CodecResult<HostState> decodeHostState(std::string_view);
} // namespace bessel::desktop

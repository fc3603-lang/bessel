#pragma once

#include "bessel/engine/engine.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace bessel::desktop {
struct BusLayout {
    std::uint32_t mainInputs{2}, mainOutputs{2}, auxInputs{};
};
bool isSupported(BusLayout) noexcept;

// Owns pointer arrays, not audio storage. Keep alive for the entire process call.
struct MappedBuses {
    std::array<const float *, 4> inputs{};
    std::array<float *, 2> outputs{};
    std::uint32_t inputCount{}, outputCount{}, frames{};
    bool valid{};
    AudioBlockView block() const noexcept;
};
MappedBuses mapBuses(BusLayout, std::span<const float *const> main,
                     std::span<const float *const> aux, std::span<float *const> outputs,
                     std::uint32_t frames) noexcept;

struct HostClockInput {
    std::optional<double> tempo;
    std::optional<std::int64_t> samplePosition;
    std::optional<bool> playing;
    bool externalSync{};
};
class HostClock {
  public:
    ProcessContext resolve(const HostClockInput &, std::uint32_t frames) noexcept;
    bool tap(double bpm) noexcept;
    void reset(std::uint64_t samplePosition = 0) noexcept;

  private:
    std::uint64_t samplePosition_{};
    double tempo_{120.0};
    bool playing_{false};
    bool externalSync_{false};
};
} // namespace bessel::desktop

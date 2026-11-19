#pragma once

#include "bessel/engine/engine.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace bessel::desktop {
// Interface pair n (IN n+1 / OUT n+1) is core channels 2n, 2n+1. The plug-in
// has the main pair and the side-chain (IN2) only; the Standalone also has
// the stereo pairs IN3-IN4 (extraInputPairs, which needs a stereo IN2) and
// OUT2-OUT4 (extraOutputPairs).
struct BusLayout {
    std::uint32_t mainInputs{2}, mainOutputs{2}, auxInputs{};
    std::uint32_t extraInputPairs{}, extraOutputPairs{};
};
bool isSupported(BusLayout) noexcept;
// Whether interface pair `pair` carries audio with this layout: the main pair
// and IN2 always (IN2 is silent until a host sends a side-chain), the extra
// pairs where the layout has them.
bool interfaceAvailable(bool input, std::int32_t pair, BusLayout) noexcept;

// Owns pointer arrays, not audio storage. Keep alive for the entire process call.
struct MappedBuses {
    std::array<const float *, 8> inputs{};
    std::array<float *, 8> outputs{};
    std::uint32_t inputCount{}, outputCount{}, frames{};
    bool valid{};
    AudioBlockView block() const noexcept;
};
MappedBuses mapBuses(BusLayout, std::span<const float *const> main,
                     std::span<const float *const> aux, std::span<float *const> outputs,
                     std::uint32_t frames) noexcept;
// With the extra pairs: extraInputs (two per pair; null reads silence) and
// extraOutputs (two per pair) follow the main buses. A mono main output with
// extra output pairs needs `spare` for core channel 1, which no endpoint
// writes then; it may be the main output's own channel (the engine clears
// every output before an endpoint writes one).
MappedBuses mapBuses(BusLayout, std::span<const float *const> main,
                     std::span<const float *const> aux, std::span<const float *const> extraInputs,
                     std::span<float *const> outputs, std::span<float *const> extraOutputs,
                     float *spare, std::uint32_t frames) noexcept;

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

#include "bessel/desktop/host_contract.hpp"
namespace bessel::desktop {
bool isSupported(BusLayout) noexcept { return false; }
AudioBlockView MappedBuses::block() const noexcept { return {}; }
MappedBuses mapBuses(BusLayout, std::span<const float *const>, std::span<const float *const>,
                     std::span<float *const>, std::uint32_t) noexcept {
    return {};
}
ProcessContext HostClock::resolve(const HostClockInput &, std::uint32_t) noexcept { return {}; }
bool HostClock::tap(double) noexcept { return false; }
void HostClock::reset(std::uint64_t) noexcept {}
} // namespace bessel::desktop

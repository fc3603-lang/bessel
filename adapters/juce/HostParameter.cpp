#include "HostParameter.hpp"
#include "HostState.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
namespace bessel::desktop {
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
HostParameter::HostParameter(std::uint32_t slot, float initial)
    : AudioProcessorParameterWithID(juce::ParameterID{*hostParameterId(slot), 1},
                                    "Host Slot " + juce::String(slot + 1).paddedLeft('0', 3)),
      word_(std::bit_cast<std::uint32_t>(initial)), initial_(initial) {}
std::uint64_t HostParameter::snapshot() const noexcept {
    return word_.load(std::memory_order_acquire);
}
float HostParameter::valueOf(std::uint64_t word) noexcept {
    return std::bit_cast<float>(static_cast<std::uint32_t>(word));
}
float HostParameter::getValue() const { return valueOf(snapshot()); }
void HostParameter::setValue(float value) {
    if (!std::isfinite(value))
        return;
    value = std::clamp(value, 0.0f, 1.0f);
    auto old = snapshot();
    std::uint64_t next;
    do {
        next = ((old + (std::uint64_t{1} << 32)) & 0xffffffff00000000ULL) |
               std::bit_cast<std::uint32_t>(value);
    } while (!word_.compare_exchange_weak(old, next, std::memory_order_acq_rel));
}
void HostParameter::restore(float value, std::uint64_t expected) noexcept {
    const auto next = (expected & 0xffffffff00000000ULL) | std::bit_cast<std::uint32_t>(value);
    word_.compare_exchange_strong(expected, next, std::memory_order_acq_rel);
}
float HostParameter::getDefaultValue() const { return initial_; }
juce::String HostParameter::getText(float value, int maximum) const {
    const auto text = juce::String(value, 9).trimCharactersAtEnd("0").trimCharactersAtEnd(".");
    return maximum > 0 ? text.substring(0, maximum) : text;
}
float HostParameter::getValueForText(const juce::String &text) const {
    auto value = text.getFloatValue();
    return std::isfinite(value) ? std::clamp(value, 0.0f, 1.0f) : initial_;
}
} // namespace bessel::desktop

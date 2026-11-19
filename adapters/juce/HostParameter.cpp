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
      word_(std::bit_cast<std::uint32_t>(initial)), initial_(initial),
      name_("Host Slot " + juce::String(slot + 1).paddedLeft('0', 3)) {}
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
bool HostParameter::describe(std::optional<Target> target) {
    std::lock_guard lock(displayMutex_);
    if (target == target_) return false;
    target_ = std::move(target);
    return true;
}
juce::String HostParameter::getName(int maximum) const {
    std::lock_guard lock(displayMutex_);
    const auto name = target_ ? target_->name : name_;
    return maximum > 0 ? name.substring(0, maximum) : name;
}
juce::String HostParameter::getText(float value, int maximum) const {
    juce::String text;
    std::optional<Target> target;
    {
        std::lock_guard lock(displayMutex_);
        target = target_;
    }
    if (target) {
        // The same physical mapping the control runtime applies.
        const auto span = target->maximum - target->minimum;
        const auto position = std::clamp(value, 0.f, 1.f);
        const auto physical = target->logarithmic && target->minimum > 0
            ? target->minimum * std::pow(target->maximum / target->minimum, position)
            : target->minimum + position * span;
        const auto choice = static_cast<int>(std::lround(physical - target->minimum));
        if (choice >= 0 && choice < target->choices.size()) text = target->choices[choice];
        else if (target->discrete && target->minimum == 0 && target->maximum == 1)
            text = physical >= .5f ? "On" : "Off";
        else if (target->discrete)
            text = juce::String(static_cast<int>(std::lround(physical)));
        else {
            // (juce::String with 0 places prints every digit, so whole numbers are rounded.)
            text = span >= 1000 ? juce::String(juce::roundToInt(physical))
                                : juce::String(physical, span >= 20 ? 1 : 2);
            if (target->unit.isNotEmpty() && target->unit != "ratio") text += " " + target->unit;
        }
    } else text = juce::String(value, 9).trimCharactersAtEnd("0").trimCharactersAtEnd(".");
    return maximum > 0 ? text.substring(0, maximum) : text;
}
float HostParameter::getValueForText(const juce::String &text) const {
    std::optional<Target> target;
    {
        std::lock_guard lock(displayMutex_);
        target = target_;
    }
    auto value = text.getFloatValue();
    if (target) {
        const auto word = text.trim();
        if (const auto choice = target->choices.indexOf(word, true); choice >= 0)
            value = target->minimum + static_cast<float>(choice);
        else if (word.equalsIgnoreCase("on")) value = target->maximum;
        else if (word.equalsIgnoreCase("off")) value = target->minimum;
        if (target->discrete) value = std::round(value);
        if (target->logarithmic && target->minimum > 0)
            value = value > 0 ? std::log(value / target->minimum) / std::log(target->maximum / target->minimum) : 0.f;
        else
            value = (value - target->minimum) / (target->maximum - target->minimum);
    }
    return std::isfinite(value) ? std::clamp(value, 0.0f, 1.0f) : initial_;
}
} // namespace bessel::desktop

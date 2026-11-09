#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <cstdint>
namespace bessel::desktop {
class HostParameter final : public juce::AudioProcessorParameterWithID {
  public:
    explicit HostParameter(std::uint32_t slot, float initial);
    float getValue() const override;
    void setValue(float) override;
    float getDefaultValue() const override;
    juce::String getText(float, int) const override;
    float getValueForText(const juce::String &) const override;
    std::uint64_t snapshot() const noexcept;
    static float valueOf(std::uint64_t) noexcept;
    // Atomic CAS: restore loses to a host write after the captured snapshot.
    void restore(float, std::uint64_t expected) noexcept;

  private:
    std::atomic<std::uint64_t> word_{};
    float initial_{};
};
} // namespace bessel::desktop

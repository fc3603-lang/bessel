#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
namespace bessel::desktop {
class HostParameter final : public juce::AudioProcessorParameterWithID {
  public:
    // What a slot currently automates, for the host's parameter list. An
    // unmapped slot keeps its fixed "Host Slot NNN" name and 0..1 text.
    struct Target {
        juce::String name, unit;
        float minimum{}, maximum{1};
        bool discrete{};
        juce::StringArray choices; // Names of minimum, minimum + 1, ...; else empty.
        bool logarithmic{};        // 0-1 on a log scale (ParameterDefinition::logarithmic).
        bool operator==(const Target &) const = default;
    };
    explicit HostParameter(std::uint32_t slot, float initial);
    // Non-RT. Empty clears the mapping. True when the description changed.
    bool describe(std::optional<Target>);
    juce::String getName(int) const override;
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
    // Host display only; never taken on the audio thread by this plug-in.
    mutable std::mutex displayMutex_;
    std::optional<Target> target_;
    float initial_{};
    juce::String name_;
};
} // namespace bessel::desktop

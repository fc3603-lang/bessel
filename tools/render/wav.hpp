#pragma once
#include <cstdint>
#include <filesystem>
#include <vector>
namespace offline {
inline constexpr std::uint64_t maxSamples = 16'777'216;
struct Wav {
    std::uint32_t sampleRate{}, channels{};
    std::vector<float> samples;
    std::uint64_t frames() const { return samples.size() / channels; }
};
Wav readWav(const std::filesystem::path &);
void writeWav(const std::filesystem::path &, const Wav &);
} // namespace offline

#include "bessel/engine/pitch.hpp"

#include <array>
#include <cmath>
#include <vector>

namespace bessel {
namespace {
// Integration length in periods of the lowest pitch, and the YIN threshold
// below which a dip in the normalised difference counts as the period.
constexpr double periodsIntegrated = 2.5, threshold = 0.12, minimumRms = 1e-4, minimumClarity = 0.8;
}

std::uint32_t pitchWindowFrames(double sampleRate) {
    if (!std::isfinite(sampleRate) || sampleRate < 8000 || sampleRate > 768000) return 0;
    const double longest = sampleRate / pitchMinimumHz;
    return static_cast<std::uint32_t>(std::ceil(longest * (periodsIntegrated + 1))) + 2;
}

// YIN (de Cheveigne & Kawahara, 2002): squared difference against the signal
// delayed by tau, normalised by its running mean; the first clear dip is the
// period, refined by a parabola through its neighbours.
std::optional<PitchReading> detectPitch(std::span<const float> signal, double sampleRate) {
    const auto window = pitchWindowFrames(sampleRate);
    if (window == 0 || signal.size() < window) return std::nullopt;
    const float *x = signal.data() + (signal.size() - window);
    const auto longest = static_cast<std::uint32_t>(std::ceil(sampleRate / pitchMinimumHz));
    const auto shortest = static_cast<std::uint32_t>(std::floor(sampleRate / pitchMaximumHz));
    const std::uint32_t span = window - longest - 2;
    double mean = 0, energy = 0;
    for (std::uint32_t n = 0; n < window; ++n) mean += x[n];
    mean /= window;
    for (std::uint32_t n = 0; n < window; ++n) energy += (x[n] - mean) * (x[n] - mean);
    if (!std::isfinite(energy) || std::sqrt(energy / window) < minimumRms) return std::nullopt;
    std::vector<double> normalised(longest + 2);
    normalised[0] = 1;
    double running = 0;
    for (std::uint32_t tau = 1; tau <= longest + 1; ++tau) {
        double difference = 0;
        for (std::uint32_t n = 0; n < span; ++n) {
            const double d = static_cast<double>(x[n]) - x[n + tau];
            difference += d * d;
        }
        running += difference;
        normalised[tau] = running > 0 ? difference * tau / running : 1;
    }
    std::uint32_t found = 0;
    for (std::uint32_t tau = std::max(shortest, 2u); tau <= longest; ++tau)
        if (normalised[tau] < threshold) {
            while (tau + 1 <= longest && normalised[tau + 1] < normalised[tau]) ++tau;
            found = tau;
            break;
        }
    if (found == 0) return std::nullopt;
    const double a = normalised[found - 1], b = normalised[found], c = normalised[found + 1];
    const double curve = a - 2 * b + c;
    const double offset = curve > 0 ? .5 * (a - c) / curve : 0;
    const double period = found + std::min(1.0, std::max(-1.0, offset));
    const double clarity = 1 - std::max(0.0, b - (curve > 0 ? .25 * (a - c) * offset : 0));
    if (clarity < minimumClarity) return std::nullopt;
    return PitchReading{sampleRate / period, std::min(1.0, clarity)};
}

NoteReading noteOf(double hz, double a4) {
    static constexpr std::array<std::string_view, 12> names{"C", "C#", "D", "D#", "E", "F",
                                                            "F#", "G", "G#", "A", "A#", "B"};
    if (!std::isfinite(hz) || hz <= 0 || !std::isfinite(a4) || a4 <= 0) return {names[9], 4, 0};
    const double semitones = 12 * std::log2(hz / a4) + 69; // MIDI note number, fractional.
    const auto nearest = static_cast<long>(std::lround(semitones));
    const auto index = static_cast<std::size_t>(((nearest % 12) + 12) % 12);
    return {names[index], static_cast<int>(std::floor(static_cast<double>(nearest) / 12)) - 1,
            (semitones - static_cast<double>(nearest)) * 100};
}

} // namespace bessel

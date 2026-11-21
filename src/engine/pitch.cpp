#include "bessel/engine/pitch.hpp"

#include <algorithm>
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

void RealtimePitchTracker::prepare(double sampleRate) {
    rate_ = sampleRate;
    factor_ = std::max<std::uint32_t>(1, static_cast<std::uint32_t>(std::floor(sampleRate / realtimePitchRate)));
    decimatedRate_ = sampleRate / factor_;
    // Below 8 kHz (no window) the tracker hears nothing.
    if (pitchWindowFrames(decimatedRate_) == 0) { ring_.clear(); full_.clear(); window_.clear(); fullWindow_.clear(); hz_ = 0; heard_ = false; return; }
    ring_.assign(pitchWindowFrames(decimatedRate_) + 1, 0.f);
    window_.assign(ring_.size(), 0.f);
    full_.assign(ring_.size() * factor_, 0.f);
    fullWindow_.assign(full_.size(), 0.f);
    difference_.assign(static_cast<std::size_t>(std::ceil(decimatedRate_ / pitchMinimumHz)) + 3, 0.0);
    // Butterworth low pass at 0.4 x the decimated Nyquist (both stages the same).
    const double w = std::tan(3.14159265358979323846 * std::min(0.2 * decimatedRate_, 0.45 * sampleRate) / sampleRate);
    const double q = 0.70710678118654752, k = w * w, norm = 1 / (1 + w / q + k);
    b0_ = k * norm; b1_ = 2 * b0_; b2_ = b0_; a1_ = 2 * (k - 1) * norm; a2_ = (1 - w / q + k) * norm;
    clear();
}
void RealtimePitchTracker::clear() noexcept {
    z1a_ = z2a_ = z1b_ = z2b_ = 0;
    phase_ = since_ = filled_ = cursor_ = fullCursor_ = 0;
    std::fill(ring_.begin(), ring_.end(), 0.f);
    std::fill(full_.begin(), full_.end(), 0.f);
    hz_ = 0;
    heard_ = false;
}
void RealtimePitchTracker::push(float sample) noexcept {
    if (ring_.empty()) return;
    if (full_.empty()) return;
    full_[fullCursor_] = sample;
    fullCursor_ = (fullCursor_ + 1) % static_cast<std::uint32_t>(full_.size());
    // Transposed direct form II, two stages.
    double y = b0_ * sample + z1a_;
    z1a_ = b1_ * sample - a1_ * y + z2a_;
    z2a_ = b2_ * sample - a2_ * y;
    const double x2 = y;
    y = b0_ * x2 + z1b_;
    z1b_ = b1_ * x2 - a1_ * y + z2b_;
    z2b_ = b2_ * x2 - a2_ * y;
    if (std::abs(z1a_) < 1e-30) z1a_ = 0;
    if (std::abs(z1b_) < 1e-30) z1b_ = 0;
    if (++phase_ < factor_) return;
    phase_ = 0;
    ring_[cursor_] = static_cast<float>(y);
    cursor_ = (cursor_ + 1) % static_cast<std::uint32_t>(ring_.size());
    if (filled_ < ring_.size()) ++filled_;
    if (++since_ >= realtimePitchHop && filled_ == ring_.size()) {
        since_ = 0;
        analyse();
    }
}
// The same YIN as detectPitch, on the decimated ring, without allocating.
void RealtimePitchTracker::analyse() noexcept {
    const auto size = static_cast<std::uint32_t>(ring_.size());
    for (std::uint32_t n = 0; n < size; ++n) window_[n] = ring_[(cursor_ + n) % size];
    const float *x = window_.data();
    const auto window = size - 1;
    const auto longest = static_cast<std::uint32_t>(std::ceil(decimatedRate_ / pitchMinimumHz));
    const auto shortest = static_cast<std::uint32_t>(std::floor(decimatedRate_ / pitchMaximumHz));
    const std::uint32_t span = window - longest - 2;
    double mean = 0, energy = 0;
    for (std::uint32_t n = 0; n < window; ++n) mean += x[n];
    mean /= window;
    for (std::uint32_t n = 0; n < window; ++n) energy += (x[n] - mean) * (x[n] - mean);
    if (!std::isfinite(energy) || std::sqrt(energy / window) < minimumRms) { heard_ = false; return; }
    difference_[0] = 1;
    double running = 0;
    for (std::uint32_t tau = 1; tau <= longest + 1; ++tau) {
        double difference = 0;
        for (std::uint32_t n = 0; n < span; ++n) {
            const double d = static_cast<double>(x[n]) - x[n + tau];
            difference += d * d;
        }
        running += difference;
        difference_[tau] = running > 0 ? difference * tau / running : 1;
    }
    std::uint32_t found = 0;
    for (std::uint32_t tau = std::max(shortest, 2u); tau <= longest; ++tau)
        if (difference_[tau] < threshold) {
            while (tau + 1 <= longest && difference_[tau + 1] < difference_[tau]) ++tau;
            found = tau;
            break;
        }
    if (found == 0) { heard_ = false; return; }
    const double a = difference_[found - 1], b = difference_[found], c = difference_[found + 1];
    const double curve = a - 2 * b + c;
    const double offset = curve > 0 ? .5 * (a - c) / curve : 0;
    const double clarity = 1 - std::max(0.0, b - (curve > 0 ? .25 * (a - c) * offset : 0));
    if (clarity < minimumClarity) { heard_ = false; return; }
    // The fine period at the input rate: the difference at the lags around the coarse one.
    double period = (found + std::min(1.0, std::max(-1.0, offset))) * factor_;
    if (factor_ > 1) {
        const auto fullSize = static_cast<std::uint32_t>(full_.size());
        for (std::uint32_t n = 0; n < fullSize; ++n) fullWindow_[n] = full_[(fullCursor_ + n) % fullSize];
        const auto low = static_cast<std::uint32_t>(std::max(2.0, std::floor(period) - factor_ - 1));
        const auto high = static_cast<std::uint32_t>(std::ceil(period) + factor_ + 1);
        const auto length = std::min(span * factor_, realtimePitchRefineFrames); // Bounded at high rates.
        if (high + length < fullSize) {
            const auto at = [&](std::uint32_t lag) {
                double sum = 0;
                const float *y = fullWindow_.data() + (fullSize - length - high - 1);
                for (std::uint32_t n = 0; n < length; ++n) { const double d = static_cast<double>(y[n]) - y[n + lag]; sum += d * d; }
                return sum;
            };
            std::uint32_t best = low;
            double bestValue = at(low);
            for (std::uint32_t lag = low + 1; lag <= high; ++lag)
                if (const double v = at(lag); v < bestValue) { bestValue = v; best = lag; }
            if (best > low && best < high) {
                const double l = at(best - 1), r = at(best + 1), bend = l - 2 * bestValue + r;
                period = best + (bend > 0 ? .5 * (l - r) / bend : 0);
            }
        }
    }
    hz_ = rate_ / period;
    heard_ = true;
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

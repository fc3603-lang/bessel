#include "bessel/modules/cab.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace bessel {
namespace {
constexpr std::size_t blockSize = 64, fftSize = 128;
using Spectrum = std::array<std::complex<double>, fftSize>;

class Fourier {
  public:
    Fourier() {
        for (std::size_t k = 0; k < fftSize / 2; ++k) {
            const auto angle = -2 * std::numbers::pi * static_cast<double>(k) / fftSize;
            roots_[k] = {std::cos(angle), std::sin(angle)};
        }
    }
    void transform(Spectrum &a, bool inverse = false) const noexcept {
        for (std::size_t i = 1, j = 0; i < fftSize; ++i) {
            auto bit = fftSize >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap(a[i], a[j]);
        }
        for (std::size_t length = 2; length <= fftSize; length *= 2) {
            const auto half = length / 2;
            for (std::size_t start = 0; start < fftSize; start += length) {
                for (std::size_t k = 0; k < half; ++k) {
                    auto root = roots_[k * fftSize / length];
                    if (inverse) root = std::conj(root);
                    const auto even = a[start + k], odd = a[start + k + half] * root;
                    a[start + k] = even + odd;
                    a[start + k + half] = even - odd;
                }
            }
        }
        if (inverse) for (auto &v : a) v /= fftSize;
    }
  private:
    std::array<std::complex<double>, fftSize / 2> roots_{};
};

class Convolver {
  public:
    Convolver(const std::vector<float> &impulse, const Fourier &fft)
        : directLength_(std::min(blockSize, impulse.size())),
          coefficients_((impulse.size() - directLength_ + blockSize - 1) / blockSize),
          inputSpectra_(coefficients_.size()) {
        std::copy_n(impulse.begin(), directLength_, direct_.begin());
        for (std::size_t p = 0; p < coefficients_.size(); ++p) {
            for (std::size_t k = 0; k < blockSize; ++k) {
                auto index = blockSize + p * blockSize + k;
                if (index < impulse.size()) coefficients_[p][k] = impulse[index];
            }
            fft.transform(coefficients_[p]);
        }
    }
    float tick(float input, const Fourier &fft) noexcept {
        history_[position_] = input;
        double result = tail_[position_];
        for (std::size_t k = 0; k < directLength_; ++k)
            result += direct_[k] * history_[(position_ + blockSize - k) % blockSize];
        if (++position_ == blockSize) {
            position_ = 0;
            if (!coefficients_.empty()) completeBlock(fft);
        }
        return static_cast<float>(result);
    }
    void reset() noexcept {
        history_.fill(0); tail_.fill(0); overlap_.fill(0);
        for (auto &spectrum : inputSpectra_) spectrum.fill({});
        position_ = 0; spectrumCursor_ = 0;
    }
  private:
    void completeBlock(const Fourier &fft) noexcept {
        // The first FFT partition begins at IR tap 64. At completion of
        // input block t, its first output is due at the start of block t+1.
        // Compute that block now; no caller block-size dependent buffering.
        auto &input = inputSpectra_[spectrumCursor_];
        input.fill({});
        for (std::size_t k = 0; k < blockSize; ++k) input[k] = history_[k];
        fft.transform(input);
        Spectrum sum{};
        auto cursor = spectrumCursor_;
        for (std::size_t p = 0; p < coefficients_.size(); ++p) {
            for (std::size_t k = 0; k < fftSize; ++k)
                sum[k] += coefficients_[p][k] * inputSpectra_[cursor][k];
            cursor = cursor == 0 ? coefficients_.size() - 1 : cursor - 1;
        }
        fft.transform(sum, true);
        for (std::size_t k = 0; k < blockSize; ++k) {
            tail_[k] = sum[k].real() + overlap_[k];
            overlap_[k] = sum[k + blockSize].real();
        }
        spectrumCursor_ = (spectrumCursor_ + 1) % coefficients_.size();
    }
    std::array<double, blockSize> direct_{}, history_{}, tail_{}, overlap_{};
    std::size_t directLength_{}, position_{}, spectrumCursor_{};
    std::vector<Spectrum> coefficients_, inputSpectra_;
};

class CabProcessor final : public Processor {
  public:
    CabProcessor(std::uint32_t channels, const CabImpulse &impulse) {
        channels_.reserve(channels);
        for (std::uint32_t c = 0; c < channels; ++c)
            channels_.emplace_back(impulse.channels[impulse.channels.size() == 1 ? 0 : c], fft_);
    }
    void process(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs,
                 std::uint32_t frames) noexcept override {
        for (std::size_t c = 0; c < channels_.size(); ++c) {
            const auto *input = inputs[0].channels[c];
            auto *output = outputs[0].channels[c];
            for (std::uint32_t f = 0; f < frames; ++f) output[f] = channels_[c].tick(input[f], fft_);
        }
    }
    void reset() noexcept override { for (auto &channel : channels_) channel.reset(); }
  private:
    Fourier fft_;
    std::vector<Convolver> channels_;
};
} // namespace

CabImpulse normalizeCabImpulse(CabImpulse impulse) {
    double energy = 0;
    for (const auto &channel : impulse.channels) {
        double sum = 0;
        for (const float x : channel) sum += static_cast<double>(x) * x;
        energy = std::max(energy, sum);
    }
    // Taps scale with the sampling period, so the same response recorded at
    // twice the rate has half the energy per sample: measured as at 48 kHz.
    if (impulse.sampleRate > 0) energy *= impulse.sampleRate / cabReferenceRate;
    // Below this the file holds nothing to hear: it is left as it is rather
    // than raised to full level (and 1 / sqrt would overflow).
    if (!(energy > cabSilentEnergy)) return impulse;
    const auto gain = 1.0 / std::sqrt(energy);
    for (auto &channel : impulse.channels)
        for (auto &x : channel) x = static_cast<float>(x * gain);
    return impulse;
}

CabImpulse resampleCabImpulse(const CabImpulse &impulse, double sampleRate) {
    if (!std::isfinite(sampleRate) || sampleRate <= 0 || sampleRate > 768000 ||
        !std::isfinite(impulse.sampleRate) || impulse.sampleRate <= 0 || impulse.sampleRate > 768000)
        throw std::invalid_argument("invalid Cab IR sample rate");
    if (impulse.sampleRate == sampleRate) return impulse;
    // Kaiser-windowed sinc, 32 zero crossings a side, cut just below the lower
    // Nyquist. Samples of h(t) scale with the sampling period, so the taps are
    // multiplied by source/target rate to keep the frequency response.
    const double ratio = sampleRate / impulse.sampleRate;
    const double cutoff = std::min(1.0, ratio) * 0.97; // Relative to the source Nyquist.
    const double halfWidth = 32.0 / cutoff;            // In source samples.
    const double beta = 9.0;
    const auto bessel0 = [](double x) {
        double sum = 1, term = 1;
        for (int k = 1; k < 40; ++k) {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
        }
        return sum;
    };
    const double window0 = bessel0(beta);
    const double pi = 3.14159265358979323846;
    CabImpulse result;
    result.sampleRate = sampleRate;
    for (const auto &channel : impulse.channels) {
        // The kernel's ringing after the last sample is kept; anything it
        // would place before the first sample is dropped, so no delay is added.
        const auto frames = static_cast<std::uint64_t>(
            std::ceil((static_cast<double>(channel.size()) + halfWidth) * ratio));
        if (channel.empty() || frames == 0 || frames > cabMaximumFrames)
            throw std::invalid_argument("Cab IR is too long at this sample rate (limit 65536 samples)");
        std::vector<float> out(static_cast<std::size_t>(frames));
        for (std::size_t n = 0; n < out.size(); ++n) {
            const double centre = static_cast<double>(n) / ratio;
            const auto first = static_cast<std::ptrdiff_t>(std::ceil(centre - halfWidth));
            const auto last = static_cast<std::ptrdiff_t>(std::floor(centre + halfWidth));
            double sum = 0;
            for (auto k = std::max<std::ptrdiff_t>(first, 0);
                 k <= last && k < static_cast<std::ptrdiff_t>(channel.size()); ++k) {
                const double t = centre - static_cast<double>(k);
                const double x = pi * cutoff * t;
                const double sinc = std::abs(x) < 1e-9 ? 1.0 : std::sin(x) / x;
                const double u = t / halfWidth;
                sum += channel[static_cast<std::size_t>(k)] * cutoff * sinc *
                       bessel0(beta * std::sqrt(std::max(0.0, 1 - u * u))) / window0;
            }
            out[n] = static_cast<float>(sum / ratio);
        }
        result.channels.push_back(std::move(out));
    }
    return result;
}

std::uint64_t cabStateSamples(const NodeSpec &node, const CabImpulse &impulse) {
    if (impulse.channels.empty()) return 0;
    std::uint64_t bytes = sizeof(CabProcessor) + node.channels * sizeof(Convolver);
    for (std::uint32_t c = 0; c < node.channels; ++c) {
        const auto &channel = impulse.channels[impulse.channels.size() == 1 ? 0 : std::min<std::size_t>(c, impulse.channels.size()-1)];
        const auto count = channel.size() > blockSize ? (channel.size() - blockSize + blockSize - 1) / blockSize : 0;
        bytes += 2 * count * sizeof(Spectrum);
    }
    return (bytes + sizeof(float)-1) / sizeof(float);
}

ModuleDefinition makeCabModule(const NodeSpec &node, const ProcessSpec &spec, const CabImpulse &impulse) {
    if (!std::isfinite(spec.sampleRate) || spec.sampleRate <= 0 || spec.sampleRate > 768000 ||
        spec.maxBlockFrames == 0 || spec.maxBlockFrames > 1'048'576 ||
        spec.maxChannels == 0 || spec.maxChannels > 64 ||
        (node.channels != 1 && node.channels != 2) || node.channels > spec.maxChannels)
        throw std::invalid_argument("invalid Cab process specification");
    if (impulse.sampleRate != spec.sampleRate || impulse.channels.empty() ||
        impulse.channels.size() > 2 || (impulse.channels.size() == 2 && node.channels != 2))
        throw std::invalid_argument("Cab IR sample rate or channel layout mismatch");
    std::size_t longest = 0;
    for (const auto &channel : impulse.channels) {
        if (channel.empty() || channel.size() > 65536 ||
            !std::all_of(channel.begin(), channel.end(), [](float x) { return std::isfinite(x); }))
            throw std::invalid_argument("Cab IR must contain 1..65536 finite samples per channel");
        longest = std::max(longest, channel.size());
    }
    ModuleDescriptor descriptor;
    descriptor.inputs = {{"in", node.channels, PortKind::audio}};
    descriptor.outputs = {{"out", node.channels, PortKind::audio}};
    descriptor.tailFrames = static_cast<std::uint32_t>(longest - 1);
    return {std::move(descriptor), std::make_unique<CabProcessor>(node.channels, impulse)};
}
} // namespace bessel

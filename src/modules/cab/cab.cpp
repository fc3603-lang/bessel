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

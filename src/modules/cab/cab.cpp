#include "bessel/modules/cab.hpp"
#include "bessel/modules/effects.hpp"
#include "convolution.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace bessel {
namespace {
using namespace cabdsp;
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
class IrPlayerProcessor final : public Processor {
  public:
    IrPlayerProcessor(std::uint32_t channels, const CabImpulse &impulse)
        : channels_(channels), kernels_(static_cast<std::uint32_t>(impulse.channels.size())) {
        convolvers_.reserve(static_cast<std::size_t>(channels_) * kernels_);
        for (std::uint32_t c = 0; c < channels_; ++c)
            for (std::uint32_t k = 0; k < kernels_; ++k) convolvers_.emplace_back(impulse.channels[k], fft_);
        level_.snap(1);
    }
    void process(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs,
                 std::uint32_t frames) noexcept override {
        for (std::uint32_t f = 0; f < frames; ++f) {
            std::array<float, 2> x{};
            for (std::uint32_t c = 0; c < channels_; ++c) { x[c] = inputs[0].channels[c][f]; heard_ = heard_ || x[c] != 0; }
            // A changed choice crossfades from the kernels in use to the new ones.
            if (fade_ == 0 && pending_ != mode_) { from_ = mode_; mode_ = pending_; fade_ = irPlayerChannelFadeFrames; }
            const float t = fade_ ? 1 - static_cast<float>(fade_) / irPlayerChannelFadeFrames : 1;
            if (fade_) --fade_;
            const float gain = level_.next();
            for (std::uint32_t c = 0; c < channels_; ++c) {
                std::array<float, 2> heard{};
                for (std::uint32_t k = 0; k < kernels_; ++k) heard[k] = convolvers_[c * kernels_ + k].tick(x[c], fft_);
                const float now = heard[kernel(mode_, c)];
                const float y = t < 1 ? heard[kernel(from_, c)] + (now - heard[kernel(from_, c)]) * t : now;
                outputs[0].channels[c][f] = y * gain;
            }
        }
    }
    void reset() noexcept override {
        for (auto &convolver : convolvers_) convolver.reset();
        mode_ = from_ = pending_; fade_ = 0;
        level_.snap(level_.target);
        heard_ = false;
    }
    bool setParameter(std::string_view id, float value) noexcept override { return setParameterSmooth(id, value, 0); }
    bool setParameterSmooth(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (!std::isfinite(value)) return false;
        if (id == "channel") {
            if (value < 0 || value > 2 || std::trunc(value) != value) return false;
            pending_ = static_cast<int>(value);
            // A switch arrives with no smoothing: once heard it still crossfades; before (loading), at once.
            if (!heard_) { mode_ = from_ = pending_; fade_ = 0; }
            return true;
        }
        if (id == "level") {
            if (!(value >= -60 && value <= 12)) return false;
            const float gain = std::pow(10.f, value / 20);
            if (frames == 0) level_.snap(gain); else level_.set(gain, frames);
            return true;
        }
        return false;
    }

  private:
    struct Glide {
        float current{1}, target{1}, step{};
        std::uint32_t remaining{};
        void snap(float v) noexcept { current = target = v; remaining = 0; }
        void set(float v, std::uint32_t frames) noexcept {
            target = v; remaining = frames; step = (v - current) / static_cast<float>(frames);
        }
        float next() noexcept {
            if (remaining) { current += step; if (--remaining == 0) current = target; }
            return current;
        }
    };
    // Left 0, Right 1, Match 2.
    std::uint32_t kernel(int mode, std::uint32_t channel) const noexcept {
        if (kernels_ == 1) return 0;
        if (mode == 0) return 0;
        if (mode == 1) return 1;
        return channels_ == 2 ? channel : 0;
    }
    std::uint32_t channels_, kernels_;
    Fourier fft_;
    std::vector<Convolver> convolvers_;
    int mode_{2}, from_{2}, pending_{2};
    std::uint32_t fade_{};
    bool heard_{};
    Glide level_;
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
std::uint64_t irPlayerStateSamples(const NodeSpec &node, const CabImpulse &impulse) {
    if (impulse.channels.empty()) return 0;
    std::uint64_t bytes = sizeof(IrPlayerProcessor) + node.channels * impulse.channels.size() * sizeof(Convolver);
    for (const auto &channel : impulse.channels) {
        const auto count = channel.size() > blockSize ? (channel.size() - blockSize + blockSize - 1) / blockSize : 0;
        bytes += node.channels * 2 * count * sizeof(Spectrum);
    }
    return (bytes + sizeof(float) - 1) / sizeof(float);
}

ModuleDefinition makeIrPlayerModule(const NodeSpec &node, const ProcessSpec &spec, const CabImpulse &impulse) {
    if (!std::isfinite(spec.sampleRate) || spec.sampleRate <= 0 || spec.sampleRate > 768000 ||
        spec.maxBlockFrames == 0 || spec.maxBlockFrames > 1'048'576 || spec.maxChannels == 0 ||
        spec.maxChannels > 64 || (node.channels != 1 && node.channels != 2) || node.channels > spec.maxChannels)
        throw std::invalid_argument("invalid IR Player process specification");
    if (impulse.sampleRate != spec.sampleRate || impulse.channels.empty() || impulse.channels.size() > 2)
        throw std::invalid_argument("IR Player file sample rate or channel count mismatch");
    std::size_t longest = 0;
    for (const auto &channel : impulse.channels) {
        if (channel.empty() || channel.size() > cabMaximumFrames ||
            !std::all_of(channel.begin(), channel.end(), [](float x) { return std::isfinite(x); }))
            throw std::invalid_argument("IR Player file must contain 1..65536 finite samples per channel");
        longest = std::max(longest, channel.size());
    }
    ModuleDescriptor descriptor;
    descriptor.inputs = {{"in", node.channels, PortKind::audio}};
    descriptor.outputs = {{"out", node.channels, PortKind::audio}};
    descriptor.tailFrames = static_cast<std::uint32_t>(longest - 1);
    for (auto &definition : effectParameters("ir.player"))
        if (definition.id != "bypass") descriptor.parameters.push_back(std::move(definition));
    return {std::move(descriptor), std::make_unique<IrPlayerProcessor>(node.channels, impulse)};
}
} // namespace bessel

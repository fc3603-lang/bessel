#include "bessel/engine/rate_adapter.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace bessel {
namespace {
// Kaiser-windowed sinc, `zeroCrossings` a side at the lower of the two rates.
// The -6 dB point sits at `cutoff` of the lower Nyquist; with beta 7.5 the
// stopband (about -70 dB) starts at that Nyquist and the passband ends near
// 0.82 of it (18 kHz at 44.1 kHz).
constexpr double zeroCrossings = 24, cutoff = 0.91, beta = 7.5;
constexpr std::uint32_t phases = 256;
constexpr double pi = 3.14159265358979323846;

double bessel0(double x) {
    double sum = 1, term = 1;
    for (int k = 1; k < 40; ++k) {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
    }
    return sum;
}

struct Rates {
    std::uint64_t host{}, inner{};
};
Rates ratesOf(const ProcessSpec &host, double innerRate) {
    const auto whole = [](double rate) {
        return std::isfinite(rate) && rate >= 1 && rate <= 768000 && std::floor(rate) == rate;
    };
    if (!whole(host.sampleRate) || !whole(innerRate))
        throw std::invalid_argument("sample rate conversion needs whole-number sample rates");
    const Rates rates{static_cast<std::uint64_t>(host.sampleRate), static_cast<std::uint64_t>(innerRate)};
    if (rates.host > rates.inner * 16 || rates.inner > rates.host * 16)
        throw std::invalid_argument("model and processing sample rates are too far apart");
    return rates;
}

// One conversion direction: fractional-position interpolation of a stream at
// `from` Hz, read at positions that advance by from/to source samples.
struct Kernel {
    std::uint32_t half{};     // Taps each side, in source samples.
    std::vector<float> table; // (phases + 1) rows of 2 * half taps.
    Kernel(std::uint64_t from, std::uint64_t to) {
        const double relative = cutoff * std::min(1.0, static_cast<double>(to) / static_cast<double>(from));
        half = static_cast<std::uint32_t>(std::ceil(zeroCrossings / relative));
        const std::uint32_t taps = 2 * half;
        table.resize(static_cast<std::size_t>(phases + 1) * taps);
        const double window0 = bessel0(beta);
        for (std::uint32_t p = 0; p <= phases; ++p) {
            double sum = 0;
            auto *row = table.data() + static_cast<std::size_t>(p) * taps;
            for (std::uint32_t m = 0; m < taps; ++m) {
                // Tap m weighs the source sample (half - 1 - m) + fraction behind the read position.
                const double t = static_cast<double>(p) / phases + static_cast<double>(half) - 1 - static_cast<double>(m);
                const double x = pi * relative * t;
                const double u = t / static_cast<double>(half);
                const double value = std::abs(u) >= 1 ? 0.0
                    : relative * (std::abs(x) < 1e-9 ? 1.0 : std::sin(x) / x) *
                      bessel0(beta * std::sqrt(1 - u * u)) / window0;
                row[m] = static_cast<float>(value);
                sum += value;
            }
            for (std::uint32_t m = 0; m < taps; ++m) row[m] = static_cast<float>(row[m] / sum); // Unity at DC.
        }
    }
    // source points at the oldest of the 2 * half samples.
    float read(const float *source, double fraction) const noexcept {
        const double scaled = fraction * phases;
        auto p = static_cast<std::uint32_t>(scaled);
        if (p >= phases) p = phases - 1;
        const auto blend = static_cast<float>(scaled - p);
        const std::uint32_t taps = 2 * half;
        const float *a = table.data() + static_cast<std::size_t>(p) * taps, *b = a + taps;
        float first = 0, second = 0;
        for (std::uint32_t m = 0; m < taps; ++m) {
            first += source[m] * a[m];
            second += source[m] * b[m];
        }
        return first + blend * (second - first);
    }
};

struct Geometry {
    Rates rates;
    std::uint32_t innerBlock{}; // Most inner frames one host block can yield.
    std::uint32_t halfIn{}, halfOut{};
    std::uint32_t outDelay{};   // Host frames the return conversion reads behind.
    std::uint32_t keepOut{};    // Inner frames of history the return conversion keeps.
    std::uint32_t latency{};
};
Geometry geometryOf(const ProcessSpec &host, double innerRate) {
    Geometry g;
    g.rates = ratesOf(host, innerRate);
    const double up = static_cast<double>(g.rates.inner) / static_cast<double>(g.rates.host);
    g.innerBlock = static_cast<std::uint32_t>(std::ceil(host.maxBlockFrames * up)) + 2;
    const auto halfOf = [](std::uint64_t from, std::uint64_t to) {
        return static_cast<std::uint32_t>(std::ceil(
            zeroCrossings / (cutoff * std::min(1.0, static_cast<double>(to) / static_cast<double>(from)))));
    };
    g.halfIn = halfOf(g.rates.host, g.rates.inner);
    g.halfOut = halfOf(g.rates.inner, g.rates.host);
    // The return conversion may only read inner frames that already exist. The
    // forward conversion has produced at least (N - 1) * up of them after N
    // host frames, so reading (halfOut + 2) inner frames behind is always safe.
    g.outDelay = static_cast<std::uint32_t>(std::ceil((static_cast<double>(g.halfOut) + 2) / up)) + 1;
    g.keepOut = static_cast<std::uint32_t>(std::ceil(g.outDelay * up)) + g.halfOut + 4;
    g.latency = g.halfIn + g.outDelay;
    return g;
}

class RateAdapter final : public Processor {
  public:
    RateAdapter(std::uint32_t channels, const ProcessSpec &host, const Geometry &g,
                std::unique_ptr<Processor> inner)
        : g_(g), channels_(channels), hostBlock_(host.maxBlockFrames), toInner_(g.rates.host, g.rates.inner),
          toHost_(g.rates.inner, g.rates.host), inner_(std::move(inner)),
          inStride_(2 * g.halfIn + host.maxBlockFrames), outStride_(g.keepOut + g.innerBlock),
          inHistory_(static_cast<std::size_t>(channels) * inStride_),
          innerInput_(static_cast<std::size_t>(channels) * g.innerBlock),
          outHistory_(static_cast<std::size_t>(channels) * outStride_),
          innerIn_(channels), innerOut_(channels) {
        for (std::uint32_t c = 0; c < channels_; ++c) {
            innerIn_[c] = innerInput_.data() + static_cast<std::size_t>(c) * g_.innerBlock;
            innerOut_[c] = outHistory_.data() + static_cast<std::size_t>(c) * outStride_ + g_.keepOut;
        }
        rewind();
    }
    void process(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs,
                 std::uint32_t frames) noexcept override {
        if (outputs.empty()) return;
        for (std::uint32_t at = 0; at < frames;) {
            const auto n = std::min(hostBlock_, frames - at);
            block(inputs, outputs, at, n);
            at += n;
        }
    }
    void setTempo(double beatsPerMinute) noexcept override { inner_->setTempo(beatsPerMinute); }
    void reset() noexcept override {
        std::fill(inHistory_.begin(), inHistory_.end(), 0.f);
        std::fill(innerInput_.begin(), innerInput_.end(), 0.f);
        std::fill(outHistory_.begin(), outHistory_.end(), 0.f);
        rewind();
        inner_->reset();
    }
    bool setParameter(std::string_view id, float value) noexcept override {
        return inner_->setParameter(id, value);
    }
    bool setParameterSmooth(std::string_view id, float value, std::uint32_t ramp) noexcept override {
        // The ramp is counted in the inner module's own frames.
        const auto scaled = static_cast<std::uint64_t>(ramp) * g_.rates.inner / g_.rates.host;
        return inner_->setParameterSmooth(id, value, static_cast<std::uint32_t>(std::min<std::uint64_t>(scaled, 0xffffffffu)));
    }

  private:
    void rewind() noexcept {
        inWhole_ = 0;
        inPart_ = 0;
        // Host frame i reads the inner stream at (i - outDelay) * inner / host.
        const auto start = -static_cast<std::int64_t>(g_.outDelay) * static_cast<std::int64_t>(g_.rates.inner);
        const auto den = static_cast<std::int64_t>(g_.rates.host);
        outWhole_ = start / den;
        outPart_ = start % den;
        if (outPart_ < 0) { outPart_ += den; --outWhole_; }
    }
    void block(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs,
               std::uint32_t at, std::uint32_t n) noexcept {
        // Stage every input channel before any output is written (in-place safe).
        for (std::uint32_t c = 0; c < channels_; ++c) {
            auto *history = inHistory_.data() + static_cast<std::size_t>(c) * inStride_ + 2 * g_.halfIn;
            const auto *source = inputs.empty() || c >= inputs[0].channels.size() ? nullptr : inputs[0].channels[c];
            if (source) std::copy_n(source + at, n, history);
            else std::fill_n(history, n, 0.f);
        }
        // Host -> inner. inWhole_ is the newest host frame an inner frame needs,
        // counted from the start of this block.
        std::uint32_t made = 0;
        auto whole = inWhole_;
        auto part = inPart_;
        while (whole < static_cast<std::int64_t>(n) && made < g_.innerBlock) {
            const double fraction = static_cast<double>(part) / static_cast<double>(g_.rates.inner);
            for (std::uint32_t c = 0; c < channels_; ++c)
                innerInput_[static_cast<std::size_t>(c) * g_.innerBlock + made] = toInner_.read(
                    inHistory_.data() + static_cast<std::size_t>(c) * inStride_ + whole + 1, fraction);
            ++made;
            part += static_cast<std::int64_t>(g_.rates.host);
            whole += part / static_cast<std::int64_t>(g_.rates.inner);
            part %= static_cast<std::int64_t>(g_.rates.inner);
        }
        // innerBlock always leaves room; the clamp only keeps reads in range.
        inWhole_ = std::max<std::int64_t>(0, whole - static_cast<std::int64_t>(n));
        inPart_ = part;
        for (std::uint32_t c = 0; c < channels_; ++c) {
            auto *history = inHistory_.data() + static_cast<std::size_t>(c) * inStride_;
            std::memmove(history, history + n, 2 * g_.halfIn * sizeof(float));
        }
        if (made != 0) {
            const ConstAudioPort in{std::span<const float *const>(innerIn_.data(), channels_)};
            const AudioPort out{std::span<float *const>(innerOut_.data(), channels_)};
            inner_->process({&in, 1}, {&out, 1}, made);
        }
        // Inner -> host: exactly n frames. outWhole_ counts from the first
        // inner frame made in this block.
        for (std::uint32_t i = 0; i < n; ++i) {
            const auto first = outWhole_ - static_cast<std::int64_t>(g_.halfOut) + 1 +
                               static_cast<std::int64_t>(g_.keepOut);
            const bool available = first >= 0 &&
                first + 2 * static_cast<std::int64_t>(g_.halfOut) <= static_cast<std::int64_t>(g_.keepOut + made);
            const double fraction = static_cast<double>(outPart_) / static_cast<double>(g_.rates.host);
            for (std::uint32_t c = 0; c < channels_; ++c)
                outputs[0].channels[c][at + i] = available
                    ? toHost_.read(outHistory_.data() + static_cast<std::size_t>(c) * outStride_ + first, fraction)
                    : 0.f;
            outPart_ += static_cast<std::int64_t>(g_.rates.inner);
            outWhole_ += outPart_ / static_cast<std::int64_t>(g_.rates.host);
            outPart_ %= static_cast<std::int64_t>(g_.rates.host);
        }
        outWhole_ -= static_cast<std::int64_t>(made);
        for (std::uint32_t c = 0; c < channels_; ++c) {
            auto *history = outHistory_.data() + static_cast<std::size_t>(c) * outStride_;
            std::memmove(history, history + made, g_.keepOut * sizeof(float));
        }
    }

    Geometry g_;
    std::uint32_t channels_, hostBlock_;
    Kernel toInner_, toHost_;
    std::unique_ptr<Processor> inner_;
    std::uint32_t inStride_, outStride_;
    std::vector<float> inHistory_, innerInput_, outHistory_;
    std::vector<const float *> innerIn_;
    std::vector<float *> innerOut_;
    std::int64_t inWhole_{}, inPart_{}, outWhole_{}, outPart_{};
};
} // namespace

bool needsRateAdapter(const ProcessSpec &host, double innerRate) {
    if (host.sampleRate == innerRate) return false;
    (void)ratesOf(host, innerRate);
    return true;
}

ProcessSpec rateAdaptedSpec(const ProcessSpec &host, double innerRate) {
    if (!needsRateAdapter(host, innerRate)) return host;
    return {innerRate, geometryOf(host, innerRate).innerBlock, host.maxChannels};
}

std::uint32_t rateAdapterLatencyFrames(const ProcessSpec &host, double innerRate) {
    return needsRateAdapter(host, innerRate) ? geometryOf(host, innerRate).latency : 0;
}

std::uint64_t rateAdapterStateSamples(std::uint32_t channels, const ProcessSpec &host, double innerRate) {
    if (!needsRateAdapter(host, innerRate)) return 0;
    const auto g = geometryOf(host, innerRate);
    return static_cast<std::uint64_t>(channels) *
               (2ull * g.halfIn + host.maxBlockFrames + g.innerBlock + g.keepOut + g.innerBlock) +
           (phases + 1ull) * 2 * (g.halfIn + g.halfOut);
}

ModuleDefinition makeRateAdaptedModule(std::uint32_t channels, const ProcessSpec &host, double innerRate,
                                       const std::function<ModuleDefinition(const ProcessSpec &)> &make) {
    if (!needsRateAdapter(host, innerRate)) return make(host);
    if (channels == 0 || channels > 64 || host.maxBlockFrames == 0 || host.maxBlockFrames > 1'048'576)
        throw std::invalid_argument("invalid sample rate conversion capacity");
    const auto g = geometryOf(host, innerRate);
    auto inner = make(rateAdaptedSpec(host, innerRate));
    const auto &d = inner.descriptor;
    if (!inner.processor || d.inputs.size() != 1 || d.outputs.size() != 1 ||
        d.inputs[0].channels != channels || d.outputs[0].channels != channels)
        throw std::invalid_argument("sample rate conversion needs one input and one output of equal width");
    // Durations declared in inner frames are restated in host frames.
    const auto toHost = [&](std::uint32_t frames) {
        return static_cast<std::uint32_t>(std::min<std::uint64_t>(0xffffffffu,
            (static_cast<std::uint64_t>(frames) * g.rates.host + g.rates.inner - 1) / g.rates.inner));
    };
    ModuleDescriptor descriptor = d;
    descriptor.latencyFrames = toHost(d.latencyFrames) + g.latency;
    descriptor.tailFrames = toHost(d.tailFrames) + (d.tailFrames ? 2 * (g.halfIn + g.outDelay) : 0);
    descriptor.warmupFrames = toHost(d.warmupFrames);
    return {std::move(descriptor),
            std::make_unique<RateAdapter>(channels, host, g, std::move(inner.processor))};
}

} // namespace bessel

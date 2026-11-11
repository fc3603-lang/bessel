#include "bessel/modules/effects.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace bessel {
namespace {
constexpr std::uint32_t bypassFrames = 64;
constexpr std::size_t maxChannels = 2;

// Linear parameter ramp driven by the engine's smoothing frame count.
struct Ramp {
    float current{}, target{}, step{};
    std::uint32_t remaining{};
    void snap(float value) noexcept { current = target = value; remaining = 0; }
    void set(float value, std::uint32_t frames) noexcept {
        if (frames && value == target) return; // A repeated target must not restart the ramp.
        target = value;
        if (!frames) { current = value; remaining = 0; return; }
        step = (value - current) / static_cast<float>(frames);
        remaining = frames;
    }
    float next() noexcept {
        if (remaining) {
            current += step;
            if (--remaining == 0) current = target;
        }
        return current;
    }
    void advance(std::uint32_t frames) noexcept {
        if (frames >= remaining) { current = target; remaining = 0; }
        else { current += step * static_cast<float>(frames); remaining -= frames; }
    }
    bool moving() const noexcept { return remaining != 0; }
};

// Shared bypass handling: the effect always renders (so its history stays
// current) and the output crossfades between dry and wet over 64 frames.
class Effect : public Processor {
  public:
    Effect(const NodeSpec &node, const ProcessSpec &spec)
        : channels_(node.channels), dry_(static_cast<std::size_t>(node.channels) * spec.maxBlockFrames) {
        wet_.snap(1);
    }
    void process(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs,
                 std::uint32_t frames) noexcept final {
        if (outputs.empty() || inputs.empty()) return;
        const auto block = static_cast<std::uint32_t>(dry_.size() / channels_);
        for (std::uint32_t done = 0; done < frames;) {
            const auto count = std::min(block, frames - done);
            std::array<const float *, maxChannels> in{};
            std::array<float *, maxChannels> out{};
            for (std::size_t c = 0; c < channels_; ++c) {
                // The engine may hand over the same buffer as input and output.
                std::copy_n(inputs[0].channels[c] + done, count, dry_.data() + c * block);
                in[c] = dry_.data() + c * block;
                out[c] = outputs[0].channels[c] + done;
            }
            render(in.data(), out.data(), count);
            if (wet_.moving() || wet_.current != 1) {
                for (std::uint32_t f = 0; f < count; ++f) {
                    const auto amount = wet_.next();
                    for (std::size_t c = 0; c < channels_; ++c)
                        out[c][f] = in[c][f] + (out[c][f] - in[c][f]) * amount;
                }
            }
            done += count;
        }
    }
    void reset() noexcept final {
        wet_.snap(wet_.target);
        clear();
    }
    bool setParameter(std::string_view id, float value) noexcept final {
        return setParameterSmooth(id, value, 0);
    }
    bool setParameterSmooth(std::string_view id, float value, std::uint32_t frames) noexcept final {
        if (!std::isfinite(value)) return false;
        if (id == "bypass") {
            if (value != 0 && value != 1) return false;
            wet_.set(value != 0 ? 0.f : 1.f, bypassFrames);
            return true;
        }
        return set(id, value, frames);
    }

  protected:
    // in never aliases out. Must write every output sample.
    virtual void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept = 0;
    virtual bool set(std::string_view id, float value, std::uint32_t frames) noexcept = 0;
    virtual void clear() noexcept = 0;
    const std::size_t channels_;

  private:
    std::vector<float> dry_;
    Ramp wet_;
};

bool inside(float value, float minimum, float maximum) { return value >= minimum && value <= maximum; }

// ---------------------------------------------------------------- eq.three_band
// RBJ Audio EQ Cookbook biquads: low shelf, peaking mid, high shelf in series.
struct Biquad {
    double b0{1}, b1{}, b2{}, a1{}, a2{};
    std::array<double, maxChannels> z1{}, z2{};
    float tick(float x, std::size_t channel) noexcept {
        // Transposed direct form II.
        const double y = b0 * x + z1[channel];
        z1[channel] = b1 * x - a1 * y + z2[channel];
        z2[channel] = b2 * x - a2 * y;
        return static_cast<float>(y);
    }
    void clear() noexcept { z1 = {}; z2 = {}; }
    void normalise(double nb0, double nb1, double nb2, double a0, double na1, double na2) noexcept {
        b0 = nb0 / a0; b1 = nb1 / a0; b2 = nb2 / a0; a1 = na1 / a0; a2 = na2 / a0;
    }
    void peaking(double rate, double hz, double q, double db) noexcept {
        const double a = std::pow(10.0, db / 40.0), w = 2 * std::numbers::pi * hz / rate;
        const double alpha = std::sin(w) / (2 * q), c = std::cos(w);
        normalise(1 + alpha * a, -2 * c, 1 - alpha * a, 1 + alpha / a, -2 * c, 1 - alpha / a);
    }
    void shelf(double rate, double hz, double db, bool high) noexcept {
        const double a = std::pow(10.0, db / 40.0), w = 2 * std::numbers::pi * hz / rate;
        const double c = std::cos(w), alpha = std::sin(w) / 2 * std::numbers::sqrt2; // Slope 1.
        const double root = 2 * std::sqrt(a) * alpha, s = high ? -1.0 : 1.0;
        normalise(a * ((a + 1) - s * (a - 1) * c + root), s * 2 * a * ((a - 1) - s * (a + 1) * c),
                  a * ((a + 1) - s * (a - 1) * c - root), (a + 1) + s * (a - 1) * c + root,
                  -s * 2 * ((a - 1) + s * (a + 1) * c), (a + 1) + s * (a - 1) * c - root);
    }
};
class ThreeBandEq final : public Effect {
  public:
    ThreeBandEq(const NodeSpec &node, const ProcessSpec &spec) : Effect(node, spec), rate_(spec.sampleRate) {
        low_.snap(0); mid_.snap(0); high_.snap(0); midHz_.snap(800);
        design();
    }

  private:
    static constexpr std::uint32_t chunk = 16; // Coefficient update interval while ramping.
    void design() noexcept {
        // Keep the mid band below Nyquist at any supported rate.
        const double hz = std::min<double>(midHz_.current, rate_ * 0.45);
        lowBand_.shelf(rate_, eqLowShelfHz, low_.current, false);
        midBand_.peaking(rate_, hz, eqMidQ, mid_.current);
        highBand_.shelf(rate_, std::min(eqHighShelfHz, rate_ * 0.45), high_.current, true);
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        for (std::uint32_t done = 0; done < frames;) {
            const auto count = std::min(chunk, frames - done);
            if (low_.moving() || mid_.moving() || high_.moving() || midHz_.moving()) {
                low_.advance(count); mid_.advance(count); high_.advance(count); midHz_.advance(count);
                design();
            }
            for (std::size_t c = 0; c < channels_; ++c)
                for (std::uint32_t f = done; f < done + count; ++f)
                    out[c][f] = highBand_.tick(midBand_.tick(lowBand_.tick(in[c][f], c), c), c);
            done += count;
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        Ramp *ramp = id == "low" ? &low_ : id == "mid" ? &mid_ : id == "high" ? &high_ : nullptr;
        if (ramp) {
            if (!inside(value, -15, 15)) return false;
            ramp->set(value, frames);
        } else if (id == "mid_freq") {
            if (!inside(value, 200, 5000)) return false;
            midHz_.set(value, frames);
        } else return false;
        if (!frames) design();
        return true;
    }
    void clear() noexcept override {
        low_.snap(low_.target); mid_.snap(mid_.target); high_.snap(high_.target);
        midHz_.snap(midHz_.target);
        lowBand_.clear(); midBand_.clear(); highBand_.clear();
        design();
    }
    double rate_;
    Ramp low_, mid_, high_, midHz_;
    Biquad lowBand_, midBand_, highBand_;
};

// ---------------------------------------------------------------- delay.digital
// out = in + mix * delayed; the line stores in + feedback * delayed. A time
// change crossfades from the old tap to the new one instead of sliding pitch.
std::uint32_t delayLineFrames(const ProcessSpec &spec) {
    return static_cast<std::uint32_t>(std::ceil(delayMaximumMs * spec.sampleRate / 1000.0)) + 1;
}
class DigitalDelay final : public Effect {
  public:
    DigitalDelay(const NodeSpec &node, const ProcessSpec &spec)
        : Effect(node, spec), rate_(spec.sampleRate), length_(delayLineFrames(spec)),
          line_(static_cast<std::size_t>(node.channels) * length_) {
        feedback_.snap(.35f); mix_.snap(.3f);
        tap_ = pending_ = framesFor(350);
    }

  private:
    std::uint32_t framesFor(float ms) const noexcept {
        const auto frames = static_cast<std::uint32_t>(std::lround(ms * rate_ / 1000.0));
        return std::clamp<std::uint32_t>(frames, 1, length_ - 1);
    }
    float read(std::size_t channel, std::uint32_t delay) const noexcept {
        return line_[channel * length_ + (cursor_ + length_ - delay) % length_];
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        untouched_ = false;
        for (std::uint32_t f = 0; f < frames; ++f) {
            if (!fade_ && pending_ != tap_) { next_ = pending_; fade_ = delayCrossfadeFrames; }
            const float blend = fade_ ? 1.f - static_cast<float>(fade_) / delayCrossfadeFrames : 0.f;
            const float feedback = feedback_.next(), mix = mix_.next();
            for (std::size_t c = 0; c < channels_; ++c) {
                float delayed = read(c, tap_);
                if (fade_) delayed += (read(c, next_) - delayed) * blend;
                const float x = in[c][f];
                line_[c * length_ + cursor_] = x + delayed * feedback;
                out[c][f] = x + delayed * mix;
            }
            if (fade_ && --fade_ == 0) tap_ = next_;
            if (++cursor_ == length_) cursor_ = 0;
        }
    }
    bool set(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (id == "time") {
            if (!inside(value, 1, static_cast<float>(delayMaximumMs))) return false;
            pending_ = framesFor(value);
            if (untouched_) tap_ = pending_; // Before any audio there is nothing to crossfade.
            return true;
        }
        if (id == "feedback") { if (!inside(value, 0, .95f)) return false; feedback_.set(value, frames); return true; }
        if (id == "mix") { if (!inside(value, 0, 1)) return false; mix_.set(value, frames); return true; }
        return false;
    }
    void clear() noexcept override {
        std::fill(line_.begin(), line_.end(), 0.f);
        cursor_ = 0; fade_ = 0; tap_ = pending_; untouched_ = true;
        feedback_.snap(feedback_.target); mix_.snap(mix_.target);
    }
    double rate_;
    std::uint32_t length_;
    std::vector<float> line_;
    std::uint32_t cursor_{}, tap_{}, next_{}, pending_{}, fade_{};
    bool untouched_{true}; // Until audio has passed, a time change applies at once.
    Ramp feedback_, mix_;
};

// ---------------------------------------------------------------- dynamics.gate
// Channel-linked peak detector with a 10 ms envelope decay, hold, then
// one-pole attack/release smoothing of the gate gain.
class NoiseGate final : public Effect {
  public:
    NoiseGate(const NodeSpec &node, const ProcessSpec &spec) : Effect(node, spec), rate_(spec.sampleRate) {
        decay_ = static_cast<float>(std::exp(-1.0 / (0.010 * rate_)));
        configure();
    }

  private:
    float coefficient(float ms) const noexcept {
        return 1.f - static_cast<float>(std::exp(-1.0 / (std::max(ms, .01f) * 0.001 * rate_)));
    }
    void configure() noexcept {
        threshold_ = std::pow(10.f, thresholdDb_ / 20.f);
        attack_ = coefficient(attackMs_);
        release_ = coefficient(releaseMs_);
        holdFrames_ = static_cast<std::uint32_t>(std::lround(holdMs_ * 0.001 * rate_));
    }
    void render(const float *const *in, float *const *out, std::uint32_t frames) noexcept override {
        for (std::uint32_t f = 0; f < frames; ++f) {
            float peak = 0;
            for (std::size_t c = 0; c < channels_; ++c) peak = std::max(peak, std::abs(in[c][f]));
            envelope_ = std::max(peak, envelope_ * decay_);
            if (envelope_ >= threshold_) { open_ = true; hold_ = holdFrames_; }
            else if (hold_) --hold_;
            else open_ = false;
            const float target = open_ ? 1.f : 0.f;
            gain_ += (target - gain_) * (target > gain_ ? attack_ : release_);
            for (std::size_t c = 0; c < channels_; ++c) out[c][f] = in[c][f] * gain_;
        }
    }
    bool set(std::string_view id, float value, std::uint32_t) noexcept override {
        if (id == "threshold") { if (!inside(value, -90, 0)) return false; thresholdDb_ = value; }
        else if (id == "attack") { if (!inside(value, .1f, 50)) return false; attackMs_ = value; }
        else if (id == "hold") { if (!inside(value, 0, 500)) return false; holdMs_ = value; }
        else if (id == "release") { if (!inside(value, 5, 1000)) return false; releaseMs_ = value; }
        else return false;
        configure();
        return true;
    }
    void clear() noexcept override { envelope_ = 0; gain_ = 0; hold_ = 0; open_ = false; }
    double rate_;
    float thresholdDb_{-55}, attackMs_{1}, holdMs_{50}, releaseMs_{120};
    float threshold_{}, attack_{}, release_{}, decay_{}, envelope_{}, gain_{};
    std::uint32_t holdFrames_{}, hold_{};
    bool open_{};
};

constexpr std::array<EffectTypeInfo, 3> types{{{"dynamics.gate", "Noise Gate", "Dynamics"},
                                               {"eq.three_band", "3-Band EQ", "EQ"},
                                               {"delay.digital", "Digital Delay", "Delay"}}};

template <class T> void add(ModuleRegistry &registry, const char *typeId, std::uint32_t tailSeconds,
                           ModuleStateEstimator estimator = {}) {
    registry.add(typeId, [typeId, tailSeconds](const NodeSpec &node, const ProcessSpec &spec) {
        if (node.channels != 1 && node.channels != 2)
            throw std::invalid_argument("effects require one or two channels");
        ModuleDescriptor descriptor;
        descriptor.inputs = {{"in", node.channels, PortKind::audio}};
        descriptor.outputs = {{"out", node.channels, PortKind::audio}};
        descriptor.parameters = effectParameters(typeId);
        descriptor.tailFrames = static_cast<std::uint32_t>(
            std::min(1'000'000.0, tailSeconds * spec.sampleRate));
        return ModuleDefinition{std::move(descriptor), std::make_unique<T>(node, spec)};
    }, std::move(estimator));
}
} // namespace

std::span<const EffectTypeInfo> effectTypes() { return types; }

std::vector<ParameterDefinition> effectParameters(std::string_view typeId) {
    // {id, unit, minimum, maximum, default, schemaVersion, smoothingFrames, discrete}
    const ParameterDefinition bypass{"bypass", "boolean", 0, 1, 0, 1, 0, true};
    if (typeId == "dynamics.gate")
        return {{"threshold", "dB", -90, 0, -55, 1, 0, false}, {"attack", "ms", .1f, 50, 1, 1, 0, false},
                {"hold", "ms", 0, 500, 50, 1, 0, false}, {"release", "ms", 5, 1000, 120, 1, 0, false},
                bypass};
    if (typeId == "eq.three_band")
        return {{"low", "dB", -15, 15, 0, 1, 64, false}, {"mid", "dB", -15, 15, 0, 1, 64, false},
                {"mid_freq", "Hz", 200, 5000, 800, 1, 64, false},
                {"high", "dB", -15, 15, 0, 1, 64, false}, bypass};
    if (typeId == "delay.digital")
        return {{"time", "ms", 1, static_cast<float>(delayMaximumMs), 350, 1, 0, false},
                {"feedback", "ratio", 0, .95f, .35f, 1, 64, false},
                {"mix", "ratio", 0, 1, .3f, 1, 64, false}, bypass};
    return {};
}

void registerEffects(ModuleRegistry &registry) {
    add<NoiseGate>(registry, "dynamics.gate", 0);
    add<ThreeBandEq>(registry, "eq.three_band", 0);
    add<DigitalDelay>(registry, "delay.digital", 10, [](const NodeSpec &node, const ProcessSpec &spec) {
        return static_cast<std::uint64_t>(node.channels) * delayLineFrames(spec);
    });
}

} // namespace bessel

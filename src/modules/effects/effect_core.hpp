#pragma once
// Building blocks shared by the effect modules (effects.cpp) and the amp head topologies
// (amp_topologies.cpp): parameter ramps, the bypass-crossfading Effect base, RBJ biquads.
// Internal to src/modules.
#include "bessel/engine/engine.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <span>
#include <string_view>
#include <vector>

namespace bessel::fx {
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
    // From where it is now to value over frames, even toward the same target (so ramps
    // started together end together).
    void restart(float value, std::uint32_t frames) noexcept {
        target = value;
        if (!frames) { current = value; remaining = 0; return; }
        step = (value - current) / static_cast<float>(frames);
        remaining = frames;
    }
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

inline bool inside(float value, float minimum, float maximum) { return value >= minimum && value <= maximum; }

// ---------------------------------------------------------------- biquads (eq.parametric, filters)
// RBJ Audio EQ Cookbook biquads: low shelf, peaking mid, high shelf in series.
struct Biquad {
    double b0{1}, b1{}, b2{}, a1{}, a2{};
    std::array<double, maxChannels> z1{}, z2{};
    float tick(float x, std::size_t channel) noexcept {
        // Transposed direct form II.
        const double y = b0 * x + z1[channel];
        z1[channel] = b1 * x - a1 * y + z2[channel];
        z2[channel] = b2 * x - a2 * y;
        if (std::abs(z1[channel]) < 1e-30) z1[channel] = 0; // No subnormals once the input is silent.
        if (std::abs(z2[channel]) < 1e-30) z2[channel] = 0;
        return static_cast<float>(y);
    }
    void clear() noexcept { z1 = {}; z2 = {}; }
    void normalise(double nb0, double nb1, double nb2, double a0, double na1, double na2) noexcept {
        b0 = nb0 / a0; b1 = nb1 / a0; b2 = nb2 / a0; a1 = na1 / a0; a2 = na2 / a0;
    }
    void lowpass(double rate, double hz, double q) noexcept {
        const double w = 2 * std::numbers::pi * hz / rate, alpha = std::sin(w) / (2 * q), c = std::cos(w);
        normalise((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + alpha, -2 * c, 1 - alpha);
    }
    void highpass(double rate, double hz, double q) noexcept {
        const double w = 2 * std::numbers::pi * hz / rate, alpha = std::sin(w) / (2 * q), c = std::cos(w);
        normalise((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + alpha, -2 * c, 1 - alpha);
    }
    void bandpass(double rate, double hz, double q) noexcept { // 0 dB at the centre.
        const double w = 2 * std::numbers::pi * hz / rate, alpha = std::sin(w) / (2 * q), c = std::cos(w);
        normalise(alpha, 0, -alpha, 1 + alpha, -2 * c, 1 - alpha);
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

// 10^(db / 20); defined once (effects.cpp).
float dbToGain(float db) noexcept;
} // namespace bessel::fx

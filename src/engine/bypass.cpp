#include "bessel/engine/bypass.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace bessel {
namespace {
class Bypassable final : public Processor {
  public:
    Bypassable(std::uint32_t channels, std::uint32_t block, std::uint32_t latency,
               std::unique_ptr<Processor> inner)
        : channels_(channels), block_(block), latency_(latency), inner_(std::move(inner)),
          dry_(static_cast<std::size_t>(channels) * block),
          line_(static_cast<std::size_t>(channels) * latency), in_(channels), out_(channels) {}
    void process(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs,
                 std::uint32_t frames) noexcept override {
        if (outputs.empty()) return;
        for (std::uint32_t done = 0; done < frames;) {
            const auto count = std::min(block_, frames - done);
            // The dry signal is taken first: outputs may alias inputs.
            const auto start = at_;
            for (std::uint32_t c = 0; c < channels_; ++c) {
                const auto *source = inputs.empty() || c >= inputs[0].channels.size() ? nullptr : inputs[0].channels[c];
                auto *dry = dry_.data() + static_cast<std::size_t>(c) * block_;
                in_[c] = source ? source + done : nullptr;
                out_[c] = outputs[0].channels[c] + done;
                if (latency_ == 0) {
                    if (source) std::copy_n(source + done, count, dry);
                    else std::fill_n(dry, count, 0.f);
                    continue;
                }
                auto *line = line_.data() + static_cast<std::size_t>(c) * latency_;
                auto position = start;
                for (std::uint32_t f = 0; f < count; ++f) {
                    dry[f] = line[position];
                    line[position] = source ? source[done + f] : 0.f;
                    if (++position == latency_) position = 0;
                }
                if (c + 1 == channels_) at_ = position;
            }
            const ConstAudioPort in{std::span<const float *const>(in_.data(), inputs.empty() ? 0 : channels_)};
            const AudioPort out{std::span<float *const>(out_.data(), channels_)};
            inner_->process({&in, inputs.empty() ? std::size_t{0} : std::size_t{1}}, {&out, 1}, count);
            if (remaining_ != 0 || wet_ != 1) {
                auto wet = wet_;
                auto remaining = remaining_;
                for (std::uint32_t f = 0; f < count; ++f) {
                    if (remaining != 0) { wet += step_; if (--remaining == 0) wet = target_; }
                    for (std::uint32_t c = 0; c < channels_; ++c) {
                        const auto dry = dry_[static_cast<std::size_t>(c) * block_ + f];
                        out_[c][f] = dry + (out_[c][f] - dry) * wet;
                    }
                }
                wet_ = wet;
                remaining_ = remaining;
            }
            done += count;
        }
    }
    void setTempo(double beatsPerMinute) noexcept override { inner_->setTempo(beatsPerMinute); }
    void reset() noexcept override {
        std::fill(line_.begin(), line_.end(), 0.f);
        at_ = 0;
        wet_ = target_;
        remaining_ = 0;
        inner_->reset();
    }
    bool setParameter(std::string_view id, float value) noexcept override {
        return setParameterSmooth(id, value, 0);
    }
    bool setParameterSmooth(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (id != "bypass") return inner_->setParameterSmooth(id, value, frames);
        if (value != 0 && value != 1) return false;
        target_ = value != 0 ? 0.f : 1.f;
        remaining_ = target_ == wet_ ? 0 : bypassFadeFrames;
        step_ = remaining_ ? (target_ - wet_) / static_cast<float>(remaining_) : 0.f;
        return true;
    }

  private:
    std::uint32_t channels_, block_, latency_;
    std::unique_ptr<Processor> inner_;
    std::vector<float> dry_, line_;
    std::vector<const float *> in_;
    std::vector<float *> out_;
    std::uint32_t at_{}, remaining_{};
    float wet_{1}, target_{1}, step_{};
};
} // namespace

std::uint64_t bypassStateSamples(std::uint32_t channels, const ProcessSpec &spec, std::uint32_t latency) {
    return static_cast<std::uint64_t>(channels) * (static_cast<std::uint64_t>(spec.maxBlockFrames) + latency);
}

ModuleDefinition makeBypassable(std::uint32_t channels, const ProcessSpec &spec, ModuleDefinition inner) {
    const auto &d = inner.descriptor;
    if (!inner.processor || channels == 0 || channels > 64 || spec.maxBlockFrames == 0 ||
        spec.maxBlockFrames > 1'048'576 || d.inputs.size() != 1 || d.outputs.size() != 1 ||
        d.inputs[0].channels != channels || d.outputs[0].channels != channels)
        throw std::invalid_argument("bypass needs one input and one output of equal width");
    for (const auto &parameter : d.parameters)
        if (parameter.id == "bypass") throw std::invalid_argument("module already has a bypass");
    ModuleDescriptor descriptor = d;
    descriptor.parameters.push_back({"bypass", "boolean", 0, 1, 0, 1, 0, true});
    return {std::move(descriptor), std::make_unique<Bypassable>(channels, spec.maxBlockFrames,
                                                                d.latencyFrames, std::move(inner.processor))};
}

} // namespace bessel

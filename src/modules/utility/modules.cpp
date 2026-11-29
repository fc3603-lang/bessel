#include "bessel/engine/engine.hpp"
#include "bessel/modules/effects.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace bessel {
namespace {
enum class Operation { copy, gain, split, merge, monoToStereo, stereoToMono, delay };

class UtilityProcessor final : public Processor {
  public:
    UtilityProcessor(Operation operation, const NodeSpec &node, std::uint32_t delay = 0)
        : operation_(operation), gain_(node.gain), targetGain_(node.gain), mix_(node.mixGains),
          delay_(delay), history_(static_cast<std::size_t>(node.channels) * delay, 0.0f) {}

    void process(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs,
                 std::uint32_t frames) noexcept override {
        if (outputs.empty())
            return;
        for (std::uint32_t f = 0; f < frames; ++f) {
            if (rampRemaining_) {
                gain_ += gainStep_;
                if (--rampRemaining_ == 0)
                    gain_ = targetGain_;
            }
            for (std::size_t side = 0; side < 2; ++side)
                if (mixRemaining_[side]) {
                    mix_[side] += mixStep_[side];
                    if (--mixRemaining_[side] == 0) mix_[side] = mixTarget_[side];
                }
            for (std::size_t c = 0; c < outputs[0].channels.size(); ++c) {
                const auto inputChannel = operation_ == Operation::monoToStereo ? 0 : c;
                float value = inputs.empty() ? 0.0f : inputs[0].channels[inputChannel][f];
                switch (operation_) {
                case Operation::copy:
                    break;
                case Operation::gain:
                    value *= bypass_ ? 1.0f : gain_;
                    break;
                case Operation::split:
                    outputs[1].channels[c][f] = value;
                    break;
                case Operation::merge:
                    value = inputs[0].channels[c][f] * mix_[0] + inputs[1].channels[c][f] * mix_[1];
                    break;
                case Operation::monoToStereo:
                    value = inputs[0].channels[0][f];
                    break;
                case Operation::stereoToMono:
                    value = (inputs[0].channels[0][f] * 0.5f) + (inputs[0].channels[1][f] * 0.5f);
                    break;
                case Operation::delay:
                    if (delay_ != 0) {
                        auto &cell = history_[c * delay_ + cursor_];
                        const float delayed = cell;
                        cell = value;
                        value = delayed;
                    }
                    break;
                }
                outputs[0].channels[c][f] = value;
            }
            if (delay_ != 0 && ++cursor_ == delay_)
                cursor_ = 0;
        }
    }

    void reset() noexcept override {
        std::fill(history_.begin(), history_.end(), 0.0f);
        cursor_ = 0;
        gain_ = targetGain_;
        rampRemaining_ = 0;
        mix_ = mixTarget_;
        mixRemaining_ = {};
    }

    bool setParameter(std::string_view id, float value) noexcept override {
        return setParameterSmooth(id, value, 0);
    }
    bool setParameterSmooth(std::string_view id, float value,
                            std::uint32_t frames) noexcept override {
        if (operation_ == Operation::merge && std::isfinite(value) &&
            (id == "level_a" || id == "level_b")) {
            // The level of one of the two paths being summed.
            if (value < -mergeLevelMaximum || value > mergeLevelMaximum) return false;
            const std::size_t side = id == "level_a" ? 0 : 1;
            if (frames && value == mixTarget_[side]) return true;
            mixTarget_[side] = value;
            if (frames == 0) { mix_[side] = value; mixRemaining_[side] = 0; }
            else {
                mixStep_[side] = (value - mix_[side]) / static_cast<float>(frames);
                mixRemaining_[side] = frames;
            }
            return true;
        }
        if (operation_ != Operation::gain || !std::isfinite(value))
            return false;
        if (id == "bypass" && (value == 0 || value == 1)) {
            bypass_ = value != 0;
            return true;
        }
        if (id != "gain" || value < -16 || value > 16)
            return false;
        // Repeated identical target notifications must not restart an in-flight ramp.
        if (frames && value == targetGain_)
            return true;
        targetGain_ = value;
        if (frames == 0) {
            gain_ = value;
            rampRemaining_ = 0;
        } else {
            gainStep_ = (value - gain_) / static_cast<float>(frames);
            rampRemaining_ = frames;
        }
        return true;
    }

  private:
    Operation operation_;
    float gain_;
    float targetGain_, gainStep_{};
    std::uint32_t rampRemaining_{};
    bool bypass_{};
    std::array<float, 2> mix_, mixTarget_{mix_}, mixStep_{};
    std::array<std::uint32_t, 2> mixRemaining_{};
    std::uint32_t delay_{};
    std::vector<float> history_;
    std::uint32_t cursor_{};
};

// 01 Input: the endpoint's channel mode and input gate (utility.input in
// effects.hpp). It reads the interface pair the engine hands it. The defaults
// (Stereo, gate off) pass the endpoint's own channels exactly as they are.
class InputProcessor final : public Processor {
  public:
    InputProcessor(std::uint32_t channels, double rate)
        : channels_(channels), decay_(static_cast<float>(std::exp(-1.0 / (0.010 * rate)))),
          attack_(coefficient(inputGateAttackMs, rate)), release_(coefficient(inputGateReleaseMs, rate)),
          holdFrames_(static_cast<std::uint32_t>(std::lround(inputGateHoldMs * 0.001 * rate))) {}

    void process(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs,
                 std::uint32_t frames) noexcept override {
        if (outputs.empty()) return;
        const auto pair = inputs.empty() ? std::span<const float *const>{} : inputs[0].channels;
        const float *a = !pair.empty() ? pair[0] : nullptr, *b = pair.size() > 1 ? pair[1] : nullptr;
        const auto out = outputs[0].channels;
        const bool two = channels_ == 2 && out.size() > 1;
        for (std::uint32_t f = 0; f < frames; ++f) {
            const float x = a ? a[f] : 0.f, y = b ? b[f] : 0.f;
            float left = x, right = y;
            switch (mode_) {
            case 0: right = x; break;
            case 1: left = y; break;
            case 2: left = right = x * 0.5f + y * 0.5f; break;
            default: break; // Stereo: the pair as it is (a one-channel endpoint: its own).
            }
            if (threshold_ > 0 || gain_ != 1.f) {
                if (threshold_ > 0) {
                    const float peak = two ? std::max(std::abs(left), std::abs(right)) : std::abs(left);
                    envelope_ = std::max(peak, envelope_ * decay_);
                    if (envelope_ < 1e-20f) envelope_ = 0; // No subnormals on silence.
                    if (envelope_ >= threshold_) { open_ = true; hold_ = holdFrames_; }
                    else if (hold_) --hold_;
                    else open_ = false;
                } else open_ = true;
                const float target = open_ ? 1.f : 0.f;
                const float next = gain_ + (target - gain_) * (target > gain_ ? attack_ : release_);
                // The ramp stalls a few float steps short of its target: off,
                // finish at exactly unity (the plain path again); closed, at 0.
                gain_ = next != gain_ ? next : target;
                if (gain_ < 1e-20f) gain_ = 0;
                left *= gain_;
                right *= gain_;
            }
            out[0][f] = left;
            if (two) out[1][f] = right;
        }
    }
    void reset() noexcept override {
        envelope_ = 0;
        gain_ = 1;
        hold_ = 0;
        open_ = true;
    }
    bool setParameter(std::string_view id, float value) noexcept override {
        if (!std::isfinite(value)) return false;
        if (id == "channel") {
            if (value != 0 && value != 1 && value != 2 && value != 3) return false;
            mode_ = static_cast<int>(value);
            return true;
        }
        if (id == "threshold") {
            if (value < inputGateOffDb || value > inputGateTopDb) return false;
            threshold_ = value <= inputGateOffDb ? 0.f : std::pow(10.f, value / 20.f);
            return true;
        }
        return false;
    }

  private:
    static float coefficient(double ms, double rate) noexcept {
        return 1.f - static_cast<float>(std::exp(-1.0 / (ms * 0.001 * rate)));
    }
    std::uint32_t channels_;
    float decay_, attack_, release_;
    std::uint32_t holdFrames_, hold_{};
    int mode_{3};
    float threshold_{}; // Linear; 0 = off.
    float envelope_{}, gain_{1};
    bool open_{true};
};

// The OUT's jacks (utility.output in effects.hpp): the engine copies what this writes to the
// interface pair. Stereo and unmuted (the defaults) pass the signal exactly as it is; Mono puts
// the half-sum of a two-channel signal on both jacks; Mute ramps to silence over about 5 ms
// (and back), landing on exactly 0 and 1.
class OutputProcessor final : public Processor {
  public:
    explicit OutputProcessor(double rate)
        : step_(static_cast<float>(1.0 / std::max(1.0, outputMuteRampMs * 0.001 * rate))) {}
    void process(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs,
                 std::uint32_t frames) noexcept override {
        if (outputs.empty()) return;
        const auto out = outputs[0].channels;
        const auto in = inputs.empty() ? std::span<const float *const>{} : inputs[0].channels;
        const bool two = out.size() > 1 && in.size() > 1;
        for (std::uint32_t f = 0; f < frames; ++f) {
            float left = in.empty() ? 0.f : in[0][f], right = two ? in[1][f] : 0.f;
            if (mono_ && two) left = right = left * 0.5f + right * 0.5f;
            const float target = muted_ ? 0.f : 1.f;
            if (gain_ != target) gain_ = gain_ < target ? std::min(target, gain_ + step_) : std::max(target, gain_ - step_);
            if (gain_ != 1.f) { left *= gain_; right *= gain_; }
            out[0][f] = left;
            if (two) out[1][f] = right;
        }
        started_ = true;
    }
    void reset() noexcept override {
        gain_ = muted_ ? 0.f : 1.f;
        started_ = false;
    }
    bool setParameter(std::string_view id, float value) noexcept override {
        if (!std::isfinite(value) || (value != 0 && value != 1)) return false;
        if (id == "channel") { mono_ = value == 1; return true; }
        if (id == "mute") {
            muted_ = value == 1;
            // Before the first block (a new plan: a preset, a restore, an edit) the stored
            // setting holds at once: a muted OUT never lets a fade through.
            if (!started_) gain_ = muted_ ? 0.f : 1.f;
            return true;
        }
        return false;
    }

  private:
    float step_, gain_{1};
    bool mono_{}, muted_{}, started_{};
};

} // namespace
std::vector<ParameterDefinition> mergeParameters() {
    return {{"level_a", "linear", -mergeLevelMaximum, mergeLevelMaximum, 1, 1, 64, false},
            {"level_b", "linear", -mergeLevelMaximum, mergeLevelMaximum, 1, 1, 64, false}};
}
namespace {
ModuleDefinition makeUtility(const NodeSpec &node, Operation operation, bool input = false,
                             bool output = false, double rate = 48000) {
    if (node.channels != 1 && node.channels != 2)
        throw std::invalid_argument("utility modules require one or two channels");
    if (!std::isfinite(node.gain) || !std::isfinite(node.mixGains[0]) ||
        !std::isfinite(node.mixGains[1]))
        throw std::invalid_argument("utility gains must be finite");
    ModuleDescriptor descriptor;
    if (operation == Operation::gain) {
        descriptor.parameters = {{"gain", "linear", -16, 16, 1, 1, 64, false},
                                 {"bypass", "boolean", 0, 1, 0, 1, 0, true}};
    }
    if (input) descriptor.parameters = effectParameters("utility.input");
    if (output) descriptor.parameters = effectParameters("utility.output");
    descriptor.interfaceInput = input;
    descriptor.interfaceOutput = output;
    if (!input)
        descriptor.inputs.push_back({"in", node.channels, PortKind::audio});
    if (!output)
        descriptor.outputs.push_back({"out", node.channels, PortKind::audio});
    if (operation == Operation::split)
        descriptor.outputs = {{"a", node.channels, PortKind::audio},
                              {"b", node.channels, PortKind::audio}};
    if (operation == Operation::merge) {
        descriptor.inputs = {{"a", node.channels, PortKind::audio},
                             {"b", node.channels, PortKind::audio}};
        descriptor.parameters = mergeParameters();
    }
    if (operation == Operation::monoToStereo) {
        descriptor.inputs[0].channels = 1;
        descriptor.outputs[0].channels = 2;
    }
    if (operation == Operation::stereoToMono) {
        descriptor.inputs[0].channels = 2;
        descriptor.outputs[0].channels = 1;
    }
    const std::uint32_t delay = node.typeId == "utility.latency" ? node.algorithmLatencyFrames
                                : node.typeId == "utility.delay" ? node.delayFrames
                                                                 : 0;
    if (node.typeId == "utility.latency")
        descriptor.latencyFrames = delay;
    if (node.typeId == "utility.delay")
        descriptor.tailFrames = delay;
    if (input) return {std::move(descriptor), std::make_unique<InputProcessor>(node.channels, rate)};
    if (output) return {std::move(descriptor), std::make_unique<OutputProcessor>(rate)};
    return {std::move(descriptor), std::make_unique<UtilityProcessor>(operation, node, delay)};
}
} // namespace

void ModuleRegistry::add(std::string typeId, ModuleFactory factory, ModuleStateEstimator estimator) {
    if (typeId.empty() || !factory)
        throw std::invalid_argument("module registration requires ID and factory");
    if (tables_.use_count() > 1) tables_ = std::make_shared<Tables>(*tables_); // Copy on write.
    tables_->estimators.insert_or_assign(typeId, std::move(estimator));
    tables_->factories.insert_or_assign(std::move(typeId), std::move(factory));
}

std::uint64_t ModuleRegistry::stateSamples(const NodeSpec &node, const ProcessSpec &spec) const {
    const auto found = tables_->estimators.find(node.typeId);
    return found == tables_->estimators.end() || !found->second ? 0 : found->second(node, spec);
}

ModuleDefinition ModuleRegistry::create(const NodeSpec &node, const ProcessSpec &spec) const {
    const auto found = tables_->factories.find(node.typeId);
    if (found == tables_->factories.end())
        throw std::invalid_argument("unsupported module type: " + node.typeId);
    return found->second(node, spec);
}

ModuleRegistry makeBuiltinRegistry() {
    // Made once (over a thousand types): every caller gets a copy sharing the tables.
    static const ModuleRegistry builtin = [] {
    ModuleRegistry registry;
    registry.add("utility.input", [](const NodeSpec &n, const ProcessSpec &spec) {
        return makeUtility(n, Operation::copy, true, false, spec.sampleRate);
    });
    registry.add("utility.output", [](const NodeSpec &n, const ProcessSpec &spec) {
        return makeUtility(n, Operation::copy, false, true, spec.sampleRate);
    });
    // A shunt carries signal through a grid cell unchanged (a cable that
    // changes row lands on one).
    for (auto [id, operation] : {std::pair{"utility.gain", Operation::gain},
                                 {"utility.shunt", Operation::copy},
                                 {"utility.split", Operation::split},
                                 {"utility.merge", Operation::merge},
                                 {"utility.mono_to_stereo", Operation::monoToStereo},
                                 {"utility.stereo_to_mono", Operation::stereoToMono},
                                 {"utility.delay", Operation::delay},
                                 {"utility.latency", Operation::delay}}) {
        registry.add(id, [operation](const NodeSpec &n, const ProcessSpec &) {
            return makeUtility(n, operation);
        });
    }
    registerEffects(registry);
    return registry;
    }();
    return builtin;
}
} // namespace bessel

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

} // namespace
std::vector<ParameterDefinition> mergeParameters() {
    return {{"level_a", "linear", -mergeLevelMaximum, mergeLevelMaximum, 1, 1, 64, false},
            {"level_b", "linear", -mergeLevelMaximum, mergeLevelMaximum, 1, 1, 64, false}};
}
namespace {
ModuleDefinition makeUtility(const NodeSpec &node, Operation operation, bool input = false,
                             bool output = false) {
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
    return {std::move(descriptor), std::make_unique<UtilityProcessor>(operation, node, delay)};
}
} // namespace

void ModuleRegistry::add(std::string typeId, ModuleFactory factory, ModuleStateEstimator estimator) {
    if (typeId.empty() || !factory)
        throw std::invalid_argument("module registration requires ID and factory");
    estimators_.insert_or_assign(typeId, std::move(estimator));
    factories_.insert_or_assign(std::move(typeId), std::move(factory));
}

std::uint64_t ModuleRegistry::stateSamples(const NodeSpec &node, const ProcessSpec &spec) const {
    const auto found = estimators_.find(node.typeId);
    return found == estimators_.end() || !found->second ? 0 : found->second(node, spec);
}

ModuleDefinition ModuleRegistry::create(const NodeSpec &node, const ProcessSpec &spec) const {
    const auto found = factories_.find(node.typeId);
    if (found == factories_.end())
        throw std::invalid_argument("unsupported module type: " + node.typeId);
    return found->second(node, spec);
}

ModuleRegistry makeBuiltinRegistry() {
    ModuleRegistry registry;
    registry.add("utility.input", [](const NodeSpec &n, const ProcessSpec &) {
        return makeUtility(n, Operation::copy, true);
    });
    registry.add("utility.output", [](const NodeSpec &n, const ProcessSpec &) {
        return makeUtility(n, Operation::copy, false, true);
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
}
} // namespace bessel

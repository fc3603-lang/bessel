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
        : operation_(operation), gain_(node.gain), targetGain_(node.gain),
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
                case Operation::merge: // Their own processors (below).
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
    }

    bool setParameter(std::string_view id, float value) noexcept override {
        return setParameterSmooth(id, value, 0);
    }
    bool setParameterSmooth(std::string_view id, float value,
                            std::uint32_t frames) noexcept override {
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

// A value that glides to its target in a set number of frames (none before the first block:
// a new plan starts from the stored setting at once).
struct Glide {
    float value{}, target{}, step{};
    std::uint32_t remaining{};
    void set(float to, std::uint32_t frames) {
        target = to;
        if (frames == 0) { value = to; remaining = 0; return; }
        step = (to - value) / static_cast<float>(frames);
        remaining = frames;
    }
    float next() {
        if (remaining && --remaining == 0) value = target;
        else if (remaining) value += step;
        return value;
    }
    bool moving() const { return remaining != 0; }
};
// One channel of a two-pole state-variable filter (TPT), low-pass and high-pass at once.
struct Svf {
    float s1{}, s2{};
    void process(float x, float g, float k, float &low, float &high) {
        const float a1 = 1 / (1 + g * (g + k));
        const float v1 = a1 * (s1 + g * (x - s2));
        const float v2 = s2 + g * v1;
        s1 = 2 * v1 - s1;
        s2 = 2 * v2 - s2;
        if (std::abs(s1) < 1e-20f) s1 = 0; // No subnormals once the input is silent.
        if (std::abs(s2) < 1e-20f) s2 = 0;
        low = v2;
        high = x - k * v1 - v2;
    }
};
constexpr std::size_t junctionChannels = 2;

// Split: one input, outputs A and B. Balance (the default) sends the input to both at unity,
// balance turning B down (towards -100 %) or A (towards +100 %); A/B shares it out (half each at
// 0 %); Crossover sends A the lows and B the highs (a fourth-order Linkwitz-Riley pair: each side
// two Butterworth sections, whose sum is flat), balance as in Balance. At the defaults the input
// passes to both outputs unchanged. Mode changes fade over 20 ms once it has sounded; the
// filters run only while some of the crossover is in.
class SplitProcessor final : public Processor {
  public:
    explicit SplitProcessor(double rate) : rate_(rate) {
        fade_ = static_cast<std::uint32_t>(std::max(1.0, rate * .02));
        a_.set(1, 0); b_.set(1, 0); filtered_.set(0, 0);
        coefficients(cutoff_);
    }
    void process(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs,
                 std::uint32_t frames) noexcept override {
        if (outputs.size() < 2) return;
        started_ = started_ || frames > 0;
        const auto channels = std::min(outputs[0].channels.size(), junctionChannels);
        for (std::uint32_t f = 0; f < frames; ++f) {
            const float ga = a_.next(), gb = b_.next(), mix = filtered_.next();
            const bool filtering = mix > 0 || filtered_.moving();
            if (filtering && cutoff_ != cutoffTarget_ && (counter_++ & 15) == 0) {
                // Towards the new corner on a log scale, recomputed every 16 frames.
                cutoff_ = std::exp(std::log(cutoff_) + (std::log(cutoffTarget_) - std::log(cutoff_)) * .25f);
                if (std::abs(cutoff_ - cutoffTarget_) < .01f) cutoff_ = cutoffTarget_;
                coefficients(cutoff_);
            }
            for (std::size_t c = 0; c < channels; ++c) {
                const float x = inputs.empty() ? 0.0f : inputs[0].channels[c][f];
                float low = x, high = x;
                if (filtering) {
                    float l1, h1, l2, h2, unused;
                    lows_[0][c].process(x, g_, k_, l1, unused);
                    lows_[1][c].process(l1, g_, k_, l2, unused);
                    highs_[0][c].process(x, g_, k_, unused, h1);
                    highs_[1][c].process(h1, g_, k_, unused, h2);
                    low = x + (l2 - x) * mix;
                    high = x + (h2 - x) * mix;
                }
                outputs[0].channels[c][f] = low * ga;
                outputs[1].channels[c][f] = high * gb;
            }
        }
        // Filters not in use are cleared, so the next Crossover starts from silence (it fades in).
        if (filtered_.value == 0 && !filtered_.moving() && dirty_) { clearFilters(); dirty_ = false; }
        if (filtered_.value > 0) dirty_ = true;
    }
    void reset() noexcept override {
        clearFilters();
        a_.set(a_.target, 0); b_.set(b_.target, 0); filtered_.set(filtered_.target, 0);
        cutoff_ = cutoffTarget_;
        coefficients(cutoff_);
    }
    bool setParameter(std::string_view id, float value) noexcept override { return setParameterSmooth(id, value, 0); }
    bool setParameterSmooth(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (!std::isfinite(value)) return false;
        if (id == "mode") {
            if (value != 0 && value != 1 && value != 2) return false;
            mode_ = static_cast<int>(value);
            filtered_.set(mode_ == 2 ? 1.f : 0.f, started_ ? fade_ : 0);
            gains(started_ ? fade_ : 0);
            return true;
        }
        if (id == "balance") {
            if (value < -100 || value > 100) return false;
            balance_ = value;
            gains(started_ ? std::max(frames, 64u) : frames);
            return true;
        }
        if (id == "crossover") {
            if (value < 80 || value > 8000) return false;
            cutoffTarget_ = value;
            if (!started_ || filtered_.value == 0) { cutoff_ = value; coefficients(value); }
            return true;
        }
        return false;
    }

  private:
    void gains(std::uint32_t frames) {
        float a = 1, b = 1;
        if (mode_ == 1) { // A/B: shared out.
            b = (balance_ + 100) / 200;
            a = 1 - b;
        } else { // Balance and Crossover: one side turned down.
            if (balance_ > 0) a = 1 - balance_ / 100;
            if (balance_ < 0) b = 1 + balance_ / 100;
        }
        a_.set(a, frames);
        b_.set(b, frames);
    }
    void coefficients(float hz) {
        const double nyquistSafe = std::min<double>(hz, rate_ * .45);
        g_ = static_cast<float>(std::tan(3.14159265358979323846 * nyquistSafe / rate_));
        k_ = static_cast<float>(std::sqrt(2.0)); // Butterworth: Q 0.7071.
    }
    void clearFilters() {
        for (auto &stage : lows_) stage = {};
        for (auto &stage : highs_) stage = {};
    }
    double rate_;
    std::uint32_t fade_{};
    int mode_{};
    float balance_{}, cutoff_{500}, cutoffTarget_{500}, g_{}, k_{};
    Glide a_, b_, filtered_;
    std::array<std::array<Svf, junctionChannels>, 2> lows_{}, highs_{};
    std::uint32_t counter_{};
    bool started_{}, dirty_{};
};

// Merge: inputs A and B summed, each at its level (stored on the node: NodeSpec::mixGains), its
// balance on a stereo node (pan; a mono node has none) and B's polarity (invert_b, a 20 ms ramp
// through zero once it has sounded). At the defaults: A x level A + B x level B, as always.
class MergeProcessor final : public Processor {
  public:
    MergeProcessor(const NodeSpec &node, double rate) : mono_(node.channels < 2) {
        fade_ = static_cast<std::uint32_t>(std::max(1.0, rate * .02));
        levels_[0].set(node.mixGains[0], 0);
        levels_[1].set(node.mixGains[1], 0);
        for (auto &side : pans_) for (auto &g : side) g.set(1, 0);
        polarity_.set(1, 0);
    }
    void process(std::span<const ConstAudioPort> inputs, std::span<const AudioPort> outputs,
                 std::uint32_t frames) noexcept override {
        if (outputs.empty() || inputs.size() < 2) return;
        started_ = started_ || frames > 0;
        const auto channels = std::min(outputs[0].channels.size(), junctionChannels);
        for (std::uint32_t f = 0; f < frames; ++f) {
            const float la = levels_[0].next(), lb = levels_[1].next(), sign = polarity_.next();
            std::array<std::array<float, junctionChannels>, 2> pan{};
            for (std::size_t side = 0; side < 2; ++side)
                for (std::size_t c = 0; c < junctionChannels; ++c) pan[side][c] = pans_[side][c].next();
            for (std::size_t c = 0; c < channels; ++c)
                outputs[0].channels[c][f] = inputs[0].channels[c][f] * la * pan[0][c] +
                                            inputs[1].channels[c][f] * lb * pan[1][c] * sign;
        }
    }
    void reset() noexcept override {
        for (auto &level : levels_) level.set(level.target, 0);
        for (auto &side : pans_) for (auto &g : side) g.set(g.target, 0);
        polarity_.set(polarity_.target, 0);
    }
    bool setParameter(std::string_view id, float value) noexcept override { return setParameterSmooth(id, value, 0); }
    bool setParameterSmooth(std::string_view id, float value, std::uint32_t frames) noexcept override {
        if (!std::isfinite(value)) return false;
        if (id == "level_a" || id == "level_b") {
            // The level of one of the two paths being summed.
            if (value < -mergeLevelMaximum || value > mergeLevelMaximum) return false;
            auto &level = levels_[id == "level_a" ? 0 : 1];
            if (frames && value == level.target) return true; // A repeated target keeps its ramp.
            level.set(value, frames);
            return true;
        }
        if (id == "pan_a" || id == "pan_b") {
            if (value < -100 || value > 100) return false;
            auto &side = pans_[id == "pan_a" ? 0 : 1];
            const float left = mono_ || value <= 0 ? 1.f : 1 - value / 100;
            const float right = mono_ || value >= 0 ? 1.f : 1 + value / 100;
            const auto glide = started_ ? std::max(frames, 64u) : frames;
            side[0].set(left, glide);
            side[1].set(right, glide);
            return true;
        }
        if (id == "invert_b") {
            if (value != 0 && value != 1) return false;
            polarity_.set(value != 0 ? -1.f : 1.f, started_ ? fade_ : 0);
            return true;
        }
        return false;
    }

  private:
    bool mono_;
    std::uint32_t fade_{};
    std::array<Glide, 2> levels_;
    std::array<std::array<Glide, junctionChannels>, 2> pans_;
    Glide polarity_;
    bool started_{};
};
} // namespace
std::vector<ParameterDefinition> mergeParameters() { return effectParameters("utility.merge"); }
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
    if (operation == Operation::split) descriptor.parameters = effectParameters("utility.split");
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
    if (operation == Operation::split) return {std::move(descriptor), std::make_unique<SplitProcessor>(rate)};
    if (operation == Operation::merge) return {std::move(descriptor), std::make_unique<MergeProcessor>(node, rate)};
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
    for (auto [id, operation] : {std::pair{"utility.split", Operation::split}, {"utility.merge", Operation::merge}})
        registry.add(id, [operation](const NodeSpec &n, const ProcessSpec &spec) {
            return makeUtility(n, operation, false, false, spec.sampleRate);
        });
    for (auto [id, operation] : {std::pair{"utility.gain", Operation::gain},
                                 {"utility.shunt", Operation::copy},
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

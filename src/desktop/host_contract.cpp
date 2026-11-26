#include "bessel/desktop/host_contract.hpp"

#include <cmath>
#include <limits>

namespace bessel::desktop {
namespace {
bool validTempo(double bpm) noexcept { return std::isfinite(bpm) && bpm > 0.0 && bpm <= 1000.0; }
} // namespace

bool isSupported(BusLayout layout) noexcept {
    return layout.auxInputs <= 2 && layout.extraInputPairs <= 2 && layout.extraOutputPairs <= 3 &&
           (layout.extraInputPairs == 0 || layout.auxInputs == 2) &&
           ((layout.mainInputs == 1 && (layout.mainOutputs == 1 || layout.mainOutputs == 2)) ||
            (layout.mainInputs == 2 && layout.mainOutputs == 2));
}

bool interfaceAvailable(bool input, std::int32_t pair, BusLayout layout) noexcept {
    if (pair < 0) return false;
    if (pair == 0 || (input && pair == 1)) return true;
    return input ? pair < 2 + static_cast<std::int32_t>(layout.extraInputPairs)
                 : pair < 1 + static_cast<std::int32_t>(layout.extraOutputPairs);
}

AudioBlockView MappedBuses::block() const noexcept {
    if (!valid || inputCount > inputs.size() || outputCount > outputs.size())
        return {};
    return {{inputs.data(), inputCount}, {outputs.data(), outputCount}, frames};
}

MappedBuses mapBuses(BusLayout layout, std::span<const float *const> main,
                     std::span<const float *const> aux, std::span<float *const> outputs,
                     std::uint32_t frames) noexcept {
    if (layout.extraInputPairs || layout.extraOutputPairs) return {};
    return mapBuses(layout, main, aux, {}, outputs, {}, nullptr, frames);
}

MappedBuses mapBuses(BusLayout layout, std::span<const float *const> main,
                     std::span<const float *const> aux, std::span<const float *const> extraInputs,
                     std::span<float *const> outputs, std::span<float *const> extraOutputs,
                     float *spare, std::uint32_t frames) noexcept {
    if (!isSupported(layout) || main.size() > layout.mainInputs || aux.size() > layout.auxInputs ||
        extraInputs.size() > 2 * layout.extraInputPairs || outputs.size() != layout.mainOutputs ||
        extraOutputs.size() != 2 * layout.extraOutputPairs ||
        (layout.extraOutputPairs && layout.mainOutputs == 1 && !spare))
        return {};
    for (auto *output : outputs)
        if (output == nullptr)
            return {};
    for (auto *output : extraOutputs)
        if (output == nullptr)
            return {};
    MappedBuses mapped;
    for (std::size_t i = 0; i < main.size(); ++i)
        mapped.inputs[i] = main[i];
    for (std::size_t i = 0; i < aux.size(); ++i)
        mapped.inputs[i + 2] = aux[i];
    for (std::size_t i = 0; i < extraInputs.size(); ++i)
        mapped.inputs[i + 4] = extraInputs[i];
    for (std::size_t i = 0; i < outputs.size(); ++i)
        mapped.outputs[i] = outputs[i];
    mapped.inputCount = layout.extraInputPairs ? 4 + 2 * layout.extraInputPairs
                        : layout.auxInputs      ? 4
                                                : 2;
    mapped.outputCount = layout.mainOutputs;
    if (layout.extraOutputPairs) {
        if (layout.mainOutputs == 1) mapped.outputs[1] = spare;
        for (std::size_t i = 0; i < extraOutputs.size(); ++i)
            mapped.outputs[i + 2] = extraOutputs[i];
        mapped.outputCount = 2 + 2 * layout.extraOutputPairs;
    }
    mapped.frames = frames;
    mapped.valid = true;
    return mapped;
}

ProcessContext HostClock::resolve(const HostClockInput &input, std::uint32_t frames) noexcept {
    externalSync_ = input.externalSync;
    if (externalSync_) {
        if (input.tempo && validTempo(*input.tempo))
            tempo_ = *input.tempo;
        if (input.samplePosition)
            samplePosition_ =
                *input.samplePosition < 0 ? 0 : static_cast<std::uint64_t>(*input.samplePosition);
        if (input.playing)
            playing_ = *input.playing;
    } else {
        playing_ = true;
    }
    const ProcessContext context{samplePosition_, tempo_, playing_};
    if (playing_ && frames > 0) {
        constexpr auto maximum = std::numeric_limits<std::uint64_t>::max();
        samplePosition_ = frames > maximum - samplePosition_ ? maximum : samplePosition_ + frames;
    }
    return context;
}

bool HostClock::tap(double bpm) noexcept {
    if (externalSync_ || !validTempo(bpm))
        return false;
    tempo_ = bpm;
    return true;
}

void HostClock::reset(std::uint64_t samplePosition) noexcept {
    samplePosition_ = samplePosition;
    tempo_ = 120.0;
    playing_ = false;
    externalSync_ = false;
}
} // namespace bessel::desktop

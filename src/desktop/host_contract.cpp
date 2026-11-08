#include "bessel/desktop/host_contract.hpp"

#include <cmath>
#include <limits>

namespace bessel::desktop {
namespace {
bool validTempo(double bpm) noexcept { return std::isfinite(bpm) && bpm > 0.0 && bpm <= 1000.0; }
} // namespace

bool isSupported(BusLayout layout) noexcept {
    return layout.auxInputs <= 2 &&
           ((layout.mainInputs == 1 && (layout.mainOutputs == 1 || layout.mainOutputs == 2)) ||
            (layout.mainInputs == 2 && layout.mainOutputs == 2));
}

AudioBlockView MappedBuses::block() const noexcept {
    if (!valid || inputCount > inputs.size() || outputCount > outputs.size())
        return {};
    return {{inputs.data(), inputCount}, {outputs.data(), outputCount}, frames};
}

MappedBuses mapBuses(BusLayout layout, std::span<const float *const> main,
                     std::span<const float *const> aux, std::span<float *const> outputs,
                     std::uint32_t frames) noexcept {
    if (!isSupported(layout) || main.size() > layout.mainInputs || aux.size() > layout.auxInputs ||
        outputs.size() != layout.mainOutputs)
        return {};
    for (auto *output : outputs)
        if (output == nullptr)
            return {};
    MappedBuses mapped;
    for (std::size_t i = 0; i < main.size(); ++i)
        mapped.inputs[i] = main[i];
    for (std::size_t i = 0; i < aux.size(); ++i)
        mapped.inputs[i + 2] = aux[i];
    for (std::size_t i = 0; i < outputs.size(); ++i)
        mapped.outputs[i] = outputs[i];
    mapped.inputCount = layout.auxInputs ? 4 : 2;
    mapped.outputCount = layout.mainOutputs;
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

#include "StandaloneBridge.hpp"
#include "bessel/desktop/host_contract.hpp"
#include "bessel/engine/engine.hpp"
#include <algorithm>
#include <cmath>

namespace bessel::desktop {
namespace {
// Each band's parameter IDs in the Parametric EQ: on, type, slope (switches), freq, q, gain.
constexpr std::array<std::array<std::string_view, 6>, globalEqBands> bandIds{{
    {"b1_on", "b1_type", "b1_slope", "b1_freq", "b1_q", "b1_gain"},
    {"b2_on", "b2_type", "b2_slope", "b2_freq", "b2_q", "b2_gain"},
    {"b3_on", "b3_type", "b3_slope", "b3_freq", "b3_q", "b3_gain"},
    {"b4_on", "b4_type", "b4_slope", "b4_freq", "b4_q", "b4_gain"},
    {"b5_on", "b5_type", "b5_slope", "b5_freq", "b5_q", "b5_gain"},
}};
// In the Parametric EQ's ranges and Global EQ's gain limit.
OutputEq limited(OutputEq eq) noexcept {
    const auto clamp = [](float v, float low, float high, float fallback) { return std::isfinite(v) ? std::clamp(v, low, high) : fallback; };
    for (std::size_t b = 0; b < globalEqBands; ++b) {
        auto &band = eq.bands[b];
        band.type = std::clamp(band.type, 0, 4);
        band.slope = band.slope ? 1 : 0;
        band.frequencyHz = clamp(band.frequencyHz, 20, 20000, peqDefaultHz[b]);
        band.gainDb = clamp(band.gainDb, -globalEqGainLimitDb, globalEqGainLimitDb, 0);
        band.q = clamp(band.q, .2f, 16, 1);
    }
    return eq;
}
void raise(std::atomic<float> &peak, float value) noexcept {
    auto seen = peak.load(std::memory_order_relaxed);
    while (value > seen && !peak.compare_exchange_weak(seen, value, std::memory_order_relaxed)) {
    }
}
} // namespace
StandaloneBridge::StandaloneBridge(BesselProcessor &p) noexcept : processor_(p) {}
void StandaloneBridge::configure(ChannelRouting routing) { configured_ = std::move(routing); }
bool StandaloneBridge::prepare(double rate, int frames, int inputs, int outputs) {
    DeviceSettings settings;
    settings.inputChannels = static_cast<std::uint32_t>(std::max(inputs, 0));
    settings.outputChannels = static_cast<std::uint32_t>(std::max(outputs, 0));
    const std::vector<bool> in(settings.inputChannels, true), out(settings.outputChannels, true);
    return prepare(rate, frames, routeChannels(settings, in, out));
}
bool StandaloneBridge::prepare(double rate, int frames, const ChannelRouting &routing) {
    stop();
    error_.clear();
    if (!processor_.isStandalone()) {
        error_ = "The Standalone needs the Standalone processor";
        return false;
    }
    if (!std::isfinite(rate) || rate < 8000 || rate > 384000 || frames < 1 || frames > 1048576 ||
        !routing.error.empty() ||
        !isSupported({routing.mainInputs, routing.mainOutputs, 2, 2, 3})) {
        error_ = routing.error.empty() ? "Unsupported audio device configuration" : routing.error;
        return false;
    }
    try {
        auto layout = processor_.getBusesLayout();
        layout.inputBuses.set(0, juce::AudioChannelSet::canonicalChannelSet(static_cast<int>(routing.mainInputs)));
        layout.outputBuses.set(0, juce::AudioChannelSet::canonicalChannelSet(static_cast<int>(routing.mainOutputs)));
        if (!processor_.setBusesLayout(layout)) {
            error_ = "Processor rejected device channels";
            return false;
        }
        for (std::size_t pair = 0; pair < devicePairs; ++pair)
            for (int c = 0; c < 2; ++c) {
                const int bus = static_cast<int>(pair);
                inputChannels_[pair][c] = c < processor_.getChannelCountOfBus(true, bus)
                    ? processor_.getChannelIndexInProcessBlockBuffer(true, bus, c) : -1;
                outputChannels_[pair][c] = c < processor_.getChannelCountOfBus(false, bus)
                    ? processor_.getChannelIndexInProcessBlockBuffer(false, bus, c) : -1;
            }
        scratch_.setSize(std::max(processor_.getTotalNumInputChannels(), processor_.getTotalNumOutputChannels()),
                         frames);
        midi_.ensureSize(static_cast<std::size_t>(midiCapacity) * 16); // Room for a full queue.
        // Nothing from before this start (the MIDI input starts after the
        // audio device, so it is not writing now).
        midiFifo_.reset();
        frames_ = frames;
        routing_ = routing;
        // Global EQ for this rate, from no state, set at once to the settings it was last given.
        const auto registry = makeBuiltinRegistry();
        for (std::size_t pair = 0; pair < devicePairs; ++pair) {
            NodeSpec node;
            node.instanceId = "global-eq-" + std::to_string(pair + 1);
            node.typeId = "eq.parametric";
            node.channels = 2;
            eq_[pair] = registry.create(node, {rate, static_cast<std::uint32_t>(frames), 2}).processor;
        }
        eqSilent_.assign(static_cast<std::size_t>(frames), 0.f);
        eqGlideFrames_ = static_cast<std::uint32_t>(std::lround(globalEqGlideMs * 1e-3 * rate));
        {
            std::lock_guard lock(eqMutex_);
            eqSeen_ = eqVersion_.load(std::memory_order_acquire);
            eqApplied_ = eqPending_;
        }
        applyGlobalEq(true);
        for (auto *peaks : {&inputPeaks_, &outputPeaks_})
            for (auto &peak : *peaks) peak.store(0, std::memory_order_relaxed);
        processor_.prepareToPlay(rate, frames);
        error_ = processor_.lastError();
        if (!error_.empty())
            return false;
        preparedRate_.store(rate, std::memory_order_relaxed);
        ready_.store(true, std::memory_order_release);
        return true;
    } catch (const std::exception &e) {
        error_ = e.what();
        return false;
    }
}
void StandaloneBridge::stop() noexcept {
    if (ready_.exchange(false, std::memory_order_acq_rel)) {
        try {
            processor_.releaseResources();
        } catch (...) {
        }
    }
}
bool StandaloneBridge::ready() const noexcept { return ready_.load(std::memory_order_acquire); }
const std::string &StandaloneBridge::error() const noexcept { return error_; }
std::array<float, devicePairs> StandaloneBridge::takeInputPeaks() noexcept {
    std::array<float, devicePairs> peaks{};
    for (std::size_t p = 0; p < devicePairs; ++p) peaks[p] = inputPeaks_[p].exchange(0, std::memory_order_relaxed);
    return peaks;
}
std::array<float, devicePairs> StandaloneBridge::takeOutputPeaks() noexcept {
    std::array<float, devicePairs> peaks{};
    for (std::size_t p = 0; p < devicePairs; ++p) peaks[p] = outputPeaks_[p].exchange(0, std::memory_order_relaxed);
    return peaks;
}
void StandaloneBridge::audioDeviceIOCallbackWithContext(
    const float *const *in, int inputCount, float *const *out, int channels, int frames,
    const juce::AudioIODeviceCallbackContext &) {
    if (frames <= 0)
        return;
    bool valid = ready() && inputCount >= 0 && static_cast<std::uint32_t>(inputCount) <= routing_.activeInputs &&
                 static_cast<std::uint32_t>(channels) == routing_.activeOutputs && out;
    if (valid)
        for (int c = 0; c < channels; ++c)
            if (!out[c])
                valid = false;
    if (!valid) {
        for (int c = 0; c < channels; ++c)
            if (out && out[c])
                std::fill_n(out[c], frames, 0.0f);
        return;
    }
    for (int offset = 0; offset < frames;) {
        const int count = std::min(frames_, frames - offset);
        // Read every routed input before writing any device output: input
        // and output pointers may be the same memory (in-place devices).
        scratch_.clear(0, count);
        for (std::size_t pair = 0; pair < devicePairs; ++pair)
            for (int c = 0; c < 2; ++c) {
                const auto source = routing_.inputs[pair][c];
                const auto target = inputChannels_[pair][c];
                if (source < 0 || target < 0 || source >= inputCount || !in || !in[source]) continue;
                auto *dest = scratch_.getWritePointer(target);
                std::copy_n(in[source] + offset, count, dest);
                if (const auto trim = trims_[pair].load(std::memory_order_relaxed); trim != 1.f)
                    for (int f = 0; f < count; ++f) dest[f] *= trim;
                float peak = 0;
                for (int f = 0; f < count; ++f) peak = std::max(peak, std::abs(dest[f]));
                raise(inputPeaks_[pair], peak);
            }
        juce::AudioBuffer<float> view(scratch_.getArrayOfWritePointers(), scratch_.getNumChannels(), count);
        // Everything that arrived since the last block, at its start.
        midi_.clear();
        if (offset == 0) {
            const auto scope = midiFifo_.read(midiFifo_.getNumReady());
            const auto take = [&](int start, int size) {
                for (int i = start; i < start + size; ++i)
                    midi_.addEvent(midiQueue_[static_cast<std::size_t>(i)].data(),
                                   midiSizes_[static_cast<std::size_t>(i)], 0);
            };
            take(scope.startIndex1, scope.blockSize1);
            take(scope.startIndex2, scope.blockSize2);
        }
        processor_.processBlock(view, midi_);
        // What the processor sent (it clears what came in): to the MIDI output, off this thread.
        for (const auto metadata : midi_) {
            if (metadata.numBytes < 1 || metadata.numBytes > 3) continue;
            const auto scope = midiOutFifo_.write(1);
            if (scope.blockSize1 + scope.blockSize2 == 0) continue; // Queue full: dropped.
            const auto index = static_cast<std::size_t>(scope.blockSize1 ? scope.startIndex1 : scope.startIndex2);
            std::copy_n(metadata.data, metadata.numBytes, midiOutQueue_[index].data());
            midiOutSizes_[index] = static_cast<std::uint8_t>(metadata.numBytes);
        }
        takeGlobalEq();
        for (std::size_t pair = 0; pair < devicePairs; ++pair) {
            const auto left = outputChannels_[pair][0], right = outputChannels_[pair][1];
            if (left < 0 || (routing_.outputs[pair][0] < 0 && routing_.outputs[pair][1] < 0) || !eq_[pair]) continue;
            float *l = view.getWritePointer(left);
            float *r = right >= 0 ? view.getWritePointer(right) : eqSilent_.data();
            if (right < 0) std::fill_n(r, count, 0.0f);
            const float *in[] = {l, r};
            float *outs[] = {l, r};
            const ConstAudioPort ip{std::span<const float *const>(in, 2)};
            const AudioPort op{std::span<float *const>(outs, 2)};
            eq_[pair]->process({&ip, 1}, {&op, 1}, static_cast<std::uint32_t>(count));
            // A bad sample (NaN, infinity) never stays in the filters: they start again.
            bool finite = true;
            for (int f = 0; f < count && finite; ++f) finite = std::isfinite(l[f]) && std::isfinite(r[f]);
            if (!finite) {
                eq_[pair]->reset();
                std::fill_n(l, count, 0.0f);
                std::fill_n(r, count, 0.0f);
            }
            outputTaps_[pair].write(l, right >= 0 ? r : nullptr, static_cast<std::uint32_t>(count));
        }
        for (int c = 0; c < channels; ++c)
            std::fill_n(out[c] + offset, count, 0.0f);
        // Outputs sharing a device channel are summed.
        for (std::size_t pair = 0; pair < devicePairs; ++pair)
            for (int c = 0; c < 2; ++c) {
                const auto target = routing_.outputs[pair][c];
                const auto source = outputChannels_[pair][c];
                if (target < 0 || source < 0 || target >= channels) continue;
                const auto *from = view.getReadPointer(source);
                auto *dest = out[target] + offset;
                float peak = 0;
                for (int f = 0; f < count; ++f) {
                    dest[f] += from[f];
                    peak = std::max(peak, std::abs(from[f]));
                }
                raise(outputPeaks_[pair], peak);
            }
        offset += count;
    }
    if (outputMuted_.load(std::memory_order_relaxed))
        for (int c = 0; c < channels; ++c) std::fill_n(out[c], frames, 0.0f);
}
void StandaloneBridge::audioDeviceAboutToStart(juce::AudioIODevice *device) {
    if (device)
        prepare(device->getCurrentSampleRate(), device->getCurrentBufferSizeSamples(), configured_);
    else {
        stop();
        error_ = "No audio device";
    }
}
void StandaloneBridge::audioDeviceStopped() { stop(); }
void StandaloneBridge::handleIncomingMidiMessage(juce::MidiInput *, const juce::MidiMessage &message) {
    const auto size = message.getRawDataSize();
    if (size < 1 || size > 3) return; // Channel messages only; no SysEx.
    const auto scope = midiFifo_.write(1);
    if (scope.blockSize1 + scope.blockSize2 == 0) {
        droppedMidi_.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    const auto index = static_cast<std::size_t>(scope.blockSize1 ? scope.startIndex1 : scope.startIndex2);
    std::copy_n(message.getRawData(), size, midiQueue_[index].data());
    midiSizes_[index] = static_cast<std::uint8_t>(size);
}
void StandaloneBridge::setInputTrims(const std::array<float, devicePairs> &db) noexcept {
    for (std::size_t p = 0; p < devicePairs; ++p) {
        const auto v = std::isfinite(db[p]) ? std::clamp(db[p], -inputTrimLimitDb, inputTrimLimitDb) : 0.f;
        trims_[p].store(std::pow(10.f, v / 20.f), std::memory_order_relaxed);
    }
}
void StandaloneBridge::setGlobalEq(const std::array<OutputEq, devicePairs> &eq) noexcept {
    std::lock_guard lock(eqMutex_);
    for (std::size_t pair = 0; pair < devicePairs; ++pair) eqPending_[pair] = limited(eq[pair]);
    eqVersion_.fetch_add(1, std::memory_order_release);
}
// Audio thread (or prepare): hands eqApplied_ to the filters; what changed glides, or all of it
// is set at once (snap).
void StandaloneBridge::applyGlobalEq(bool snap) noexcept {
    for (std::size_t pair = 0; pair < devicePairs; ++pair) {
        if (!eq_[pair]) continue;
        auto &p = *eq_[pair];
        const auto &eq = eqApplied_[pair];
        const auto glide = snap ? 0u : eqGlideFrames_;
        p.setParameter("bypass", eq.on ? 0.f : 1.f); // Repeated: no change. Otherwise a crossfade.
        for (std::size_t b = 0; b < globalEqBands; ++b) {
            const auto &band = eq.bands[b];
            const auto &id = bandIds[b];
            p.setParameter(id[0], band.on ? 1.f : 0.f);
            p.setParameter(id[1], static_cast<float>(band.type));
            p.setParameter(id[2], static_cast<float>(band.slope));
            p.setParameterSmooth(id[3], band.frequencyHz, glide);
            p.setParameterSmooth(id[4], band.q, glide);
            p.setParameterSmooth(id[5], band.gainDb, glide);
        }
        if (snap) p.reset();
    }
}
// Audio thread: new settings, if there are any and the lock is free (else next block).
void StandaloneBridge::takeGlobalEq() noexcept {
    const auto version = eqVersion_.load(std::memory_order_acquire);
    if (version == eqSeen_) return;
    std::unique_lock lock(eqMutex_, std::try_to_lock);
    if (!lock.owns_lock()) return;
    eqApplied_ = eqPending_;
    lock.unlock();
    eqSeen_ = version;
    applyGlobalEq(false);
}
bool StandaloneBridge::readOutput(std::size_t pair, std::vector<float> &left, std::vector<float> &right,
                                  std::size_t frames) const {
    return pair < devicePairs && outputTaps_[pair].read(left, right, frames) != 0;
}
void StandaloneBridge::setOutputMuted(bool muted) noexcept { outputMuted_.store(muted, std::memory_order_relaxed); }
bool StandaloneBridge::takeMidiOut(std::array<std::uint8_t, 3> &message, int &size) noexcept {
    const auto scope = midiOutFifo_.read(1);
    if (scope.blockSize1 + scope.blockSize2 == 0) return false;
    const auto index = static_cast<std::size_t>(scope.blockSize1 ? scope.startIndex1 : scope.startIndex2);
    message = midiOutQueue_[index];
    size = midiOutSizes_[index];
    return true;
}
std::uint64_t StandaloneBridge::droppedMidi() const noexcept {
    return droppedMidi_.load(std::memory_order_relaxed);
}
} // namespace bessel::desktop

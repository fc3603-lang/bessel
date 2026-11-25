#include "StandaloneBridge.hpp"
#include "bessel/desktop/host_contract.hpp"
#include <algorithm>
#include <cmath>

namespace bessel::desktop {
namespace {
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
        rate_ = rate;
        eqSeen_ = 0; // Coefficients for this rate, and no state from before.
        eqOn_ = false;
        for (auto *peaks : {&inputPeaks_, &outputPeaks_})
            for (auto &peak : *peaks) peak.store(0, std::memory_order_relaxed);
        processor_.prepareToPlay(rate, frames);
        error_ = processor_.lastError();
        if (!error_.empty())
            return false;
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
            if (scope.blockSize1 + scope.blockSize2 == 0) {
                droppedMidiOut_.fetch_add(1, std::memory_order_relaxed);
                continue;
            }
            const auto index = static_cast<std::size_t>(scope.blockSize1 ? scope.startIndex1 : scope.startIndex2);
            std::copy_n(metadata.data, metadata.numBytes, midiOutQueue_[index].data());
            midiOutSizes_[index] = static_cast<std::uint8_t>(metadata.numBytes);
        }
        takeMonitorEq();
        if (eqOn_)
            for (int c = 0; c < 2; ++c) {
                const auto source = outputChannels_[0][c];
                if (source < 0) continue;
                auto *data = view.getWritePointer(source);
                for (std::size_t b = 0; b < monitorBands; ++b) {
                    const auto &q = eq_[b];
                    auto &z = eqState_[static_cast<std::size_t>(c)][b];
                    for (int f = 0; f < count; ++f) { // Transposed direct form II.
                        const double x = data[f], y = q.b0 * x + z[0];
                        z[0] = q.b1 * x - q.a1 * y + z[1];
                        z[1] = q.b2 * x - q.a2 * y;
                        data[f] = static_cast<float>(y);
                    }
                    // A bad sample (NaN, infinity) never stays in the filter: it starts again.
                    if (!std::isfinite(z[0]) || !std::isfinite(z[1])) {
                        z = {};
                        std::fill_n(data, count, 0.0f);
                    }
                }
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
void StandaloneBridge::setMonitorEq(bool on, const std::array<MonitorBand, monitorBands> &bands) noexcept {
    std::lock_guard lock(eqMutex_);
    eqOnPending_ = on;
    eqPending_ = bands;
    eqVersion_.fetch_add(1, std::memory_order_release);
}
// Audio thread: new settings, if there are any and the lock is free (else next block).
void StandaloneBridge::takeMonitorEq() noexcept {
    const auto version = eqVersion_.load(std::memory_order_acquire);
    if (version == eqSeen_) return;
    std::unique_lock lock(eqMutex_, std::try_to_lock);
    if (!lock.owns_lock()) return;
    const bool wasOn = eqOn_;
    eqOn_ = eqOnPending_;
    const auto bands = eqPending_;
    lock.unlock();
    eqSeen_ = version;
    for (std::size_t b = 0; b < monitorBands; ++b) { // RBJ peaking filters.
        const double f = std::clamp(static_cast<double>(bands[b].frequencyHz), 20.0, .45 * rate_);
        const double gain = std::clamp(static_cast<double>(bands[b].gainDb), -12.0, 12.0);
        const double q = std::clamp(static_cast<double>(bands[b].q), .1, 10.0);
        const double a = std::pow(10.0, gain / 40), w = 2 * 3.14159265358979323846 * f / rate_;
        const double alpha = std::sin(w) / (2 * q), c = std::cos(w), a0 = 1 + alpha / a;
        eq_[b] = {(1 + alpha * a) / a0, -2 * c / a0, (1 - alpha * a) / a0, -2 * c / a0, (1 - alpha / a) / a0};
    }
    if (!wasOn) eqState_ = {};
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
std::uint64_t StandaloneBridge::droppedMidiOut() const noexcept { return droppedMidiOut_.load(std::memory_order_relaxed); }
std::uint64_t StandaloneBridge::droppedMidi() const noexcept {
    return droppedMidi_.load(std::memory_order_relaxed);
}
} // namespace bessel::desktop

#include "StandaloneBridge.hpp"
#include "bessel/desktop/host_contract.hpp"
#include <algorithm>
#include <cmath>

namespace bessel::desktop {
StandaloneBridge::StandaloneBridge(BesselProcessor &p) noexcept : processor_(p) {}
bool StandaloneBridge::prepare(double rate, int frames, int inputs, int outputs) {
    stop();
    error_.clear();
    if (!std::isfinite(rate) || rate < 8000 || rate > 384000 || frames < 1 || frames > 1048576 ||
        inputs < 1 || outputs < 1 ||
        !isSupported(
            {static_cast<std::uint32_t>(inputs), static_cast<std::uint32_t>(outputs), 0})) {
        error_ = "Unsupported audio device configuration";
        return false;
    }
    try {
        auto layout = processor_.getBusesLayout();
        layout.inputBuses.set(0, juce::AudioChannelSet::canonicalChannelSet(inputs));
        layout.inputBuses.set(1, juce::AudioChannelSet::disabled());
        layout.outputBuses.set(0, juce::AudioChannelSet::canonicalChannelSet(outputs));
        if (!processor_.setBusesLayout(layout)) {
            error_ = "Processor rejected device channels";
            return false;
        }
        scratch_.setSize(std::max(inputs, outputs), frames);
        frames_ = frames;
        inputs_ = inputs;
        outputs_ = outputs;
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
void StandaloneBridge::audioDeviceIOCallbackWithContext(
    const float *const *in, int inputCount, float *const *out, int channels, int frames,
    const juce::AudioIODeviceCallbackContext &) {
    if (frames <= 0)
        return;
    bool valid = ready() && inputCount >= 0 && inputCount <= inputs_ && channels == outputs_ && out;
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
        // Read every input before writing any device output; this also preserves
        // exact in-place channel permutations. Partial overlaps are unsupported.
        for (int c = 0; c < scratch_.getNumChannels(); ++c) {
            auto *target = scratch_.getWritePointer(c);
            if (c < inputCount && in && in[c])
                std::copy_n(in[c] + offset, count, target);
            else
                std::fill_n(target, count, 0.0f);
        }
        float *pointers[] = {scratch_.getWritePointer(0),
                             scratch_.getNumChannels() > 1 ? scratch_.getWritePointer(1) : nullptr};
        juce::AudioBuffer<float> view(pointers, scratch_.getNumChannels(), count);
        processor_.processBlock(view, midi_);
        for (int c = 0; c < outputs_; ++c)
            std::copy_n(view.getReadPointer(c), count, out[c] + offset);
        offset += count;
    }
}
void StandaloneBridge::audioDeviceAboutToStart(juce::AudioIODevice *device) {
    if (device)
        prepare(device->getCurrentSampleRate(), device->getCurrentBufferSizeSamples(),
                device->getActiveInputChannels().countNumberOfSetBits(),
                device->getActiveOutputChannels().countNumberOfSetBits());
    else {
        stop();
        error_ = "No audio device";
    }
}
void StandaloneBridge::audioDeviceStopped() { stop(); }
} // namespace bessel::desktop

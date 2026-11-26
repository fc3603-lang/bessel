#include "bessel/desktop/device_session.hpp"

#include <cmath>
#include <exception>
#include <utility>

namespace bessel::desktop {
namespace {
bool starts(const std::array<std::int32_t, devicePairs> &list) noexcept {
    for (const auto start : list)
        if (start < -1 || start > deviceChannelLimit) return false;
    return true;
}
std::uint32_t width(const DeviceSettings &settings, bool input, std::size_t pair) noexcept {
    return pair ? 2 : input ? settings.inputChannels : settings.outputChannels;
}
std::string pairName(bool input, std::size_t pair) {
    return (input ? "IN" : "OUT") + std::to_string(pair + 1);
}
bool valid(const DeviceSettings &settings) noexcept {
    const auto validName = [](const std::string &name) {
        return name.size() <= 1024 && name.find('\0') == std::string::npos;
    };
    const bool channels = (settings.inputChannels == 1 &&
                           (settings.outputChannels == 1 || settings.outputChannels == 2)) ||
                          (settings.inputChannels == 2 && settings.outputChannels == 2);
    return std::isfinite(settings.sampleRate) && settings.sampleRate >= 8000 &&
           settings.sampleRate <= 384000 && settings.bufferFrames >= 1 &&
           settings.bufferFrames <= 1048576 && channels && validName(settings.inputName) &&
           validName(settings.outputName) && validName(settings.midiInputName) &&
           starts(settings.inputStarts) && starts(settings.outputStarts);
}
} // namespace

RequiredChannels requiredChannels(const DeviceSettings &settings, std::uint32_t deviceInputs,
                                  std::uint32_t deviceOutputs) {
    RequiredChannels required{std::vector<bool>(deviceInputs), std::vector<bool>(deviceOutputs), {}};
    for (const bool input : {true, false})
        for (std::size_t pair = 0; pair < devicePairs; ++pair) {
            const auto start = (input ? settings.inputStarts : settings.outputStarts)[pair];
            if (start < 0) continue;
            auto &mask = input ? required.inputs : required.outputs;
            if (static_cast<std::size_t>(start) >= mask.size()) {
                if (required.error.empty())
                    required.error = pairName(input, pair) + " is set to device " +
                                     (input ? "input " : "output ") + std::to_string(start + 1) +
                                     ", which this device does not have";
                continue;
            }
            for (std::uint32_t c = 0; c < width(settings, input, pair); ++c)
                if (static_cast<std::size_t>(start) + c < mask.size()) mask[start + c] = true;
        }
    return required;
}

ChannelRouting routeChannels(const DeviceSettings &settings, const std::vector<bool> &activeInputs,
                             const std::vector<bool> &activeOutputs) {
    ChannelRouting routing;
    routing.mainInputs = settings.inputChannels;
    routing.mainOutputs = settings.outputChannels;
    for (auto *list : {&routing.inputs, &routing.outputs})
        for (auto &pair : *list) pair = {-1, -1};
    const auto rank = [](const std::vector<bool> &mask, std::size_t channel) {
        std::int32_t index = 0;
        for (std::size_t c = 0; c < channel; ++c) index += mask[c];
        return index;
    };
    for (const bool c : activeInputs) routing.activeInputs += c;
    for (const bool c : activeOutputs) routing.activeOutputs += c;
    std::vector<std::vector<std::string>> users(activeOutputs.size());
    for (const bool input : {true, false})
        for (std::size_t pair = 0; pair < devicePairs; ++pair) {
            const auto start = (input ? settings.inputStarts : settings.outputStarts)[pair];
            if (start < 0) continue;
            const auto &mask = input ? activeInputs : activeOutputs;
            for (std::uint32_t c = 0; c < width(settings, input, pair); ++c) {
                const auto channel = static_cast<std::size_t>(start) + c;
                if (channel >= mask.size()) {
                    if (c == 0 && routing.error.empty())
                        routing.error = pairName(input, pair) + ": the device has no " +
                                        (input ? "input " : "output ") + std::to_string(channel + 1);
                    continue;
                }
                if (!mask[channel]) {
                    if (routing.error.empty())
                        routing.error = pairName(input, pair) + ": device " + (input ? "input " : "output ") +
                                        std::to_string(channel + 1) + " did not open";
                    continue;
                }
                (input ? routing.inputs : routing.outputs)[pair][c] = rank(mask, channel);
                if (!input) users[channel].push_back(pairName(false, pair));
            }
        }
    for (std::size_t channel = 0; channel < users.size(); ++channel) {
        auto &names = users[channel];
        if (names.size() < 2) continue;
        std::string text;
        for (std::size_t i = 0; i < names.size(); ++i)
            text += (i == 0 ? "" : i + 1 == names.size() ? " and " : ", ") + names[i];
        routing.conflicts.push_back(text + " share device output " + std::to_string(channel + 1) +
                                    " (summed)");
    }
    return routing;
}

DeviceSession::DeviceSession(DeviceBackend &backend) noexcept : backend_(backend) {}
DeviceSession::~DeviceSession() { cleanup(); }

bool DeviceSession::configure(DeviceSettings settings) {
    if (state_ == DeviceSessionState::active || state_ == DeviceSessionState::opening ||
        !valid(settings))
        return false;
    settings_ = std::move(settings);
    configured_ = true;
    error_.clear();
    state_ = DeviceSessionState::configured;
    return true;
}

bool DeviceSession::enable() {
    if (state_ == DeviceSessionState::active)
        return true;
    if (!configured_ || state_ == DeviceSessionState::opening)
        return false;
    state_ = DeviceSessionState::opening;
    attempted_ = true;
    try {
        auto failure = backend_.open(settings_);
        if (failure.empty())
            failure = backend_.start();
        if (failure.empty()) {
            error_.clear();
            state_ = DeviceSessionState::active;
            return true;
        }
        cleanup();
        state_ = DeviceSessionState::error;
        error_ = std::move(failure);
    } catch (const std::exception &exception) {
        cleanup();
        state_ = DeviceSessionState::error;
        error_ = exception.what();
    } catch (...) {
        cleanup();
        state_ = DeviceSessionState::error;
        error_ = "Unknown device backend exception";
    }
    return false;
}

void DeviceSession::cleanup() noexcept {
    if (!attempted_)
        return;
    backend_.stop();
    backend_.close();
    attempted_ = false;
}

void DeviceSession::disable() noexcept {
    cleanup();
    error_.clear();
    state_ = configured_ ? DeviceSessionState::configured : DeviceSessionState::closed;
}

DeviceSessionState DeviceSession::state() const noexcept { return state_; }
const DeviceSettings &DeviceSession::settings() const noexcept { return settings_; }
const std::string &DeviceSession::error() const noexcept { return error_; }
} // namespace bessel::desktop

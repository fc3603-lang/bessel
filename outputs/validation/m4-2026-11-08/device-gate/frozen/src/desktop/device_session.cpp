#include "bessel/desktop/device_session.hpp"

#include <cmath>
#include <exception>
#include <utility>

namespace bessel::desktop {
namespace {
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
           validName(settings.outputName);
}
} // namespace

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

#pragma once

#include <cstdint>
#include <string>

namespace bessel::desktop {
struct DeviceSettings {
    std::string inputName, outputName;
    double sampleRate{48000};
    std::uint32_t bufferFrames{128}, inputChannels{2}, outputChannels{2};
};
enum class DeviceSessionState { closed, configured, opening, active, error };
class DeviceBackend {
  public:
    virtual ~DeviceBackend() = default;
    virtual std::string open(const DeviceSettings &) = 0;
    virtual std::string start() = 0;
    virtual void stop() noexcept = 0;
    virtual void close() noexcept = 0;
};

// NRT, single-owner operations only. The borrowed backend must outlive this session.
class DeviceSession {
  public:
    explicit DeviceSession(DeviceBackend &) noexcept;
    ~DeviceSession();
    DeviceSession(const DeviceSession &) = delete;
    DeviceSession &operator=(const DeviceSession &) = delete;
    DeviceSession(DeviceSession &&) = delete;
    DeviceSession &operator=(DeviceSession &&) = delete;
    bool configure(DeviceSettings);
    bool enable();
    void disable() noexcept;
    DeviceSessionState state() const noexcept;
    const DeviceSettings &settings() const noexcept;
    const std::string &error() const noexcept;

  private:
    void cleanup() noexcept;
    DeviceBackend &backend_;
    DeviceSettings settings_;
    std::string error_;
    DeviceSessionState state_{DeviceSessionState::closed};
    bool configured_{false};
    bool attempted_{false};
};
} // namespace bessel::desktop

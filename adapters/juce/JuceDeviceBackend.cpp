#include "JuceDeviceBackend.hpp"
#include "bessel/desktop/host_contract.hpp"
#include <cmath>

namespace bessel::desktop {
JuceDeviceBackend::JuceDeviceBackend(BesselProcessor &processor) noexcept : bridge_(processor) {}
JuceDeviceBackend::~JuceDeviceBackend() {
    stop();
    close();
}
std::string JuceDeviceBackend::open(const DeviceSettings &settings) {
    if (device_)
        return "Close the current device before changing settings";
    const auto validName = [](const std::string &name) {
        return name.size() <= 1024 && name.find('\0') == std::string::npos;
    };
    if (!std::isfinite(settings.sampleRate) || settings.sampleRate < 8000 ||
        settings.sampleRate > 384000 || settings.bufferFrames < 1 ||
        settings.bufferFrames > 1048576 ||
        !isSupported({settings.inputChannels, settings.outputChannels, 0}) ||
        !validName(settings.inputName) || !validName(settings.outputName))
        return "Invalid device settings";
    // Native device discovery and allocation begin only after explicit enable.
    type_.reset(juce::AudioIODeviceType::createAudioIODeviceType_CoreAudio());
    if (!type_)
        return "CoreAudio is unavailable";
    type_->scanForDevices();
    const auto select = [&](bool input, const std::string &requested) -> juce::String {
        const auto names = type_->getDeviceNames(input);
        if (!requested.empty()) {
            const juce::String name(requested);
            return names.contains(name) ? name : juce::String{};
        }
        const auto index = type_->getDefaultDeviceIndex(input);
        return juce::isPositiveAndBelow(index, names.size()) ? names[index] : juce::String{};
    };
    const auto input = select(true, settings.inputName),
               output = select(false, settings.outputName);
    if (input.isEmpty() || output.isEmpty())
        return "Selected input or output device was not found";
    device_.reset(type_->createDevice(output, input));
    if (!device_)
        return "Could not create the selected audio device";
    if (device_->getInputChannelNames().size() < static_cast<int>(settings.inputChannels) ||
        device_->getOutputChannelNames().size() < static_cast<int>(settings.outputChannels))
        return "Selected device does not provide the requested channels";
    juce::BigInteger inputs, outputs;
    inputs.setRange(0, static_cast<int>(settings.inputChannels), true);
    outputs.setRange(0, static_cast<int>(settings.outputChannels), true);
    const auto error = device_->open(inputs, outputs, settings.sampleRate,
                                     static_cast<int>(settings.bufferFrames));
    if (error.isNotEmpty())
        return error.toStdString();
    if (device_->getActiveInputChannels().countNumberOfSetBits() !=
            static_cast<int>(settings.inputChannels) ||
        device_->getActiveOutputChannels().countNumberOfSetBits() !=
            static_cast<int>(settings.outputChannels))
        return "Audio device opened a different channel layout";
    return {};
}
std::string JuceDeviceBackend::start() {
    if (!isOpen())
        return "No audio device is open";
    device_->start(&bridge_);
    if (!bridge_.ready())
        return bridge_.error().empty() ? "Audio processor did not prepare" : bridge_.error();
    if (!isStreaming())
        return "Audio device did not start";
    return {};
}
void JuceDeviceBackend::stop() noexcept {
    if (device_)
        device_->stop(); // joins the native callback before releasing the processor
    bridge_.stop();
}
void JuceDeviceBackend::close() noexcept {
    stop();
    if (device_)
        device_->close();
    device_.reset();
    type_.reset();
}
bool JuceDeviceBackend::hasDevice() const noexcept { return device_ != nullptr; }
bool JuceDeviceBackend::isOpen() const noexcept { return device_ && device_->isOpen(); }
bool JuceDeviceBackend::isStreaming() const noexcept { return device_ && device_->isPlaying(); }
juce::String JuceDeviceBackend::description() const {
    if (!isOpen())
        return "Audio off";
    return device_->getName() + " | " + juce::String(device_->getCurrentSampleRate(), 0) +
           " Hz | " + juce::String(device_->getCurrentBufferSizeSamples()) + " samples";
}
} // namespace bessel::desktop

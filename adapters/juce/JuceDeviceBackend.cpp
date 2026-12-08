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
        !isSupported({settings.inputChannels, settings.outputChannels, 2, 2, 3}) ||
        !validName(settings.inputName) || !validName(settings.outputName))
        return "Invalid device settings";
    // The device is opened and allocated only here, on enable (Global Setup only lists device
    // names, through deviceNames, at launch and when it opens).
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
    const auto required =
        requiredChannels(settings, static_cast<std::uint32_t>(device_->getInputChannelNames().size()),
                         static_cast<std::uint32_t>(device_->getOutputChannelNames().size()));
    if (!required.error.empty())
        return required.error;
    const auto mask = [](const std::vector<bool> &channels) {
        juce::BigInteger bits;
        for (std::size_t c = 0; c < channels.size(); ++c)
            if (channels[c]) bits.setBit(static_cast<int>(c));
        return bits;
    };
    const auto error = device_->open(mask(required.inputs), mask(required.outputs), settings.sampleRate,
                                     static_cast<int>(settings.bufferFrames));
    if (error.isNotEmpty())
        return error.toStdString();
    // Route from the channels the device actually opened: the callback lists
    // those only, in ascending order.
    const auto opened = [](const juce::BigInteger &bits, std::size_t count) {
        std::vector<bool> channels(count);
        for (std::size_t c = 0; c < count; ++c) channels[c] = bits[static_cast<int>(c)];
        return channels;
    };
    const auto activeIn = opened(device_->getActiveInputChannels(), required.inputs.size());
    const auto activeOut = opened(device_->getActiveOutputChannels(), required.outputs.size());
    if (activeIn != required.inputs || activeOut != required.outputs)
        return "Audio device opened a different channel layout";
    auto routing = routeChannels(settings, activeIn, activeOut);
    if (!routing.error.empty())
        return routing.error;
    conflicts_ = routing.conflicts;
    bridge_.configure(std::move(routing));
    // The named MIDI devices are opened with the audio device.
    if (!settings.midiInputName.empty()) {
        for (const auto &device : juce::MidiInput::getAvailableDevices())
            if (device.name.toStdString() == settings.midiInputName) {
                midiInput_ = juce::MidiInput::openDevice(device.identifier, &bridge_);
                break;
            }
        if (!midiInput_) return "MIDI input " + settings.midiInputName + " was not found";
    }
    if (!settings.midiOutputName.empty()) {
        for (const auto &device : juce::MidiOutput::getAvailableDevices())
            if (device.name.toStdString() == settings.midiOutputName) {
                midiOutput_ = juce::MidiOutput::openDevice(device.identifier);
                break;
            }
        if (!midiOutput_) return "MIDI output " + settings.midiOutputName + " was not found";
    }
    return {};
}
std::string JuceDeviceBackend::start() {
    if (!isOpen())
        return "No audio device is open";
    // Nothing from before (a message left from an earlier run would be out of date).
    std::array<std::uint8_t, 3> message{};
    int size = 0;
    while (bridge_.takeMidiOut(message, size)) {}
    if (midiOutput_)
        midiSender_ = std::jthread([this](std::stop_token stop) {
            std::array<std::uint8_t, 3> m{};
            int n = 0;
            while (!stop.stop_requested()) {
                while (bridge_.takeMidiOut(m, n)) midiOutput_->sendMessageNow(juce::MidiMessage(m.data(), n));
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        });
    device_->start(&bridge_);
    if (midiInput_) midiInput_->start();
    if (!bridge_.ready())
        return bridge_.error().empty() ? "Audio processor did not prepare" : bridge_.error();
    if (!isStreaming())
        return "Audio device did not start";
    return {};
}
void JuceDeviceBackend::stop() noexcept {
    if (midiInput_) midiInput_->stop(); // No more messages into the bridge's queue.
    if (device_)
        device_->stop(); // joins the native callback before releasing the processor
    if (midiSender_.joinable()) {
        midiSender_.request_stop();
        midiSender_.join();
    }
    bridge_.stop();
}
void JuceDeviceBackend::close() noexcept {
    stop();
    if (device_)
        device_->close();
    midiInput_.reset();
    midiOutput_.reset();
    device_.reset();
    type_.reset();
    conflicts_.clear();
}
bool JuceDeviceBackend::hasDevice() const noexcept { return device_ != nullptr; }
bool JuceDeviceBackend::isOpen() const noexcept { return device_ && device_->isOpen(); }
bool JuceDeviceBackend::isStreaming() const noexcept { return device_ && device_->isPlaying(); }
StandaloneBridge &JuceDeviceBackend::bridge() noexcept { return bridge_; }
juce::String JuceDeviceBackend::midiOutputName() const { return midiOutput_ ? midiOutput_->getName() : juce::String{}; }
juce::String JuceDeviceBackend::midiInputName() const { return midiInput_ ? midiInput_->getName() : juce::String{}; }
const std::vector<std::string> &JuceDeviceBackend::conflicts() const noexcept { return conflicts_; }
juce::StringArray JuceDeviceBackend::deviceNames(bool input) {
    std::unique_ptr<juce::AudioIODeviceType> type(juce::AudioIODeviceType::createAudioIODeviceType_CoreAudio());
    if (!type) return {};
    type->scanForDevices();
    return type->getDeviceNames(input);
}
juce::StringArray JuceDeviceBackend::midiNames(bool input) {
    juce::StringArray names;
    for (const auto &device : input ? juce::MidiInput::getAvailableDevices() : juce::MidiOutput::getAvailableDevices())
        names.add(device.name);
    return names;
}
juce::StringArray JuceDeviceBackend::channelNames(bool input) const {
    if (!isOpen()) return {};
    return input ? device_->getInputChannelNames() : device_->getOutputChannelNames();
}
juce::String JuceDeviceBackend::description() const {
    if (!isOpen())
        return "Audio off";
    return device_->getName() + " | " + juce::String(device_->getCurrentSampleRate(), 0) +
           " Hz | " + juce::String(device_->getCurrentBufferSizeSamples()) + " samples";
}
} // namespace bessel::desktop

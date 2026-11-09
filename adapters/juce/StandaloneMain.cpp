#include "JuceDeviceBackend.hpp"
#include <iostream>
#include <string_view>

namespace bessel::desktop {
namespace {
class MainContent final : public juce::Component, private juce::Timer {
  public:
    MainContent() : backend_(processor_), session_(backend_) {
        title_.setText("BESSEL", juce::dontSendNotification);
        title_.setFont(juce::FontOptions(30.0f, juce::Font::bold));
        subtitle_.setText("Amp Modeling & Multi-Effects", juce::dontSendNotification);
        inputLabel_.setText("Input device", juce::dontSendNotification);
        outputLabel_.setText("Output device", juce::dontSendNotification);
        input_.setTextToShowWhenEmpty("Default input", juce::Colours::grey);
        output_.setTextToShowWhenEmpty("Default output", juce::Colours::grey);
        rateLabel_.setText("Sample rate", juce::dontSendNotification);
        blockLabel_.setText("Buffer", juce::dontSendNotification);
        routingLabel_.setText("Channels", juce::dontSendNotification);
        for (auto rate : {44100, 48000, 96000})
            rate_.addItem(juce::String(rate) + " Hz", rate);
        for (auto size : {64, 128, 256, 512})
            block_.addItem(juce::String(size) + " samples", size);
        routing_.addItem("Mono to Mono", 1);
        routing_.addItem("Mono to Stereo", 2);
        routing_.addItem("Stereo to Stereo", 3);
        rate_.setSelectedId(48000);
        block_.setSelectedId(128);
        routing_.setSelectedId(3);
        apply_.setButtonText("Apply settings");
        enable_.setButtonText("Enable audio");
        disable_.setButtonText("Disable audio");
        gainLabel_.setText("Gain", juce::dontSendNotification);
        gain_.setRange(0, 2, .01);
        gain_.setValue(1, juce::dontSendNotification);
        gain_.setTextValueSuffix(" x");
        gain_.setSliderStyle(juce::Slider::LinearHorizontal);
        gain_.setTextBoxStyle(juce::Slider::TextBoxRight, false, 70, 24);
        for (auto *component : std::initializer_list<juce::Component *>{
                 &title_, &subtitle_, &status_, &detail_, &inputLabel_, &input_, &outputLabel_,
                 &output_, &rateLabel_, &rate_, &blockLabel_, &block_, &routingLabel_, &routing_,
                 &apply_, &enable_, &disable_, &gainLabel_, &gain_})
            addAndMakeVisible(component);
        const auto changed = [this] {
            applied_ = false;
            uiError_.clear();
            refresh();
        };
        input_.onTextChange = changed;
        output_.onTextChange = changed;
        rate_.onChange = changed;
        block_.onChange = changed;
        routing_.onChange = changed;
        apply_.onClick = [this] {
            DeviceSettings settings;
            settings.inputName = input_.getText().toStdString();
            settings.outputName = output_.getText().toStdString();
            settings.sampleRate = rate_.getSelectedId();
            settings.bufferFrames = static_cast<std::uint32_t>(block_.getSelectedId());
            settings.inputChannels = routing_.getSelectedId() == 3 ? 2 : 1;
            settings.outputChannels = routing_.getSelectedId() == 1 ? 1 : 2;
            applied_ = session_.configure(std::move(settings));
            uiError_ = applied_ ? juce::String{} : juce::String("Check the audio settings");
            refresh();
        };
        enable_.onClick = [this] {
            if (applied_ && !session_.enable())
                uiError_ = session_.error();
            else
                uiError_.clear();
            refresh();
        };
        disable_.onClick = [this] {
            session_.disable();
            uiError_.clear();
            refresh();
        };
        gain_.onValueChange = [this] {
            const auto normalized = static_cast<float>((gain_.getValue() + 16) / 32);
            processor_.getParameters()[0]->setValueNotifyingHost(normalized);
        };
        setSize(600, 430);
        refresh();
        startTimer(500);
    }
    ~MainContent() override {
        stopTimer();
        session_.disable();
    }
    void paint(juce::Graphics &graphics) override { graphics.fillAll(juce::Colour(0xff161b22)); }
    void resized() override {
        auto area = getLocalBounds().reduced(24);
        title_.setBounds(area.removeFromTop(42));
        subtitle_.setBounds(area.removeFromTop(24));
        area.removeFromTop(12);
        status_.setBounds(area.removeFromTop(26));
        detail_.setBounds(area.removeFromTop(34));
        const auto row = [&](juce::Label &label, juce::Component &field) {
            auto line = area.removeFromTop(32);
            label.setBounds(line.removeFromLeft(120));
            field.setBounds(line.reduced(0, 3));
        };
        row(inputLabel_, input_);
        row(outputLabel_, output_);
        auto line = area.removeFromTop(56);
        auto first = line.removeFromLeft(170), second = line.removeFromLeft(170);
        rateLabel_.setBounds(first.removeFromTop(24));
        rate_.setBounds(first.reduced(0, 2));
        blockLabel_.setBounds(second.removeFromTop(24));
        block_.setBounds(second.reduced(0, 2));
        routingLabel_.setBounds(line.removeFromTop(24));
        routing_.setBounds(line.reduced(0, 2));
        area.removeFromTop(10);
        auto buttons = area.removeFromTop(32);
        apply_.setBounds(buttons.removeFromLeft(175).reduced(0, 2));
        buttons.removeFromLeft(10);
        enable_.setBounds(buttons.removeFromLeft(175).reduced(0, 2));
        buttons.removeFromLeft(10);
        disable_.setBounds(buttons.reduced(0, 2));
        area.removeFromTop(12);
        row(gainLabel_, gain_);
    }

  private:
    void refresh() {
        const bool active =
            session_.state() == DeviceSessionState::active && backend_.isStreaming();
        status_.setText(active ? "Audio on" : "Audio off", juce::dontSendNotification);
        status_.setColour(juce::Label::textColourId,
                          active ? juce::Colours::lightgreen : juce::Colours::white);
        const auto details =
            active                  ? backend_.description()
            : uiError_.isNotEmpty() ? uiError_
            : applied_ ? juce::String("Settings ready. Enable audio when your devices are ready.")
                       : juce::String("Choose your settings and apply them. Audio stays off.");
        detail_.setText(details, juce::dontSendNotification);
        for (auto *component : std::initializer_list<juce::Component *>{
                 &input_, &output_, &rate_, &block_, &routing_, &apply_})
            component->setEnabled(!active);
        enable_.setEnabled(!active && applied_);
        disable_.setEnabled(active || backend_.hasDevice());
    }
    void timerCallback() override {
        if (session_.state() == DeviceSessionState::active && !backend_.isStreaming()) {
            session_.disable();
            uiError_ = "Audio device stopped. Enable audio to retry.";
        }
        refresh();
    }
    BesselProcessor processor_;
    JuceDeviceBackend backend_;
    DeviceSession session_;
    juce::Label title_, subtitle_, status_, detail_, inputLabel_, outputLabel_, rateLabel_,
        blockLabel_, routingLabel_, gainLabel_;
    juce::TextEditor input_, output_;
    juce::ComboBox rate_, block_, routing_;
    juce::TextButton apply_, enable_, disable_;
    juce::Slider gain_;
    bool applied_{};
    juce::String uiError_;
};

class MainWindow final : public juce::DocumentWindow {
  public:
    MainWindow() : DocumentWindow("BESSEL Development", juce::Colour(0xff161b22), allButtons) {
        setUsingNativeTitleBar(true);
        setContentOwned(new MainContent, true);
        setResizable(false, false);
        centreWithSize(getWidth(), getHeight());
        setVisible(true);
    }
    void closeButtonPressed() override {
        juce::JUCEApplication::getInstance()->systemRequestedQuit();
    }
};
} // namespace

class StandaloneApplication final : public juce::JUCEApplication {
  public:
    const juce::String getApplicationName() override { return "BESSEL Development"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }
    bool moreThanOneInstanceAllowed() override { return false; }
    void initialise(const juce::String &) override { window_ = std::make_unique<MainWindow>(); }
    void shutdown() override { window_.reset(); }
    void systemRequestedQuit() override { quit(); }

  private:
    std::unique_ptr<MainWindow> window_;
};
} // namespace bessel::desktop

JUCE_CREATE_APPLICATION_DEFINE(bessel::desktop::StandaloneApplication)

int main(int argc, char *argv[]) {
    // The offline device-closed check needs no AppKit/WindowServer connection.
    // Normal launches use the standard JUCE application entry and real window.
    if (argc == 2 && std::string_view(argv[1]) == "--verify-closed") {
        bessel::desktop::BesselProcessor processor;
        bessel::desktop::JuceDeviceBackend backend(processor);
        bessel::desktop::DeviceSession session(backend);
        const bool closed = session.state() == bessel::desktop::DeviceSessionState::closed &&
                            !backend.hasDevice() && !backend.isOpen() && !backend.isStreaming();
        std::cout << "{\"deviceClosed\":" << (closed ? "true" : "false") << ",\"streaming\":false}"
                  << std::endl;
        return closed ? 0 : 1;
    }
    juce::JUCEApplicationBase::createInstance = &juce_CreateApplication;
    return juce::JUCEApplicationBase::main(argc, const_cast<const char **>(argv));
}

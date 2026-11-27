#include "JuceDeviceBackend.hpp"
#include "BesselEditor.hpp"
#include "GlobalSetup.hpp"
#include <iostream>
#include <regex>
#include <string_view>

namespace bessel::desktop {
namespace {
class SettingsPanel final : public juce::Component {
    void paint(juce::Graphics &g) override { g.fillAll(juce::Colour(0xff161b22)); }
};
class MainContent final : public juce::Component, private juce::Timer {
  public:
    MainContent() : editor_(processor_), backend_(processor_), session_(backend_) {
        editor_.setResizable(false, false);
        addAndMakeVisible(editor_);
        addChildComponent(settingsPanel_);
        editor_.setGlobalSetupCallback([this] {
            settingsVisible_ = !settingsVisible_;
            if (settingsVisible_) fillDevices(); // The lists are read when the panel opens.
            refresh();
            resized();
        });
        // The editor's IN / OUT menus pick the sound card channels too: the same choice as the
        // rows on this page, applied the same way (Apply), and only while audio is off.
        editor_.setDeviceChannels({
            [this](bool input, std::int32_t pair) {
                juce::StringArray texts;
                if (pair < 0 || pair >= static_cast<std::int32_t>(devicePairs)) return texts;
                const auto &box = (input ? inputRows_ : outputRows_)[static_cast<std::size_t>(pair)].port;
                for (int i = 0; i < box.getNumItems(); ++i) texts.add(box.getItemText(i));
                return texts;
            },
            [this](bool input, std::int32_t pair) {
                if (pair < 0 || pair >= static_cast<std::int32_t>(devicePairs)) return -1;
                return (input ? inputRows_ : outputRows_)[static_cast<std::size_t>(pair)].port.getSelectedId() - 2;
            },
            [this](bool input, std::int32_t pair, std::int32_t start) -> juce::String {
                if (pair < 0 || pair >= static_cast<std::int32_t>(devicePairs)) return "No such interface";
                const auto state = session_.state();
                if (state == DeviceSessionState::active || state == DeviceSessionState::opening)
                    return "Turn audio off first (Audio settings: Disable audio), then choose the channels";
                auto &box = (input ? inputRows_ : outputRows_)[static_cast<std::size_t>(pair)].port;
                const auto before = box.getSelectedId();
                box.setSelectedId(start + 2, juce::dontSendNotification);
                apply_.onClick();
                if (applied_) return {};
                box.setSelectedId(before, juce::dontSendNotification); // Not applied: shown as before.
                return uiError_.isEmpty() ? juce::String("Check the audio settings") : uiError_;
            }});
        inputLabel_.setText("Input device", juce::dontSendNotification);
        outputLabel_.setText("Output device", juce::dontSendNotification);
        input_.setTooltip("The audio interface to play from. System default follows macOS Sound settings.");
        midiLabel_.setText("MIDI input", juce::dontSendNotification);
        midiInput_.setTextToShowWhenEmpty("None (type the MIDI device's name)", juce::Colours::grey);
        midiInput_.setTooltip("For the Control Map: opened with the audio device on Enable audio");
        midiOutput_.setComponentID("midiOutput");
        midiOutput_.setTextToShowWhenEmpty("MIDI output: none (type its name)", juce::Colours::grey);
        midiOutput_.setTooltip("Scene MIDI goes out here (never what came in); opened on Enable audio. "
                               "If it is the MIDI input's device and that echoes, a Scene's PC comes back as a preset change.");
        midiOutput_.onTextChange = [this] { changed(); };
        settingsPanel_.addAndMakeVisible(midiOutput_);
        clock_.setText("Clock: the interface's own driver sets it; BESSEL cannot read whether it is locked",
                       juce::dontSendNotification);
        clock_.setColour(juce::Label::textColourId, juce::Colours::grey);
        settingsPanel_.addAndMakeVisible(clock_);
        muteOutput_.setComponentID("muteOutput");
        muteOutput_.setTooltip("Silence every output now (not kept: BESSEL always opens unmuted)");
        muteOutput_.onClick = [this] { backend_.bridge().setOutputMuted(muteOutput_.getToggleState()); };
        clearPeaks_.setComponentID("clearPeaks");
        clearPeaks_.setTooltip("Start the highest-level readings again (the output stays as it is)");
        clearPeaks_.onClick = [this] {
            heldIn_ = {};
            heldOut_ = {};
            refresh();
        };
        settingsPanel_.addAndMakeVisible(muteOutput_);
        settingsPanel_.addAndMakeVisible(clearPeaks_);
        output_.setTooltip("The audio interface to play to. System default follows macOS Sound settings.");
        rateLabel_.setText("Sample rate", juce::dontSendNotification);
        blockLabel_.setText("Buffer", juce::dontSendNotification);
        routingLabel_.setText("Main pair", juce::dontSendNotification);
        mappingLabel_.setText("Each IN and OUT of the grid rows plays from / to the device channels "
                              "chosen here. This belongs to this computer, not to presets.",
                              juce::dontSendNotification);
        for (std::size_t pair = 0; pair < devicePairs; ++pair)
            for (const bool input : {true, false}) {
                auto &row = (input ? inputRows_ : outputRows_)[pair];
                row.name.setText((input ? "IN" : "OUT") + juce::String(static_cast<int>(pair) + 1),
                                 juce::dontSendNotification);
                row.port.setComponentID((input ? "routeIn" : "routeOut") + juce::String(static_cast<int>(pair) + 1));
                row.port.setTooltip(juce::String("Device ") + (input ? "inputs " : "outputs ") +
                                    "for this " + (input ? "IN" : "OUT") +
                                    ". Not connected: it reads silence / goes nowhere.");
                row.port.onChange = [this] { changed(); };
                for (auto *component : std::initializer_list<juce::Component *>{&row.name, &row.port, &row.level})
                    settingsPanel_.addAndMakeVisible(component);
            }
        settingsPanel_.addAndMakeVisible(mappingLabel_);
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
        fillPorts();
        // Defaults first (IN1 / OUT1 on channels 1+2, the rest not connected), then the saved choice.
        for (std::size_t pair = 0; pair < devicePairs; ++pair) {
            inputRows_[pair].port.setSelectedId(pair == 0 ? 2 : 1, juce::dontSendNotification);
            outputRows_[pair].port.setSelectedId(pair == 0 ? 2 : 1, juce::dontSendNotification);
        }
        restore(GlobalSetup().read().device);
        // Global Setup: input trims and the monitor EQ, applied at once and kept.
        trimLabel_.setText("Input trim (dB, -12 to 12), apart from any preset's input level", juce::dontSendNotification);
        eqLabel_.setText("Monitor EQ on OUT1: frequency (Hz), gain (dB), Q for each band", juce::dontSendNotification);
        settingsPanel_.addAndMakeVisible(trimLabel_);
        settingsPanel_.addAndMakeVisible(eqLabel_);
        for (std::size_t pair = 0; pair < devicePairs; ++pair) {
            trimFields_[pair].setComponentID("inputTrim" + juce::String(static_cast<int>(pair) + 1));
            trimFields_[pair].onReturnKey = [this] { commitGlobal(); };
            trimFields_[pair].onFocusLost = [this] { commitGlobal(); };
            settingsPanel_.addAndMakeVisible(trimFields_[pair]);
        }
        for (auto &band : eqFields_)
            for (auto &field : band) {
                field.onReturnKey = [this] { commitGlobal(); };
                field.onFocusLost = [this] { commitGlobal(); };
                settingsPanel_.addAndMakeVisible(field);
            }
        eqOn_.setComponentID("monitorEqOn");
        eqOn_.onClick = [this] { commitGlobal(); };
        settingsPanel_.addAndMakeVisible(eqOn_);
        defaults_.setComponentID("globalDefaults");
        defaults_.setTooltip("Input trims, monitor EQ and the tuner back to their defaults (the device choice stays)");
        defaults_.onClick = [this] {
            GlobalSetup setup;
            auto global = setup.read();
            const GlobalSettings fresh;
            global.inputTrimDb = fresh.inputTrimDb;
            global.monitorEqOn = fresh.monitorEqOn;
            global.monitorEq = fresh.monitorEq;
            global.tunerReference = fresh.tunerReference;
            global.tunerMutes = fresh.tunerMutes;
            if (!setup.write(global)) uiError_ = "Global Setup could not be saved";
            processor_.setTunerReference(global.tunerReference);
            processor_.setTunerMutes(global.tunerMutes);
            showGlobal(global);
            refresh();
        };
        settingsPanel_.addAndMakeVisible(defaults_);
        tunerDisplay_.setComponentID("tunerAndDisplay");
        tunerDisplay_.onClick = [this] {
            settingsVisible_ = false;
            refresh();
            resized();
            editor_.showGlobalPanel();
        };
        settingsPanel_.addAndMakeVisible(tunerDisplay_);
        showGlobal(GlobalSetup().read());
        apply_.setButtonText("Apply settings");
        enable_.setButtonText("Enable audio");
        disable_.setButtonText("Disable audio");
        for (auto *component : std::initializer_list<juce::Component *>{
                 &status_, &detail_, &inputLabel_, &input_, &outputLabel_,
                 &output_, &midiLabel_, &midiInput_, &rateLabel_, &rate_, &blockLabel_, &block_,
                 &routingLabel_, &routing_, &apply_, &enable_, &disable_})
            settingsPanel_.addAndMakeVisible(component);
        input_.onChange = [this] { changed(); };
        output_.onChange = [this] { changed(); };
        midiInput_.onTextChange = [this] { changed(); };
        rate_.onChange = [this] { changed(); };
        block_.onChange = [this] { changed(); };
        routing_.onChange = [this] {
            fillPorts();
            changed();
        };
        apply_.onClick = [this] {
            DeviceSettings settings;
            // Item 1 is the system default (an empty name), the others are the devices by name.
            const auto name = [](const juce::ComboBox &box) {
                const auto text = box.getText();
                return box.getSelectedId() > 1
                    ? (text.endsWith(" (not found)") ? text.dropLastCharacters(12) : text).toStdString()
                    : std::string{};
            };
            settings.inputName = name(input_);
            settings.outputName = name(output_);
            settings.midiInputName = midiInput_.getText().trim().toStdString();
            settings.midiOutputName = midiOutput_.getText().trim().toStdString();

            settings.sampleRate = rate_.getSelectedId();
            settings.bufferFrames = static_cast<std::uint32_t>(block_.getSelectedId());
            settings.inputChannels = routing_.getSelectedId() == 3 ? 2 : 1;
            settings.outputChannels = routing_.getSelectedId() == 1 ? 1 : 2;
            // Item 1 is "Not connected", item k + 2 starts at device channel k.
            for (std::size_t pair = 0; pair < devicePairs; ++pair) {
                settings.inputStarts[pair] = inputRows_[pair].port.getSelectedId() - 2;
                settings.outputStarts[pair] = outputRows_[pair].port.getSelectedId() - 2;
            }
            applied_ = session_.configure(settings);
            if (applied_) { // Kept for the next launch (Global Setup), not opened then.
                GlobalSetup setup;
                auto global = setup.read();
                global.device = std::move(settings);
                setup.write(global);
            }
            uiError_ = applied_ ? juce::String{} : juce::String("Check the audio settings");
            refresh();
        };
        enable_.onClick = [this] {
            heldIn_ = {};
            heldOut_ = {};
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
        setSize(editor_.getWidth(), editor_.getHeight()); // Global Setup > Display's window size.
        refresh();
        startTimer(100);
    }
    ~MainContent() override {
        stopTimer();
        session_.disable();
    }
    void paint(juce::Graphics &graphics) override { graphics.fillAll(juce::Colour(0xff161b22)); }
    // The editor asked for another size (Global Setup > Display): the window follows it.
    void childBoundsChanged(juce::Component *child) override {
        if (child == &editor_ && editor_.getBounds() != getLocalBounds()) setSize(editor_.getWidth(), editor_.getHeight());
    }
    void resized() override {
        editor_.setBounds(getLocalBounds());
        settingsPanel_.setBounds(getLocalBounds().removeFromBottom(600));
        auto area = settingsPanel_.getLocalBounds().reduced(24, 12);
        status_.setBounds(area.removeFromTop(26));
        detail_.setBounds(area.removeFromTop(34));
        const auto row = [&](juce::Label &label, juce::Component &field) {
            auto line = area.removeFromTop(32);
            label.setBounds(line.removeFromLeft(120));
            field.setBounds(line.reduced(0, 3));
        };
        row(inputLabel_, input_);
        row(outputLabel_, output_);
        {
            auto line = area.removeFromTop(32);
            midiLabel_.setBounds(line.removeFromLeft(120));
            midiInput_.setBounds(line.removeFromLeft(line.getWidth() / 2).reduced(0, 3));
            midiOutput_.setBounds(line.reduced(6, 3));
        }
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
        area.removeFromTop(8);
        mappingLabel_.setBounds(area.removeFromTop(24));
        auto inputs = area.removeFromLeft(area.getWidth() / 2), outputs = area;
        for (std::size_t pair = 0; pair < devicePairs; ++pair)
            for (const bool input : {true, false}) {
                auto &row = (input ? inputRows_ : outputRows_)[pair];
                auto line = (input ? inputs : outputs).removeFromTop(30);
                row.name.setBounds(line.removeFromLeft(48));
                row.level.setBounds(line.removeFromRight(170));
                row.port.setBounds(line.reduced(4, 3));
            }
        auto global = area.withTrimmedTop(static_cast<int>(devicePairs) * 30 + 8);
        global.setX(inputs.getX());
        global.setWidth(settingsPanel_.getWidth() - 48);
        trimLabel_.setBounds(global.removeFromTop(22));
        auto trims = global.removeFromTop(30);
        for (auto &field : trimFields_) field.setBounds(trims.removeFromLeft(90).reduced(4, 3));
        defaults_.setBounds(trims.removeFromRight(160).reduced(0, 2));
        tunerDisplay_.setBounds(trims.removeFromRight(170).reduced(4, 2));
        {
            auto line = global.removeFromBottom(28);
            muteOutput_.setBounds(line.removeFromLeft(130));
            clearPeaks_.setBounds(line.removeFromLeft(120).reduced(4, 2));
            clock_.setBounds(line);
        }
        eqLabel_.setBounds(global.removeFromTop(22));
        auto eq = global.removeFromTop(30);
        eqOn_.setBounds(eq.removeFromLeft(140));
        for (auto &band : eqFields_) {
            for (auto &field : band) field.setBounds(eq.removeFromLeft(70).reduced(3, 3));
            eq.removeFromLeft(16);
        }
    }

  private:
    void refresh() {
        settingsPanel_.setVisible(settingsVisible_);
        for (auto *component : std::initializer_list<juce::Component *>{
                 &status_, &detail_, &inputLabel_, &input_, &outputLabel_, &output_,
                 &midiLabel_, &midiInput_, &rateLabel_, &rate_, &blockLabel_, &block_,
                 &routingLabel_, &routing_, &apply_, &enable_, &disable_})
            component->setVisible(settingsVisible_);
        const bool active =
            session_.state() == DeviceSessionState::active && backend_.isStreaming();
        status_.setText(active ? "Audio on" : "Audio off", juce::dontSendNotification);
        status_.setColour(juce::Label::textColourId,
                          active ? juce::Colours::lightgreen : juce::Colours::white);
        juce::String shared;
        for (const auto &conflict : backend_.conflicts()) shared << "  " << conflict;
        // Before Apply: the rate and buffer now and after it; once on, the device's own (read back).
        const auto chosen = juce::String(rate_.getSelectedId()) + " Hz / " + juce::String(block_.getSelectedId()) + " samples";
        const auto& now = session_.settings();
        const auto current = session_.state() != DeviceSessionState::configured
                                 ? juce::String("none applied")
                                 : juce::String(static_cast<int>(now.sampleRate)) + " Hz / " +
                                       juce::String(static_cast<int>(now.bufferFrames)) + " samples";
        const auto details =
            active                  ? "Actual: " + backend_.description() +
                                          (backend_.midiInputName().isNotEmpty()
                                               ? " | MIDI in " + backend_.midiInputName() : juce::String{}) +
                                          (backend_.midiOutputName().isNotEmpty()
                                               ? " | MIDI out " + backend_.midiOutputName() : juce::String{}) + shared +
                                          (backend_.midiOutputName().isNotEmpty() &&
                                                   backend_.midiOutputName() == backend_.midiInputName()
                                               ? juce::String(" | MIDI in and out are one device: if it echoes, a Scene's PC "
                                                              "comes back as a preset change")
                                               : juce::String{})
            : uiError_.isNotEmpty() ? uiError_
            : applied_ ? "Settings ready (" + chosen + "). Enable audio when your devices are ready."
                       : "Now: " + current + ". After Apply: " + chosen + ". Audio stays off.";
        detail_.setText(details, juce::dontSendNotification);
        for (auto *component : std::initializer_list<juce::Component *>{
                 &input_, &output_, &midiInput_, &midiOutput_, &rate_, &block_, &routing_, &apply_})
            component->setEnabled(!active);
        mappingLabel_.setVisible(settingsVisible_);
        const auto inputNames = backend_.channelNames(true), outputNames = backend_.channelNames(false);
        const auto inputPeaks = backend_.bridge().takeInputPeaks();
        const auto outputPeaks = backend_.bridge().takeOutputPeaks();
        for (std::size_t pair = 0; pair < devicePairs; ++pair)
            for (const bool input : {true, false}) {
                auto &row = (input ? inputRows_ : outputRows_)[pair];
                for (auto *component : std::initializer_list<juce::Component *>{&row.name, &row.port, &row.level})
                    component->setVisible(settingsVisible_);
                row.port.setEnabled(!active);
                // Channel names come from the device, so only once it is open.
                const auto start = row.port.getSelectedId() - 2;
                const auto &names = input ? inputNames : outputNames;
                juce::String text;
                if (active && start >= 0) {
                    const auto peak = (input ? inputPeaks : outputPeaks)[pair];
                    auto &held = (input ? heldIn_ : heldOut_)[pair];
                    held = std::max(held, peak);
                    const auto db = [](float v) { return v > 0 ? juce::String(juce::Decibels::gainToDecibels(v), 1) : juce::String("-inf"); };
                    text = db(peak) + " (max " + db(held) + ") dBFS" +
                           (!input && muteOutput_.getToggleState() ? juce::String("  muted") : juce::String{}) +
                           (start < names.size() ? "  " + names[start] : juce::String{});
                }
                row.level.setText(text, juce::dontSendNotification);
            }
        enable_.setEnabled(!active && applied_);
        disable_.setEnabled(active || backend_.hasDevice());
    }
    void timerCallback() override {
        // Global Setup changed elsewhere (an import, another BESSEL): shown and applied here,
        // so a later edit here does not put the old values back.
        const auto *focused = juce::Component::getCurrentlyFocusedComponent();
        if (!(focused && settingsPanel_.isParentOf(focused)) && GlobalSetup().file().getLastModificationTime() != globalSeen_) {
            const auto global = GlobalSetup().read();
            processor_.setTunerReference(global.tunerReference);
            processor_.setTunerMutes(global.tunerMutes);
            showGlobal(global);
        }
        if (session_.state() == DeviceSessionState::active && !backend_.isStreaming()) {
            session_.disable();
            uiError_ = "Audio device stopped. Enable audio to retry.";
        }
        refresh();
    }
    // Not part of a preset: device channels of each logical pair.
    struct PortRow {
        juce::Label name, level;
        juce::ComboBox port;
    };
    // The devices of this computer; the one chosen before stays chosen when it is still there.
    void fillDevices() {
        for (const bool input : {true, false}) {
            auto &box = input ? input_ : output_;
            const auto chosen = box.getSelectedId() > 1 ? box.getText().upToLastOccurrenceOf(" (not found)", false, false)
                                                        : juce::String{};
            box.clear(juce::dontSendNotification);
            box.addItem("System default", 1);
            const auto names = JuceDeviceBackend::deviceNames(input);
            for (int i = 0; i < names.size(); ++i) box.addItem(names[i], i + 2);
            const auto at = names.indexOf(chosen);
            if (at >= 0) box.setSelectedId(at + 2, juce::dontSendNotification);
            else if (chosen.isNotEmpty()) { // Chosen before and gone now: shown, not silently replaced.
                box.addItem(chosen + " (not found)", names.size() + 2);
                box.setSelectedId(names.size() + 2, juce::dontSendNotification);
            } else box.setSelectedId(1, juce::dontSendNotification);
        }
    }
    // Global Setup's trims and monitor EQ: shown, and handed to the audio callback.
    void showGlobal(const GlobalSettings &global) {
        globalShown_ = global;
        globalSeen_ = GlobalSetup().file().getLastModificationTime();
        for (std::size_t pair = 0; pair < devicePairs; ++pair)
            trimFields_[pair].setText(juce::String(global.inputTrimDb[pair], 1), juce::dontSendNotification);
        for (std::size_t b = 0; b < monitorBands; ++b) {
            eqFields_[b][0].setText(juce::String(global.monitorEq[b].frequencyHz, 0), juce::dontSendNotification);
            eqFields_[b][1].setText(juce::String(global.monitorEq[b].gainDb, 1), juce::dontSendNotification);
            eqFields_[b][2].setText(juce::String(global.monitorEq[b].q, 2), juce::dontSendNotification);
        }
        eqOn_.setToggleState(global.monitorEqOn, juce::dontSendNotification);
        backend_.bridge().setInputTrims(global.inputTrimDb);
        backend_.bridge().setMonitorEq(global.monitorEqOn, global.monitorEq);
    }
    // Typed values, checked as numbers in range; anything else puts the stored values back.
    void commitGlobal() {
        auto next = globalShown_;
        const auto number = [](const juce::TextEditor &field, float low, float high) -> std::optional<float> {
            const auto text = field.getText().trim();
            if (!std::regex_match(text.toStdString(), std::regex("-?[0-9]+(\\.[0-9]+)?"))) return std::nullopt;
            const auto v = text.getFloatValue();
            return std::isfinite(v) && v >= low && v <= high ? std::optional{v} : std::nullopt;
        };
        bool ok = true;
        for (std::size_t pair = 0; pair < devicePairs; ++pair) {
            const auto v = number(trimFields_[pair], -inputTrimLimitDb, inputTrimLimitDb);
            ok &= v.has_value();
            if (v) next.inputTrimDb[pair] = *v;
        }
        for (std::size_t b = 0; b < monitorBands; ++b) {
            const auto f = number(eqFields_[b][0], 20, 20000), g = number(eqFields_[b][1], -monitorGainLimitDb, monitorGainLimitDb),
                       q = number(eqFields_[b][2], .1f, 10);
            ok &= f && g && q;
            if (f && g && q) next.monitorEq[b] = {*f, *g, *q};
        }
        next.monitorEqOn = eqOn_.getToggleState();
        if (!ok) uiError_ = "Trims are -12 to 12 dB; EQ bands 20-20000 Hz, -12 to 12 dB, Q 0.1-10";
        if (next == globalShown_) { showGlobal(next); refresh(); return; } // Nothing changed.
        GlobalSetup setup;
        auto stored = setup.read();
        stored.inputTrimDb = next.inputTrimDb;
        stored.monitorEqOn = next.monitorEqOn;
        stored.monitorEq = next.monitorEq;
        if (!setup.write(stored)) uiError_ = "Global Setup could not be saved";
        else if (ok) uiError_.clear();
        showGlobal(next);
        refresh();
    }
    // The choice saved last, shown again; audio stays off until Enable audio.
    void restore(const std::optional<DeviceSettings> &saved) {
        if (!saved) return;
        for (const bool input : {true, false}) {
            const auto &name = input ? saved->inputName : saved->outputName;
            auto &box = input ? input_ : output_;
            box.clear(juce::dontSendNotification);
            box.addItem("System default", 1);
            if (!name.empty()) box.addItem(juce::String(name), 2); // Checked when the panel opens.
            box.setSelectedId(name.empty() ? 1 : 2, juce::dontSendNotification);
        }
        midiInput_.setText(juce::String(saved->midiInputName), juce::dontSendNotification);
        midiOutput_.setText(juce::String(saved->midiOutputName), juce::dontSendNotification);
        rate_.setSelectedId(static_cast<int>(saved->sampleRate), juce::dontSendNotification);
        block_.setSelectedId(static_cast<int>(saved->bufferFrames), juce::dontSendNotification);
        routing_.setSelectedId(saved->inputChannels == 2 ? 3 : saved->outputChannels == 2 ? 2 : 1,
                               juce::dontSendNotification);
        fillPorts();
        for (std::size_t pair = 0; pair < devicePairs; ++pair) {
            inputRows_[pair].port.setSelectedId(saved->inputStarts[pair] + 2, juce::dontSendNotification);
            outputRows_[pair].port.setSelectedId(saved->outputStarts[pair] + 2, juce::dontSendNotification);
        }
    }
    void changed() {
        applied_ = false;
        uiError_.clear();
        refresh();
    }
    // Device channel choices; the main pair is as wide as the main-pair
    // setting, the other pairs are stereo. Channel numbers only: the device's own channel
    // names are known once it is open.
    void fillPorts() {
        const bool monoIn = routing_.getSelectedId() != 3, monoOut = routing_.getSelectedId() == 1;
        for (std::size_t pair = 0; pair < devicePairs; ++pair)
            for (const bool input : {true, false}) {
                auto &box = (input ? inputRows_ : outputRows_)[pair].port;
                const auto selected = box.getSelectedId();
                const bool mono = pair == 0 && (input ? monoIn : monoOut);
                box.clear(juce::dontSendNotification);
                box.addItem("Not connected", 1);
                for (int channel = 1; channel <= 32; ++channel)
                    box.addItem(juce::String(input ? "Inputs " : "Outputs ") + juce::String(channel) +
                                    (mono ? juce::String{} : "+" + juce::String(channel + 1)),
                                channel + 1);
                if (selected) box.setSelectedId(selected, juce::dontSendNotification);
            }
    }
    BesselProcessor processor_{BesselProcessor::Interfaces::standalone, true};
    BesselEditor editor_;
    SettingsPanel settingsPanel_;
    JuceDeviceBackend backend_;
    DeviceSession session_;
    juce::Label status_, detail_, inputLabel_, outputLabel_, midiLabel_, rateLabel_,
        blockLabel_, routingLabel_;
    juce::ComboBox input_, output_;
    juce::TextEditor midiInput_, midiOutput_;
    juce::Label clock_;
    juce::ToggleButton muteOutput_{"Mute output"};
    juce::TextButton clearPeaks_{"Clear peaks"};
    std::array<float, devicePairs> heldIn_{}, heldOut_{}; // Highest readings since Clear peaks.
    juce::ComboBox rate_, block_, routing_;
    juce::TextButton apply_, enable_, disable_;
    juce::Label mappingLabel_;
    std::array<PortRow, devicePairs> inputRows_, outputRows_;
    juce::Label trimLabel_, eqLabel_;
    std::array<juce::TextEditor, devicePairs> trimFields_;
    std::array<std::array<juce::TextEditor, 3>, monitorBands> eqFields_;
    juce::ToggleButton eqOn_{"Monitor EQ on"};
    juce::TextButton defaults_{"Restore defaults"}, tunerDisplay_{"Tuner and display..."};
    GlobalSettings globalShown_;
    juce::Time globalSeen_; // The Global Setup file's time when last shown.
    bool settingsVisible_{};
    bool applied_{};
    juce::String uiError_;
};

class MainWindow final : public juce::DocumentWindow {
  public:
    MainWindow() : DocumentWindow("BESSEL Development", juce::Colour(0xff161b22), allButtons) {
        setUsingNativeTitleBar(true);
        setContentOwned(new MainContent, true);
        setResizable(true, false);
        setResizeLimits(600, 600, 1800, 1500);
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
        bessel::desktop::BesselProcessor processor(bessel::desktop::BesselProcessor::Interfaces::standalone, true);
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

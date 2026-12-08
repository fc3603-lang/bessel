#include "JuceDeviceBackend.hpp"
#include "BesselEditor.hpp"
#include "GlobalSetup.hpp"
#include "GlobalPanel.hpp"
#include "Appearance.hpp"
#include <iostream>
#include <regex>
#include <string_view>

namespace bessel::desktop {
namespace {
const juce::String notFound{" (not found)"};
constexpr const char *systemDefault = "System default", *noMidi = "None";
// The device sections of Global Setup (12-08). Every choice applies at once and is saved; the saved
// choice opens again at launch (deviceStartup). Nothing is ever switched to another device by itself.
class MainContent final : public juce::Component, private juce::Timer {
  public:
    MainContent() : editor_(processor_), backend_(processor_), session_(backend_) {
        editor_.setResizable(false, false);
        addAndMakeVisible(editor_);
        editor_.setGlobalSetupCallback([this] { // The device lists are read again when it opens.
            fillDevices();
            refresh();
        });
        // The editor's IN / OUT menus pick the sound card channels too: the same choice as the
        // Channels rows, applied the same way (at once, the device opened again).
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
                auto &box = (input ? inputRows_ : outputRows_)[static_cast<std::size_t>(pair)].port;
                const auto before = box.getSelectedId();
                if (before == start + 2) return {};
                const bool wasOn = audioOn_.getToggleState(), wasAwaiting = awaitingChoice_;
                box.setSelectedId(start + 2, juce::dontSendNotification);
                if (changed()) return {};
                const auto why = uiError_.isEmpty() ? juce::String("Check the audio settings") : uiError_;
                // Not taken: the choice before, as it was (on again if it was on).
                box.setSelectedId(before, juce::dontSendNotification);
                audioOn_.setToggleState(wasOn, juce::dontSendNotification);
                awaitingChoice_ = wasAwaiting;
                if (wasOn) applyNow();
                else refresh();
                return why;
            }});
        // Audio.
        audioOn_.setComponentID("audioOn");
        audioOn_.setTooltip("Turn the audio device on or off (on at launch when the saved devices are there)");
        audioOn_.onClick = [this] {
            awaitingChoice_ = false;
            if (audioOn_.getToggleState()) applyNow();
            else {
                session_.disable();
                uiError_.clear();
                refresh();
            }
        };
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
        inputLabel_.setText("Input device", juce::dontSendNotification);
        outputLabel_.setText("Output device", juce::dontSendNotification);
        input_.setComponentID("audioInput");
        output_.setComponentID("audioOutput");
        input_.setTooltip("The audio interface to play from. System default follows macOS Sound settings.");
        output_.setTooltip("The audio interface to play to. System default follows macOS Sound settings.");
        rateLabel_.setText("Sample rate", juce::dontSendNotification);
        blockLabel_.setText("Buffer", juce::dontSendNotification);
        routingLabel_.setText("Main pair", juce::dontSendNotification);
        for (auto rate : {44100, 48000, 96000}) rate_.addItem(juce::String(rate) + " Hz", rate);
        for (auto size : {64, 128, 256, 512}) block_.addItem(juce::String(size) + " samples", size);
        routing_.addItem("Mono to Mono", 1);
        routing_.addItem("Mono to Stereo", 2);
        routing_.addItem("Stereo to Stereo", 3);
        rate_.setSelectedId(48000);
        block_.setSelectedId(128);
        routing_.setSelectedId(3);
        clock_.setText("Clock: the interface's own driver sets it; BESSEL cannot read whether it is locked",
                       juce::dontSendNotification);
        for (auto *c : std::initializer_list<juce::Component *>{&status_, &audioOn_, &muteOutput_, &clearPeaks_, &detail_,
                                                               &inputLabel_, &input_, &outputLabel_, &output_, &rateLabel_,
                                                               &rate_, &blockLabel_, &block_, &routingLabel_, &routing_, &clock_})
            audioBody_.addAndMakeVisible(c);
        audioBody_.layout = [this](juce::Rectangle<int> area) {
            auto line = area.removeFromTop(28);
            status_.setBounds(line.removeFromLeft(80));
            audioOn_.setBounds(line.removeFromLeft(100));
            muteOutput_.setBounds(line.removeFromLeft(120));
            clearPeaks_.setBounds(line.removeFromLeft(110).reduced(0, 2));
            detail_.setBounds(area.removeFromTop(34));
            for (auto [label, box] : {std::pair<juce::Label *, juce::ComboBox *>{&inputLabel_, &input_}, {&outputLabel_, &output_}}) {
                line = area.removeFromTop(32);
                label->setBounds(line.removeFromLeft(110));
                box->setBounds(line.reduced(0, 3));
            }
            line = area.removeFromTop(56);
            auto first = line.removeFromLeft(150), second = line.removeFromLeft(150);
            rateLabel_.setBounds(first.removeFromTop(24));
            rate_.setBounds(first.reduced(0, 2).withTrimmedRight(10));
            blockLabel_.setBounds(second.removeFromTop(24));
            block_.setBounds(second.reduced(0, 2).withTrimmedRight(10));
            routingLabel_.setBounds(line.removeFromTop(24));
            routing_.setBounds(line.reduced(0, 2));
            clock_.setBounds(area.removeFromTop(22));
        };
        // Channels: which device channels each IN and OUT of the grid rows uses.
        mappingLabel_.setText("Each IN and OUT of the grid rows plays from / to the device channels "
                              "chosen here. This belongs to this computer, not to presets.",
                              juce::dontSendNotification);
        channelsBody_.addAndMakeVisible(mappingLabel_);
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
                    channelsBody_.addAndMakeVisible(component);
            }
        channelsBody_.layout = [this](juce::Rectangle<int> area) {
            mappingLabel_.setBounds(area.removeFromTop(36));
            for (const bool input : {true, false})
                for (auto &row : input ? inputRows_ : outputRows_) {
                    auto line = area.removeFromTop(30);
                    row.name.setBounds(line.removeFromLeft(48));
                    row.port.setBounds(line.removeFromLeft(190).reduced(0, 3));
                    row.level.setBounds(line.withTrimmedLeft(8));
                }
        };
        // MIDI: dropdowns of this computer's MIDI devices.
        midiInLabel_.setText("MIDI input", juce::dontSendNotification);
        midiOutLabel_.setText("MIDI output", juce::dontSendNotification);
        midiInput_.setComponentID("midiInput");
        midiOutput_.setComponentID("midiOutput");
        midiInput_.setTooltip("For the Control Map: opened with the audio device");
        midiOutput_.setTooltip("Scene MIDI goes out here (never what came in); opened with the audio device. "
                               "If it is the MIDI input's device and that echoes, a Scene's PC comes back as a preset change.");
        for (auto *c : std::initializer_list<juce::Component *>{&midiInLabel_, &midiInput_, &midiOutLabel_, &midiOutput_})
            midiBody_.addAndMakeVisible(c);
        midiBody_.layout = [this](juce::Rectangle<int> area) {
            for (auto [label, box] : {std::pair<juce::Label *, juce::ComboBox *>{&midiInLabel_, &midiInput_}, {&midiOutLabel_, &midiOutput_}}) {
                auto line = area.removeFromTop(32);
                label->setBounds(line.removeFromLeft(110));
                box->setBounds(line.reduced(0, 3));
            }
        };
        for (auto *box : {&input_, &output_, &midiInput_, &midiOutput_, &rate_, &block_})
            box->onChange = [this] { changed(); };
        routing_.onChange = [this] {
            fillPorts();
            changed();
        };
        fillPorts();
        // Defaults first (IN1 / OUT1 on channels 1+2, the rest not connected), then the saved choice.
        for (std::size_t pair = 0; pair < devicePairs; ++pair) {
            inputRows_[pair].port.setSelectedId(pair == 0 ? 2 : 1, juce::dontSendNotification);
            outputRows_[pair].port.setSelectedId(pair == 0 ? 2 : 1, juce::dontSendNotification);
        }
        const auto saved = GlobalSetup().read().device;
        restore(saved);
        // Input & EQ: trims, applied at once and kept; Global EQ (each output pair) in the
        // editor's panel, which plays here at once.
        trimLabel_.setText("Input trim (dB, -12 to 12), apart from any preset's input level", juce::dontSendNotification);
        eqLabel_.setText("Global EQ on OUT1-OUT4 (this machine only)", juce::dontSendNotification);
        editor_.setGlobalEqSink([this](std::size_t pair, const OutputEq &eq) {
            if (pair >= devicePairs) return;
            liveEq_[pair] = eq;
            backend_.bridge().setGlobalEq(liveEq_);
        });
        editor_.setOutputSpectrum([this](std::size_t pair, std::vector<float> &left, std::vector<float> &right) {
            return backend_.bridge().readOutput(pair, left, right, 4096);
        });
        for (std::size_t pair = 0; pair < devicePairs; ++pair) {
            trimFields_[pair].setComponentID("inputTrim" + juce::String(static_cast<int>(pair) + 1));
            trimFields_[pair].onReturnKey = [this] { commitGlobal(); };
            trimFields_[pair].onFocusLost = [this] { commitGlobal(); };
            trimBody_.addAndMakeVisible(trimFields_[pair]);
        }
        globalEq_.setComponentID("openGlobalEq");
        globalEq_.onClick = [this] {
            editor_.globalSetup().setVisible(false);
            editor_.showGlobalEqPanel();
        };
        defaults_.setComponentID("globalDefaults");
        defaults_.setTooltip("Input trims and Global EQ back to their defaults (the devices stay as chosen)");
        defaults_.onClick = [this] {
            GlobalSetup setup;
            auto global = setup.read();
            const GlobalSettings fresh;
            global.inputTrimDb = fresh.inputTrimDb;
            global.outputEq = fresh.outputEq;
            if (!setup.write(global)) uiError_ = "Global Setup could not be saved";
            showGlobal(global);
            refresh();
        };
        for (auto *c : std::initializer_list<juce::Component *>{&trimLabel_, &eqLabel_, &globalEq_, &defaults_})
            trimBody_.addAndMakeVisible(c);
        trimBody_.layout = [this](juce::Rectangle<int> area) {
            trimLabel_.setBounds(area.removeFromTop(22));
            auto line = area.removeFromTop(30);
            for (auto &field : trimFields_) field.setBounds(line.removeFromLeft(80).reduced(4, 3));
            eqLabel_.setBounds(area.removeFromTop(22));
            line = area.removeFromTop(30);
            globalEq_.setBounds(line.removeFromLeft(150).reduced(0, 2));
            line.removeFromLeft(10);
            defaults_.setBounds(line.removeFromLeft(150).reduced(0, 2));
        };
        showGlobal(GlobalSetup().read());
        auto &setup = editor_.globalSetup();
        setup.addSection("Audio", audioBody_, [] { return 28 + 34 + 32 + 32 + 56 + 22; });
        setup.addSection("Channels", channelsBody_, [] { return 36 + static_cast<int>(devicePairs) * 2 * 30; });
        setup.addSection("MIDI", midiBody_, [] { return 64; });
        setup.addSection("Input & EQ", trimBody_, [] { return 22 + 30 + 22 + 30; });
        setSize(editor_.getWidth(), editor_.getHeight()); // Global Setup > Display's window size.
        start(saved);
        refresh();
        startTimer(100);
    }
    ~MainContent() override {
        stopTimer();
        for (auto &field : trimFields_) field.onFocusLost = nullptr; // Not committed while members go.
        session_.disable();
    }
    void paint(juce::Graphics &graphics) override { graphics.fillAll(juce::Colour(0xff161b22)); }
    // The editor asked for another size (Global Setup > Display): the window follows it.
    void childBoundsChanged(juce::Component *child) override {
        if (child == &editor_ && editor_.getBounds() != getLocalBounds()) setSize(editor_.getWidth(), editor_.getHeight());
    }
    void resized() override { editor_.setBounds(getLocalBounds()); }

  private:
    // Launch: the saved devices open again when they are all there; the first run, or a device
    // gone, opens Global Setup instead (silent until the user chooses). BESSEL_STANDALONE_NO_AUDIO
    // keeps automated launches from opening a sound card.
    void start(const std::optional<DeviceSettings> &saved) {
        const auto lists = fillDevices();
        const auto startup = deviceStartup(saved, lists[0], lists[1], lists[2], lists[3]);
        const bool noAudio = juce::SystemStats::getEnvironmentVariable("BESSEL_STANDALONE_NO_AUDIO", {}).isNotEmpty();
        if (startup.start && !noAudio) {
            audioOn_.setToggleState(true, juce::dontSendNotification);
            if (applyNow(false)) return;
            editor_.globalSetup().setNotice(uiError_);
        } else {
            audioOn_.setToggleState(false, juce::dontSendNotification);
            awaitingChoice_ = startup.ask && !noAudio; // Automated: no choice turns the card on by itself.
            editor_.globalSetup().setNotice(noAudio && startup.start ? juce::String("Audio not started (BESSEL_STANDALONE_NO_AUDIO)")
                                                                     : startup.notice);
            if (!startup.ask) return;
        }
        showSetupWhenFree_ = true; // Shown by the first timer tick.
    }
    // A control changed: applied now. The first choice after launch asked for one turns audio on.
    bool changed() {
        if (awaitingChoice_) {
            awaitingChoice_ = false;
            audioOn_.setToggleState(true, juce::dontSendNotification);
        }
        return applyNow();
    }
    // The page's choice, applied: the device closes (its callback stopped and joined), takes the
    // settings and opens again while Audio is on. Saved once it works (or configured while off),
    // so a choice the device refuses never comes back at the next launch; Audio on is unticked then.
    bool applyNow(bool save = true) {
        const auto settings = chosenSettings();
        session_.disable();
        heldIn_ = {};
        heldOut_ = {};
        uiError_.clear();
        if (!session_.configure(settings)) {
            uiError_ = "Check the audio settings";
            refresh();
            return false;
        }
        bool ok = true;
        if (audioOn_.getToggleState() && !session_.enable()) {
            uiError_ = session_.error();
            audioOn_.setToggleState(false, juce::dontSendNotification);
            awaitingChoice_ = true; // The next choice tries again.
            ok = false;
        }
        if (ok && save) {
            GlobalSetup setup;
            auto global = setup.read();
            global.device = settings;
            if (!setup.write(global)) uiError_ = "Global Setup could not be saved";
        }
        if (ok) editor_.globalSetup().setNotice({});
        refresh();
        return ok;
    }
    // Item 1 is none (System default, or no MIDI device); the others are devices by name.
    static std::string chosenName(const juce::ComboBox &box) {
        const auto text = box.getText();
        return box.getSelectedId() > 1 ? (text.endsWith(notFound) ? text.dropLastCharacters(notFound.length()) : text).toStdString()
                                       : std::string{};
    }
    DeviceSettings chosenSettings() const {
        DeviceSettings settings;
        settings.inputName = chosenName(input_);
        settings.outputName = chosenName(output_);
        settings.midiInputName = chosenName(midiInput_);
        settings.midiOutputName = chosenName(midiOutput_);
        settings.sampleRate = rate_.getSelectedId();
        settings.bufferFrames = static_cast<std::uint32_t>(block_.getSelectedId());
        settings.inputChannels = routing_.getSelectedId() == 3 ? 2 : 1;
        settings.outputChannels = routing_.getSelectedId() == 1 ? 1 : 2;
        // Item 1 is "Not connected", item k + 2 starts at device channel k.
        for (std::size_t pair = 0; pair < devicePairs; ++pair) {
            settings.inputStarts[pair] = inputRows_[pair].port.getSelectedId() - 2;
            settings.outputStarts[pair] = outputRows_[pair].port.getSelectedId() - 2;
        }
        return settings;
    }
    // A device list; the one chosen stays chosen, and one gone is shown as not found, never replaced.
    static void fillChoice(juce::ComboBox &box, const juce::String &none, const juce::StringArray &names, const juce::String &chosen) {
        box.clear(juce::dontSendNotification);
        box.addItem(none, 1);
        for (int i = 0; i < names.size(); ++i)
            if (names[i].isNotEmpty()) box.addItem(names[i], i + 2); // JUCE takes no empty item.
        const auto at = names.indexOf(chosen);
        if (at >= 0) box.setSelectedId(at + 2, juce::dontSendNotification);
        else if (chosen.isNotEmpty()) {
            box.addItem(chosen + notFound, names.size() + 2);
            box.setSelectedId(names.size() + 2, juce::dontSendNotification);
        } else box.setSelectedId(1, juce::dontSendNotification);
    }
    // This computer's audio inputs, outputs, MIDI inputs and outputs, listed (none opened).
    std::array<juce::StringArray, 4> fillDevices() {
        std::array<juce::StringArray, 4> lists{JuceDeviceBackend::deviceNames(true), JuceDeviceBackend::deviceNames(false),
                                               JuceDeviceBackend::midiNames(true), JuceDeviceBackend::midiNames(false)};
        const std::array<juce::ComboBox *, 4> boxes{&input_, &output_, &midiInput_, &midiOutput_};
        for (std::size_t i = 0; i < boxes.size(); ++i)
            fillChoice(*boxes[i], i < 2 ? systemDefault : noMidi, lists[i], juce::String(chosenName(*boxes[i])));
        return lists;
    }
    void refresh() {
        const auto &pal = currentPalette();
        const bool active = session_.state() == DeviceSessionState::active && backend_.isStreaming();
        status_.setText(active ? "Audio on" : "Audio off", juce::dontSendNotification);
        status_.setColour(juce::Label::textColourId, active ? pal.ok : pal.text);
        clock_.setColour(juce::Label::textColourId, pal.muted);
        juce::String shared;
        for (const auto &conflict : backend_.conflicts()) shared << "  " << conflict;
        const auto details =
            active ? "Actual: " + backend_.description() +
                         (backend_.midiInputName().isNotEmpty() ? " | MIDI in " + backend_.midiInputName() : juce::String{}) +
                         (backend_.midiOutputName().isNotEmpty() ? " | MIDI out " + backend_.midiOutputName() : juce::String{}) +
                         shared +
                         (backend_.midiOutputName().isNotEmpty() && backend_.midiOutputName() == backend_.midiInputName()
                              ? juce::String(" | MIDI in and out are one device: if it echoes, a Scene's PC "
                                             "comes back as a preset change")
                              : juce::String{})
            : uiError_.isNotEmpty() ? uiError_
            : awaitingChoice_       ? juce::String("Choose the audio devices (audio starts as soon as you do), or turn Audio on to use those shown.")
            : !audioOn_.getToggleState() ? juce::String("Audio is turned off.")
                                         : juce::String("Audio off.");
        detail_.setText(details, juce::dontSendNotification);
        const auto inputNames = backend_.channelNames(true), outputNames = backend_.channelNames(false);
        const auto inputPeaks = backend_.bridge().takeInputPeaks();
        const auto outputPeaks = backend_.bridge().takeOutputPeaks();
        for (std::size_t pair = 0; pair < devicePairs; ++pair)
            for (const bool input : {true, false}) {
                auto &row = (input ? inputRows_ : outputRows_)[pair];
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
    }
    void timerCallback() override {
        // The curves are drawn for the rate the outputs play at (48 kHz until a device runs).
        editor_.setOutputSampleRate(session_.state() == DeviceSessionState::active && backend_.bridge().preparedRate() > 0
                                        ? backend_.bridge().preparedRate() : 48000.0);
        // Global Setup changed elsewhere (an import, another BESSEL): shown and applied here,
        // so a later edit here does not put the old values back.
        const auto *focused = juce::Component::getCurrentlyFocusedComponent();
        if (!(focused && trimBody_.isParentOf(focused)) && GlobalSetup().file().getLastModificationTime() != globalSeen_) {
            const auto global = GlobalSetup().read();
            processor_.setTunerReference(global.tunerReference);
            showGlobal(global);
        }
        // The device went away (unplugged): silent, and Global Setup asks for the hardware again.
        if (session_.state() == DeviceSessionState::active && !backend_.isStreaming()) {
            session_.disable();
            audioOn_.setToggleState(false, juce::dontSendNotification);
            awaitingChoice_ = true;
            fillDevices();
            editor_.globalSetup().setNotice("The audio device stopped (unplugged?). Choose the hardware again; audio stays off.");
            showSetupWhenFree_ = true;
        }
        // Not over a file chooser or the preset form: once they close.
        if (showSetupWhenFree_ && !editor_.dialogOpen()) {
            showSetupWhenFree_ = false;
            editor_.showGlobalPanel();
        }
        // Waiting for hardware with Global Setup open: the lists are read again every 2 s, so a
        // device plugged back in appears.
        if (awaitingChoice_ && editor_.globalSetup().isVisible() && ++relist_ >= 20) {
            relist_ = 0;
            fillDevices();
        }
        refresh();
    }
    // Not part of a preset: device channels of each logical pair.
    struct PortRow {
        juce::Label name, level;
        juce::ComboBox port;
    };
    // Global Setup's trims and Global EQ: shown, and handed to the audio callback.
    void showGlobal(const GlobalSettings &global) {
        globalShown_ = global;
        globalSeen_ = GlobalSetup().file().getLastModificationTime();
        for (std::size_t pair = 0; pair < devicePairs; ++pair)
            trimFields_[pair].setText(juce::String(global.inputTrimDb[pair], 1), juce::dontSendNotification);
        backend_.bridge().setInputTrims(global.inputTrimDb);
        // The file's Global EQ, except a pair being dragged in the editor: its newer values,
        // not yet written, keep playing.
        const auto editing = editor_.globalEqEditing();
        for (std::size_t pair = 0; pair < devicePairs; ++pair)
            if (!editing || *editing != pair) liveEq_[pair] = global.outputEq[pair];
        backend_.bridge().setGlobalEq(liveEq_);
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
        if (!ok) uiError_ = "Trims are -12 to 12 dB";
        GlobalSetup setup;
        auto stored = setup.read(); // The file as it is now (Global EQ may have changed it).
        if (next.inputTrimDb == stored.inputTrimDb) { showGlobal(stored); refresh(); return; } // Nothing changed.
        stored.inputTrimDb = next.inputTrimDb;
        if (!setup.write(stored)) uiError_ = "Global Setup could not be saved";
        else if (ok) uiError_.clear();
        showGlobal(stored);
        refresh();
    }
    // The choice saved last, shown again (the device lists are read right after).
    void restore(const std::optional<DeviceSettings> &saved) {
        if (!saved) return;
        const auto show = [](juce::ComboBox &box, const char *none, const std::string &name) {
            fillChoice(box, none, name.empty() ? juce::StringArray{} : juce::StringArray{juce::String(name)}, juce::String(name));
        };
        show(input_, systemDefault, saved->inputName);
        show(output_, systemDefault, saved->outputName);
        show(midiInput_, noMidi, saved->midiInputName);
        show(midiOutput_, noMidi, saved->midiOutputName);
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
    GlobalPanel::Body audioBody_, channelsBody_, midiBody_, trimBody_;
    juce::Label status_, detail_, inputLabel_, outputLabel_, rateLabel_, blockLabel_, routingLabel_, clock_;
    juce::ToggleButton audioOn_{"Audio on"}, muteOutput_{"Mute output"};
    juce::TextButton clearPeaks_{"Clear peaks"};
    juce::ComboBox input_, output_, rate_, block_, routing_;
    std::array<float, devicePairs> heldIn_{}, heldOut_{}; // Highest readings since Clear peaks.
    juce::Label mappingLabel_;
    std::array<PortRow, devicePairs> inputRows_, outputRows_;
    juce::Label midiInLabel_, midiOutLabel_;
    juce::ComboBox midiInput_, midiOutput_;
    juce::Label trimLabel_, eqLabel_;
    std::array<juce::TextEditor, devicePairs> trimFields_;
    juce::TextButton globalEq_{"Global EQ..."}, defaults_{"Restore defaults"};
    GlobalSettings globalShown_;
    std::array<OutputEq, devicePairs> liveEq_{}; // What the bridge plays: the file, plus a drag not yet written.
    juce::Time globalSeen_; // The Global Setup file's time when last shown.
    bool awaitingChoice_{}; // Launched without its devices: the first choice turns audio on.
    bool showSetupWhenFree_{}; // Global Setup to show once no dialog is open.
    int relist_{};
    juce::String uiError_;
    // After the sections they show (Global Setup holds them), so destroyed before them.
    BesselEditor editor_;
    JuceDeviceBackend backend_;
    DeviceSession session_;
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

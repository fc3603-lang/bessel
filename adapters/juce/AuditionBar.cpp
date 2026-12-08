#include "AuditionBar.hpp"
#include "Appearance.hpp"

#include <cmath>
#include <cstdio>

namespace bessel::desktop {
namespace {
juce::String db(float value) { return value <= -199 ? juce::String("-inf") : juce::String(value, 1); }
} // namespace

AuditionBar::AuditionBar(BesselProcessor &processor) : processor_(processor) {
    setComponentID("audition");
    const std::pair<juce::Component *, const char *> parts[] = {
        {&load_, "auditionLoad"}, {&play_, "auditionPlay"}, {&captureA_, "auditionCaptureA"},
        {&captureB_, "auditionCaptureB"}, {&toggle_, "auditionToggle"}, {&match_, "auditionMatch"},
        {&reset_, "auditionReset"}, {&adopt_, "auditionAdopt"}, {&close_, "auditionClose"},
        {&loop_, "auditionLoop"}, {&info_, "auditionInfo"}, {&level_, "auditionLevel"}, {&note_, "auditionNote"}};
    for (const auto &[part, id] : parts) {
        part->setComponentID(id);
        addAndMakeVisible(part);
    }
    for (auto *label : {&info_, &level_, &note_}) {
        label->setFont(juce::FontOptions(11.f));
        label->setMinimumHorizontalScale(.75f);
    }
    load_.setTooltip("A dry DI you recorded or may use (WAV / AIFF, mono or stereo, up to 5 minutes)");
    toggle_.setTooltip("Hear the other captured rig");
    match_.setTooltip("Trim B to A's loudness at the end of the chain (not saved)");
    adopt_.setTooltip("Keep this sound: the trim goes into OUT 1's level");
    reset_.setTooltip("Stop, drop A / B and the trim, and put back the rig from before the first switch");
    load_.onClick = [this] {
        chooser_ = std::make_unique<juce::FileChooser>("Choose a DI recording", juce::File(), "*.wav;*.aif;*.aiff");
        chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe = juce::Component::SafePointer<AuditionBar>(this)](const juce::FileChooser &chooser) {
                                  if (safe && chooser.getResult() != juce::File()) safe->loadFile(chooser.getResult());
                              });
    };
    play_.onClick = [this] { press(Action::play); };
    captureA_.onClick = [this] { press(Action::captureA); };
    captureB_.onClick = [this] { press(Action::captureB); };
    toggle_.onClick = [this] { press(Action::toggle); };
    match_.onClick = [this] { press(Action::match); };
    reset_.onClick = [this] { press(Action::reset); };
    adopt_.onClick = [this] { press(Action::adopt); };
    close_.onClick = [this] { close(); };
    loop_.setRange(0, 1, 0.001);
    loop_.setMinAndMaxValues(0, 1, juce::dontSendNotification);
    loop_.onValueChange = [this] {
        if (!updating_) processor_.auditionLoop(loop_.getMinValue(), loop_.getMaxValue());
    };
    setVisible(false);
}
AuditionBar::~AuditionBar() { stopTimer(); }
void AuditionBar::open() {
    setVisible(true);
    toFront(false);
    refresh();
    startTimerHz(10);
}
void AuditionBar::close() {
    stopTimer();
    processor_.auditionReset();
    setVisible(false);
}
void AuditionBar::loadFile(const juce::File &file) {
    std::string refusal;
    if (!processor_.auditionLoad(file.getFullPathName().toStdString(), &refusal)) say(refusal);
    refresh();
}
void AuditionBar::say(const std::string &refusal) { note_.setText(juce::String(refusal), juce::dontSendNotification); }
void AuditionBar::press(Action action) {
    std::string refusal;
    bool ok = true;
    const auto reading = processor_.readAudition();
    switch (action) {
    case Action::play: ok = processor_.auditionPlay(!reading.playing, &refusal); break;
    case Action::captureA: ok = processor_.auditionCapture(0, &refusal); break;
    case Action::captureB: ok = processor_.auditionCapture(1, &refusal); break;
    case Action::toggle: ok = processor_.auditionSwitch(reading.slot == 0 ? 1 : 0, &refusal); break;
    case Action::match: ok = processor_.auditionMatch(!reading.matching, &refusal); break;
    case Action::reset: processor_.auditionReset(); break;
    case Action::adopt: ok = processor_.auditionAdopt(&refusal); break;
    }
    refresh();
    if (!ok) say(refusal);
}
void AuditionBar::refresh() {
    const auto r = processor_.readAudition();
    using Clip = AuditionReading::Clip;
    juce::String info;
    if (r.clip == Clip::none) info = "No DI loaded";
    else if (r.clip == Clip::loading) info = "Loading " + juce::String(r.name) + "...";
    else if (r.clip == Clip::failed) info = juce::String(r.name) + ": " + juce::String(r.error);
    else {
        char hash[24];
        std::snprintf(hash, sizeof hash, "%08llx", static_cast<unsigned long long>(r.hash >> 32));
        info = juce::String(r.name) + "  " + juce::String(r.seconds, 1) + " s, " + juce::String(r.sourceRate / 1000, 1) +
               " kHz " + (r.channels == 2 ? "stereo" : "mono") + ", #" + juce::String(hash) + ", calibration unknown";
    }
    info_.setText(info, juce::dontSendNotification);
    // The loop slider follows the clip it is for (whole clip at first).
    if (r.clip == Clip::ready && r.hash != shownHash_ && r.seconds > 0) {
        const juce::ScopedValueSetter<bool> quiet(updating_, true);
        shownHash_ = r.hash;
        loop_.setRange(0, r.seconds, 0.001);
        loop_.setMinAndMaxValues(0, r.seconds, juce::dontSendNotification);
        processor_.auditionLoop(0, r.seconds);
    }
    loop_.setEnabled(r.clip == Clip::ready);
    play_.setButtonText(r.playing ? "Stop" : "Play");
    play_.setEnabled(r.clip == Clip::ready);
    play_.setToggleState(r.playing, juce::dontSendNotification);
    captureA_.setToggleState(r.slot == 0, juce::dontSendNotification);
    captureB_.setToggleState(r.slot == 1, juce::dontSendNotification);
    toggle_.setButtonText(r.slot == 0 ? "Hear B" : r.slot == 1 ? "Hear A" : "A/B");
    toggle_.setEnabled(r.captured[0] && r.captured[1]);
    match_.setToggleState(r.matching, juce::dontSendNotification);
    adopt_.setEnabled(r.candidate || r.trimDb != 0);
    juce::String level = juce::String("Now ") + (r.slot == 0 ? "A" : r.slot == 1 ? "B" : "-") + ": " +
                         (r.levelCurrent && r.level.valid() ? db(r.level.averageDb) + " dB (K, " + juce::String(r.level.passes) + " passes)"
                                                            : juce::String("measuring...")) +
                         "  short " + db(r.level.shortDb);
    for (std::size_t s = 0; s < 2; ++s)
        level += juce::String(s ? "  B " : "  A ") + (r.slotLevel[s] ? db(r.slotLevel[s]->averageDb) : juce::String("-"));
    level += "  trim " + juce::String(r.trimDb, 1) + " dB";
    if (r.candidate) level += "  (saves keep the rig from before)";
    level_.setText(level, juce::dontSendNotification);
    note_.setText(juce::String(r.note), juce::dontSendNotification);
}
void AuditionBar::paint(juce::Graphics &g) {
    const auto &p = currentPalette();
    g.setColour(p.panel);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 6);
    g.setColour(p.line);
    g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(.5f), 6, 1);
}
void AuditionBar::resized() {
    const auto &p = currentPalette();
    for (auto *label : {&info_, &level_}) label->setColour(juce::Label::textColourId, p.text);
    note_.setColour(juce::Label::textColourId, p.muted);
    auto area = getLocalBounds().reduced(6, 3);
    auto top = area.removeFromTop(area.getHeight() / 2).reduced(0, 1);
    const int unit = juce::jmax(1, top.getWidth() / 100); // About 9-10 px a unit at full size.
    const auto take = [&](juce::Component &c, int units) {
        c.setBounds(top.removeFromLeft(units * unit));
        top.removeFromLeft(unit / 2);
    };
    close_.setBounds(top.removeFromRight(2 * unit + 4));
    take(load_, 8);
    take(play_, 5);
    take(loop_, 20);
    take(captureA_, 8);
    take(captureB_, 8);
    take(toggle_, 6);
    take(match_, 7);
    take(adopt_, 6);
    take(reset_, 6);
    info_.setBounds(top);
    level_.setBounds(area.removeFromLeft(area.getWidth() * 3 / 5));
    note_.setBounds(area);
}
} // namespace bessel::desktop

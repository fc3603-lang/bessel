#include "GlobalPanel.hpp"

namespace bessel::desktop {
GlobalPanel::GlobalPanel(BesselProcessor &processor, std::function<void(const GlobalSettings &)> applyDisplay)
    : processor_(processor), applyDisplay_(std::move(applyDisplay)) {
    setComponentID("globalPanel");
    setAlwaysOnTop(true);
    devices_.setText(processor.isStandalone()
                         ? "Audio devices, input trims and the monitor EQ are on the Standalone's device page."
                         : "Audio devices, sample rate and buffer are managed by your host. Input trims and the "
                           "monitor EQ work in the Standalone only, so a project sounds the same on every computer.",
                     juce::dontSendNotification);
    devices_.setJustificationType(juce::Justification::topLeft);
    maintenance_.setText("Backup and import of the library and Global Setup: Live window.", juce::dontSendNotification);
    tunerTitle_.setText("Tuner", juce::dontSendNotification);
    displayTitle_.setText("Display", juce::dontSendNotification);
    for (auto *l : {&tunerTitle_, &displayTitle_}) l->setFont(juce::FontOptions(14.0f, juce::Font::bold));
    for (int hz = static_cast<int>(BesselProcessor::tunerReferenceMin); hz <= static_cast<int>(BesselProcessor::tunerReferenceMax); ++hz)
        reference_.addItem("A4 = " + juce::String(hz) + " Hz", hz);
    reference_.setComponentID("globalReference");
    reference_.onChange = [this] {
        const auto hz = reference_.getSelectedId();
        processor_.setTunerReference(hz);
        store([&](GlobalSettings &g) { g.tunerReference = hz; });
    };
    mutes_.setComponentID("globalMutes");
    mutes_.onClick = [this] {
        processor_.setTunerMutes(mutes_.getToggleState());
        store([&](GlobalSettings &g) { g.tunerMutes = mutes_.getToggleState(); });
    };
    for (int s : {100, 125, 150}) scale_.addItem("Window size " + juce::String(s) + "%", s);
    scale_.setComponentID("globalScale");
    scale_.onChange = [this] { store([&](GlobalSettings &g) { g.displayScale = scale_.getSelectedId(); }); };
    smallTuner_.setComponentID("globalSmallTuner");
    smallTuner_.onClick = [this] { store([&](GlobalSettings &g) { g.smallTuner = smallTuner_.getToggleState(); }); };
    defaults_.setComponentID("globalPanelDefaults");
    defaults_.setTooltip("The tuner and display settings back to their defaults (the Standalone's device page has its own)");
    defaults_.onClick = [this] {
        const GlobalSettings fresh;
        processor_.setTunerReference(fresh.tunerReference);
        processor_.setTunerMutes(fresh.tunerMutes);
        store([&](GlobalSettings &g) {
            g.tunerReference = fresh.tunerReference;
            g.tunerMutes = fresh.tunerMutes;
            g.displayScale = fresh.displayScale;
            g.smallTuner = fresh.smallTuner;
        });
    };
    close_.setComponentID("globalPanelClose");
    close_.onClick = [this] { setVisible(false); };
    for (auto *c : std::initializer_list<juce::Component *>{&devices_, &maintenance_, &tunerTitle_, &displayTitle_,
                                                            &reference_, &mutes_, &scale_, &smallTuner_, &defaults_, &close_})
        addAndMakeVisible(c);
}
void GlobalPanel::store(const std::function<void(GlobalSettings &)> &change) {
    GlobalSetup setup;
    auto global = setup.read();
    change(global);
    setup.write(global);
    applyDisplay_(global);
    sync();
}
void GlobalPanel::sync() {
    const auto global = GlobalSetup().read();
    reference_.setSelectedId(static_cast<int>(std::lround(processor_.tunerReference())), juce::dontSendNotification);
    mutes_.setToggleState(processor_.tunerMutes(), juce::dontSendNotification);
    scale_.setSelectedId(global.displayScale, juce::dontSendNotification);
    smallTuner_.setToggleState(global.smallTuner, juce::dontSendNotification);
}
juce::Rectangle<int> GlobalPanel::panel() const {
    return getLocalBounds().withSizeKeepingCentre(juce::jmin(getWidth() - 20, 620), juce::jmin(getHeight() - 20, 400));
}
void GlobalPanel::paint(juce::Graphics &g) {
    g.fillAll(juce::Colours::black.withAlpha(.45f));
    const auto area = panel().toFloat();
    g.setColour(juce::Colour(0xfffaf8f3));
    g.fillRoundedRectangle(area, 8);
    g.setColour(juce::Colour(0xff2b2b2b));
    g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
    g.drawText("Global Setup", area.reduced(20, 14).removeFromTop(26), juce::Justification::centredLeft);
}
void GlobalPanel::resized() {
    auto area = panel().reduced(20, 14);
    area.removeFromTop(34);
    auto bottom = area.removeFromBottom(32);
    close_.setBounds(bottom.removeFromRight(100));
    defaults_.setBounds(bottom.removeFromLeft(160));
    devices_.setBounds(area.removeFromTop(48));
    tunerTitle_.setBounds(area.removeFromTop(24));
    reference_.setBounds(area.removeFromTop(30).removeFromLeft(200).reduced(0, 3));
    mutes_.setBounds(area.removeFromTop(28));
    area.removeFromTop(8);
    displayTitle_.setBounds(area.removeFromTop(24));
    scale_.setBounds(area.removeFromTop(30).removeFromLeft(200).reduced(0, 3));
    smallTuner_.setBounds(area.removeFromTop(28));
    area.removeFromTop(8);
    maintenance_.setBounds(area.removeFromTop(24));
}
} // namespace bessel::desktop

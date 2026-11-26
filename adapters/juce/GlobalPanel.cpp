#include "GlobalPanel.hpp"
#include "Appearance.hpp"

namespace bessel::desktop {
namespace {
const std::array<juce::uint32, 8> accentChoices{0xff5fb3a5, 0xff4f9de0, 0xff8e7ce0, 0xffd46fa8,
                                                0xffe06a5a, 0xffe3a04a, 0xffc8b43c, 0xff7dbf5a};
const char *const accentNames[] = {"Teal", "Blue", "Violet", "Pink", "Red", "Amber", "Gold", "Green"};
struct Tint { const char *name; int hue, strength; };
const Tint tints[] = {{"Neutral", 210, 0}, {"Warm", 30, 45}, {"Cool", 215, 50}, {"Green", 150, 40}, {"Violet", 265, 40}};
} // namespace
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
    appearance_.addItem("Appearance: Night", 1);
    appearance_.addItem("Appearance: Day", 2);
    appearance_.addItem("Appearance: Follow system", 3);
    appearance_.addItem("Appearance: Custom", 4);
    appearance_.setComponentID("globalAppearance");
    appearance_.onChange = [this] {
        const auto id = appearance_.getSelectedId();
        storeAppearance([id](GlobalSettings &g) {
            g.appearance = id == 2 ? Appearance::day : id == 3 ? Appearance::system : id == 4 ? Appearance::custom : Appearance::night;
        });
    };
    base_.addItem("Dark base", 1);
    base_.addItem("Light base", 2);
    base_.setComponentID("globalCustomBase");
    base_.onChange = [this] { storeAppearance([l = base_.getSelectedId() == 2](GlobalSettings &g) { g.customLight = l; }); };
    for (std::size_t i = 0; i < accents_.size(); ++i) {
        auto &b = accents_[i];
        b.setComponentID("globalAccent" + juce::String(static_cast<int>(i)));
        b.setTooltip(juce::String(accentNames[i]) + " accent");
        b.setColour(juce::TextButton::buttonColourId, juce::Colour(accentChoices[i]));
        b.onClick = [this, i] { storeAppearance([i](GlobalSettings &g) { g.customAccent = accentChoices[i]; }); };
    }
    moreAccent_.setComponentID("globalAccentMore");
    moreAccent_.setTooltip("Any accent colour");
    moreAccent_.onClick = [this] {
        // The picker may outlive this panel (it closes asynchronously), so it holds the panel
        // weakly. Moving the colour previews it; closing the picker saves the last one.
        struct Selector final : juce::ColourSelector, juce::ChangeListener {
            Selector(GlobalPanel &p)
                : juce::ColourSelector(showColourspace | showColourAtTop), panel(&p) { addChangeListener(this); }
            ~Selector() override {
                removeChangeListener(this);
                if (moved && panel != nullptr)
                    panel->storeAppearance([c = chosen](GlobalSettings &g) { g.customAccent = c; });
            }
            void changeListenerCallback(juce::ChangeBroadcaster *) override {
                chosen = getCurrentColour().withAlpha(1.0f).getARGB();
                moved = true;
                if (panel != nullptr)
                    panel->storeAppearance([c = chosen](GlobalSettings &g) { g.customAccent = c; }, false);
            }
            juce::Component::SafePointer<GlobalPanel> panel;
            juce::uint32 chosen{};
            bool moved{};
        };
        auto owned = std::make_unique<Selector>(*this);
        owned->setSize(260, 260);
        owned->setCurrentColour(juce::Colour(GlobalSetup().read().customAccent), juce::dontSendNotification);
        // On this panel, inside the editor: a host need not serve a window of the plug-in's own.
        picker_ = &juce::CallOutBox::launchAsynchronously(std::move(owned), moreAccent_.getBounds(), this);
    };
    for (const auto &t : tints) tint_.addItem(juce::String("Tint: ") + t.name, static_cast<int>(&t - tints) + 1);
    tint_.setComponentID("globalCustomTint");
    tint_.onChange = [this] {
        const auto index = tint_.getSelectedId() - 1;
        if (index < 0) return;
        const auto t = tints[index];
        storeAppearance([t](GlobalSettings &g) { g.customTintHue = t.hue; g.customTint = t.strength; });
    };
    tintStrength_.setComponentID("globalCustomTintStrength");
    tintStrength_.setSliderStyle(juce::Slider::LinearHorizontal);
    tintStrength_.setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, 22);
    tintStrength_.setRange(0, 100, 1);
    tintStrength_.setTooltip("How strongly the background takes the tint");
    // Dragging previews; letting go saves (one write, not one per step).
    tintStrength_.onValueChange = [this] {
        const auto v = static_cast<int>(tintStrength_.getValue());
        storeAppearance([v](GlobalSettings &g) { g.customTint = v; }, !tintStrength_.isMouseButtonDown());
    };
    tintStrength_.onDragEnd = [this] {
        const auto v = static_cast<int>(tintStrength_.getValue());
        storeAppearance([v](GlobalSettings &g) { g.customTint = v; });
    };
    customNote_.setText("The accent is made lighter or darker where needed so it stays readable.", juce::dontSendNotification);
    customNote_.setFont(juce::FontOptions(12.0f));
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
            g.appearance = fresh.appearance;
            g.customLight = fresh.customLight;
            g.customAccent = fresh.customAccent;
            g.customTintHue = fresh.customTintHue;
            g.customTint = fresh.customTint;
        });
    };
    close_.setComponentID("globalPanelClose");
    close_.onClick = [this] { setVisible(false); };
    for (auto *c : std::initializer_list<juce::Component *>{&devices_, &maintenance_, &tunerTitle_, &displayTitle_,
                                                            &reference_, &mutes_, &scale_, &smallTuner_, &defaults_, &close_,
                                                            &appearance_})
        addAndMakeVisible(c);
    for (auto *c : std::initializer_list<juce::Component *>{&base_, &tint_, &tintStrength_, &moreAccent_, &customNote_})
        addChildComponent(c);
    for (auto &b : accents_) addChildComponent(b);
}
void GlobalPanel::store(const std::function<void(GlobalSettings &)> &change) {
    GlobalSetup setup;
    auto global = setup.read();
    change(global);
    setup.write(global);
    applyDisplay_(global);
    sync();
}
GlobalPanel::~GlobalPanel() {
    if (picker_ != nullptr) picker_->dismiss();
}
void GlobalPanel::visibilityChanged() {
    if (!isVisible() && picker_ != nullptr) picker_->dismiss();
}
void GlobalPanel::storeAppearance(const std::function<void(GlobalSettings &)> &change, bool write) {
    GlobalSetup setup;
    auto global = setup.read();
    change(global);
    if (write) setup.write(global);
    applyDisplay_(global);
    sync(global);
}
void GlobalPanel::sync() { sync(GlobalSetup().read()); }
void GlobalPanel::sync(const GlobalSettings &global) {
    reference_.setSelectedId(static_cast<int>(std::lround(processor_.tunerReference())), juce::dontSendNotification);
    mutes_.setToggleState(processor_.tunerMutes(), juce::dontSendNotification);
    scale_.setSelectedId(global.displayScale, juce::dontSendNotification);
    smallTuner_.setToggleState(global.smallTuner, juce::dontSendNotification);
    appearance_.setSelectedId(global.appearance == Appearance::day      ? 2
                              : global.appearance == Appearance::system ? 3
                              : global.appearance == Appearance::custom ? 4
                                                                        : 1,
                              juce::dontSendNotification);
    const bool custom = global.appearance == Appearance::custom;
    base_.setSelectedId(global.customLight ? 2 : 1, juce::dontSendNotification);
    int tint = 0;
    for (const auto &t : tints)
        if (t.hue == global.customTintHue && (t.strength == 0) == (global.customTint == 0))
            tint = static_cast<int>(&t - tints) + 1;
    tint_.setSelectedId(tint, juce::dontSendNotification);
    if (tint == 0) tint_.setText("Tint: own hue", juce::dontSendNotification);
    tintStrength_.setValue(global.customTint, juce::dontSendNotification);
    for (std::size_t i = 0; i < accents_.size(); ++i) {
        accents_[i].setButtonText(accentChoices[i] == global.customAccent ? juce::String::fromUTF8("\u2713") : juce::String());
        accents_[i].setColour(juce::TextButton::textColourOffId, juce::Colour(accentChoices[i]).contrasting(1.0f));
    }
    for (auto *c : std::initializer_list<juce::Component *>{&base_, &tint_, &tintStrength_, &moreAccent_, &customNote_})
        c->setVisible(custom);
    for (auto &b : accents_) b.setVisible(custom);
    resized(); // The Custom rows take room only when shown.
    repaint();
}
juce::Rectangle<int> GlobalPanel::panel() const {
    return getLocalBounds().withSizeKeepingCentre(juce::jmin(getWidth() - 20, 620), juce::jmin(getHeight() - 20, 500));
}
void GlobalPanel::paint(juce::Graphics &g) {
    const auto &p = currentPalette();
    g.fillAll(juce::Colours::black.withAlpha(.45f));
    const auto area = panel().toFloat();
    g.setColour(p.panel);
    g.fillRoundedRectangle(area, 8);
    g.setColour(p.line);
    g.drawRoundedRectangle(area, 8, 1);
    g.setColour(p.text);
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
    auto row = area.removeFromTop(30);
    scale_.setBounds(row.removeFromLeft(200).reduced(0, 3));
    row.removeFromLeft(12);
    appearance_.setBounds(row.removeFromLeft(240).reduced(0, 3));
    smallTuner_.setBounds(area.removeFromTop(28));
    // Custom: base and tint, the accents, the tint's strength.
    if (base_.isVisible()) {
    row = area.removeFromTop(30);
    base_.setBounds(row.removeFromLeft(140).reduced(0, 3));
    row.removeFromLeft(12);
    tint_.setBounds(row.removeFromLeft(160).reduced(0, 3));
    row.removeFromLeft(12);
    tintStrength_.setBounds(row.reduced(0, 3));
    row = area.removeFromTop(32);
    for (auto &b : accents_) {
        b.setBounds(row.removeFromLeft(26).reduced(0, 3));
        row.removeFromLeft(6);
    }
    moreAccent_.setBounds(row.removeFromLeft(80).reduced(0, 3));
    customNote_.setBounds(area.removeFromTop(22));
    }
    area.removeFromTop(6);
    maintenance_.setBounds(area.removeFromTop(24));
}
} // namespace bessel::desktop

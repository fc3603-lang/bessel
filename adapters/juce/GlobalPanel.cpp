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
                         ? "Audio devices, input trims and the monitor EQ are in the sections above."
                         : "Audio devices, sample rate and buffer are managed by your host. Input trims and the "
                           "monitor EQ work in the Standalone only, so a project sounds the same on every computer.",
                     juce::dontSendNotification);
    devices_.setJustificationType(juce::Justification::topLeft);
    maintenance_.setText("Backup and import of the library and Global Setup: Live window.", juce::dontSendNotification);
    for (int hz = static_cast<int>(BesselProcessor::tunerReferenceMin); hz <= static_cast<int>(BesselProcessor::tunerReferenceMax); ++hz)
        reference_.addItem("A4 = " + juce::String(hz) + " Hz", hz);
    reference_.setComponentID("globalReference");
    reference_.onChange = [this] {
        const auto hz = reference_.getSelectedId();
        processor_.setTunerReference(hz);
        store([&](GlobalSettings &g) { g.tunerReference = hz; });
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
        picker_ = &juce::CallOutBox::launchAsynchronously(std::move(owned), getLocalArea(&moreAccent_, moreAccent_.getLocalBounds()), this);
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
    defaults_.setComponentID("globalPanelDefaults");
    defaults_.setTooltip("The tuner and display settings back to their defaults (the Standalone's Input & EQ section has its own)");
    defaults_.onClick = [this] {
        const GlobalSettings fresh;
        processor_.setTunerReference(fresh.tunerReference);
        store([&](GlobalSettings &g) {
            g.tunerReference = fresh.tunerReference;
            g.displayScale = fresh.displayScale;
            g.appearance = fresh.appearance;
            g.customLight = fresh.customLight;
            g.customAccent = fresh.customAccent;
            g.customTintHue = fresh.customTintHue;
            g.customTint = fresh.customTint;
        });
    };
    close_.setComponentID("globalPanelClose");
    close_.setTooltip("Close Global Setup (or click beside it)");
    close_.onClick = [this] { setVisible(false); };
    addAndMakeVisible(close_);
    notice_.setComponentID("globalNotice");
    addChildComponent(notice_);
    viewport_.setViewedComponent(&content_, false);
    viewport_.setScrollBarsShown(true, false);
    addAndMakeVisible(viewport_);
    // The panel's own sections.
    tunerBody_.addAndMakeVisible(reference_);
    tunerBody_.layout = [this](juce::Rectangle<int> a) { reference_.setBounds(a.removeFromTop(30).removeFromLeft(220).reduced(0, 3)); };
    for (auto *c : std::initializer_list<juce::Component *>{&scale_, &appearance_}) displayBody_.addAndMakeVisible(c);
    for (auto *c : std::initializer_list<juce::Component *>{&base_, &tint_, &tintStrength_, &moreAccent_, &customNote_})
        displayBody_.addChildComponent(c);
    for (auto &b : accents_) displayBody_.addChildComponent(b);
    displayBody_.layout = [this](juce::Rectangle<int> area) {
        auto row = area.removeFromTop(30);
        scale_.setBounds(row.removeFromLeft(200).reduced(0, 3));
        row.removeFromLeft(12);
        appearance_.setBounds(row.removeFromLeft(240).reduced(0, 3));
        if (!base_.isVisible()) return; // Custom: base and tint, the accents, the tint's strength.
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
    };
    for (auto *c : std::initializer_list<juce::Component *>{&devices_, &maintenance_, &defaults_}) generalBody_.addAndMakeVisible(c);
    generalBody_.layout = [this](juce::Rectangle<int> area) {
        devices_.setBounds(area.removeFromTop(48));
        maintenance_.setBounds(area.removeFromTop(24));
        area.removeFromTop(6);
        defaults_.setBounds(area.removeFromTop(30).removeFromLeft(170).reduced(0, 2));
    };
    addSection("Tuner", tunerBody_, [] { return 32; });
    addSection("Display", displayBody_, [this] { return base_.isVisible() ? 30 + 30 + 32 + 22 : 30; });
    addSection("General", generalBody_, [] { return 110; });
    ownFirst_ = 0;
}
void GlobalPanel::addSection(const juce::String &title, juce::Component &body, std::function<int()> height) {
    Section s{title, &body, std::move(height), std::make_unique<juce::TextButton>(title), std::make_unique<juce::Label>(), 0};
    s.tab->setComponentID("globalTab" + title.removeCharacters(" &/"));
    s.heading->setText(title, juce::dontSendNotification);
    s.heading->setFont(juce::FontOptions(14.0f, juce::Font::bold));
    addAndMakeVisible(*s.tab);
    content_.addAndMakeVisible(*s.heading);
    content_.addAndMakeVisible(body);
    // Added from outside: before the panel's own sections, in the order added.
    sections_.insert(sections_.begin() + static_cast<std::ptrdiff_t>(ownFirst_), std::move(s));
    ++ownFirst_;
    for (std::size_t i = 0; i < sections_.size(); ++i)
        sections_[i].tab->onClick = [this, i] { showSection(static_cast<int>(i)); };
    resized();
}
void GlobalPanel::showSection(int index) {
    if (index < 0 || index >= sectionCount()) return;
    viewport_.setViewPosition(0, sections_[static_cast<std::size_t>(index)].top);
}
void GlobalPanel::setNotice(const juce::String &text) {
    notice_.setText(text, juce::dontSendNotification);
    notice_.setColour(juce::Label::textColourId, currentPalette().danger);
    notice_.setVisible(text.isNotEmpty());
    resized();
}
void GlobalPanel::mouseDown(const juce::MouseEvent &e) {
    if (!panel().contains(e.getPosition())) setVisible(false);
}
void GlobalPanel::Content::paint(juce::Graphics &g) {
    g.setColour(currentPalette().line);
    for (const int y : dividers) g.fillRect(0, y, getWidth(), 1);
}
void GlobalPanel::layoutSections() {
    const int width = juce::jmax(100, viewport_.getMaximumVisibleWidth() - 4);
    int y = 0;
    content_.dividers.clear();
    for (auto &s : sections_) {
        s.top = y;
        s.heading->setBounds(0, y, width, 24);
        content_.dividers.push_back(y + 26);
        y += 32;
        const int h = s.height ? s.height() : 0;
        s.body->setBounds(0, y, width, h);
        y += h + 18;
    }
    // Room to bring the last section to the top.
    content_.setSize(width, y + juce::jmax(0, viewport_.getHeight() - (sections_.empty() ? 0 : y - sections_.back().top)));
    content_.repaint();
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
    scale_.setSelectedId(global.displayScale, juce::dontSendNotification);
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
    notice_.setColour(juce::Label::textColourId, currentPalette().danger); // The palette may have changed.
    layoutSections(); // The Custom rows take room only when shown.
    repaint();
}
juce::Rectangle<int> GlobalPanel::panel() const {
    return getLocalBounds().withSizeKeepingCentre(juce::jmin(getWidth() - 20, 760), juce::jmin(getHeight() - 20, 560));
}
void GlobalPanel::paint(juce::Graphics &g) {
    const auto &p = currentPalette();
    g.fillAll(juce::Colours::black.withAlpha(.5f)); // The editor beneath, dimmed.
    const auto area = panel().toFloat();
    g.setColour(p.panel);
    g.fillRoundedRectangle(area, 8);
    g.setColour(p.line);
    g.drawRoundedRectangle(area, 8, 1);
    // The rail's edge.
    g.fillRect(juce::Rectangle<float>(area.getX() + 160, area.getY() + 52, 1, area.getHeight() - 64));
    g.setColour(p.text);
    g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
    g.drawText("Global Setup", area.reduced(16, 12).removeFromTop(28).withTrimmedLeft(40), juce::Justification::centredLeft);
}
void GlobalPanel::resized() {
    auto area = panel().reduced(16, 12);
    auto top = area.removeFromTop(28);
    close_.setBounds(top.removeFromLeft(28));
    area.removeFromTop(12);
    if (notice_.isVisible()) {
        notice_.setColour(juce::Label::textColourId, currentPalette().danger);
        notice_.setBounds(area.removeFromTop(24));
        area.removeFromTop(4);
    }
    auto rail = area.removeFromLeft(140);
    area.removeFromLeft(20);
    for (auto &s : sections_) {
        s.tab->setBounds(rail.removeFromTop(30).reduced(0, 2));
        rail.removeFromTop(2);
    }
    viewport_.setBounds(area);
    layoutSections();
}
} // namespace bessel::desktop

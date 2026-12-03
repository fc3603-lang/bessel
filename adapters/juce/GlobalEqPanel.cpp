#include "GlobalEqPanel.hpp"
#include "Appearance.hpp"

#include <cmath>

namespace bessel::desktop {
namespace {
// The selected band's controls, in this order (the Parametric EQ's band parameter names).
constexpr std::array<const char *, 6> controlIds{"freq", "gain", "q", "type", "slope", "on"};
constexpr std::array<const char *, 6> controlCaptions{"Freq", "Gain", "Q", "Type", "Slope", "On"};
EqCurveView::Band bandOf(const GlobalEqBand &b) { return {b.on, b.type, b.slope, b.frequencyHz, b.gainDb, b.q}; }
} // namespace

GlobalEqPanel::GlobalEqPanel(Mode mode, bool standalone) : mode_(mode), standalone_(standalone) {
    const juce::String prefix = mode == Mode::overlay ? "globalEq" : "globalEqCard";
    setComponentID(prefix);
    title_.setText(mode == Mode::overlay ? "Global EQ" : "Global EQ (this machine)", juce::dontSendNotification);
    title_.setFont(juce::FontOptions(mode == Mode::overlay ? 18.f : 12.f, juce::Font::bold));
    // The card is narrow: its note says the same in fewer words.
    const auto card = mode == Mode::card;
    noteText_ = standalone ? (card ? "This machine only, not in presets." : "This machine only: not saved with presets or projects.")
                             : (card ? "Standalone only (not in this plug-in)."
                                     : "Plays in the Standalone only, so a project sounds the same on every machine. "
                                       "This machine's settings can still be viewed and edited here.");
    note_.setText(noteText_, juce::dontSendNotification);
    note_.setFont(juce::FontOptions(11.f));
    note_.setMinimumHorizontalScale(.8f);
    for (auto *c : std::initializer_list<juce::Component *>{&title_, &note_, &on_, &reset_, &curve_}) addAndMakeVisible(c);
    for (std::size_t pair = 0; pair < devicePairs; ++pair) {
        auto &tab = outputs_[pair];
        tab.setButtonText("OUT " + juce::String(static_cast<int>(pair) + 1));
        tab.setComponentID(prefix + "Out" + juce::String(static_cast<int>(pair) + 1));
        tab.setClickingTogglesState(false);
        tab.onClick = [this, pair] { cancelDrag(); showOutput(pair); };
        if (mode == Mode::overlay) addAndMakeVisible(tab);
    }
    if (mode == Mode::overlay) {
        close_.setComponentID("globalEqClose");
        close_.onClick = [this] { cancelDrag(); setVisible(false); };
        addAndMakeVisible(close_);
    }
    on_.setComponentID(prefix + "On");
    on_.setTooltip("Global EQ of this output on or bypassed");
    on_.onClick = [this] {
        if (updating_) return;
        eq_[pair_].on = on_.getToggleState();
        if (onLive) onLive(pair_, eq_[pair_]);
        store();
    };
    reset_.setComponentID(prefix + "Reset");
    reset_.setTooltip("This output's five bands back to flat (on or bypassed stays)");
    reset_.onClick = [this] {
        cancelDrag();
        for (std::size_t b = 0; b < globalEqBands; ++b) eq_[pair_].bands[b] = defaultGlobalEqBand(b);
        if (onLive) onLive(pair_, eq_[pair_]);
        store();
        refreshControls();
    };
    curve_.setComponentID(prefix + "Curve");
    curve_.gainLimit = globalEqGainLimitDb;
    curve_.bandDefault = [](int band) { return bandOf(defaultGlobalEqBand(static_cast<std::size_t>(band))); };
    curve_.onEdit = [this](int band, const std::string &id, float value) { edit(band, id, value); };
    curve_.onGesture = [this](int, const std::string &, bool begin) {
        if (begin) { ++gestures_; return; }
        gestures_ = std::max(0, gestures_ - 1);
        if (gestures_ == 0 && unsaved_) store();
    };
    curve_.onSelect = [this](int) { refreshControls(); };
    curve_.spectrum = [this](std::vector<float> &left, std::vector<float> &right) {
        return spectrum && spectrum(pair_, left, right);
    };
    const auto types = effectParameterChoices("eq.parametric", "b1_type");
    for (std::size_t i = 0; i < controlCount; ++i) {
        auto &c = controls_[i];
        c.setComponentID(prefix + ":" + controlIds[i]);
        c.setName(controlCaptions[i]);
        c.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        c.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 72, 16);
        captions_[i].setText(controlCaptions[i], juce::dontSendNotification);
        captions_[i].setJustificationType(juce::Justification::centred);
        captions_[i].setFont(juce::FontOptions(11.f));
        addAndMakeVisible(c);
        addAndMakeVisible(captions_[i]);
        c.onDragStart = [this] { ++gestures_; };
        c.onDragEnd = [this] {
            gestures_ = std::max(0, gestures_ - 1);
            if (gestures_ == 0 && unsaved_) store();
        };
        c.onValueChange = [this, i] {
            if (!updating_) edit(curve_.selected(), controlIds[i], static_cast<float>(controls_[i].getValue()));
        };
    }
    auto &freq = controls_[0], &gain = controls_[1], &q = controls_[2], &type = controls_[3], &slope = controls_[4], &on = controls_[5];
    freq.setRange(20, 20000, .1);
    freq.setSkewFactorFromMidPoint(std::sqrt(20.0 * 20000));
    freq.setTextValueSuffix(" Hz");
    freq.setNumDecimalPlacesToDisplay(0);
    gain.setRange(-globalEqGainLimitDb, globalEqGainLimitDb, .1);
    gain.setTextValueSuffix(" dB");
    q.setRange(.2, 16, .01);
    q.setSkewFactorFromMidPoint(std::sqrt(.2 * 16));
    type.setRange(0, 4, 1);
    type.textFromValueFunction = [types](double v) {
        const auto i = static_cast<std::size_t>(std::clamp(std::lround(v), 0L, static_cast<long>(types.size()) - 1));
        return juce::String(std::string(types[i]));
    };
    slope.setRange(0, 1, 1);
    slope.textFromValueFunction = [](double v) { return juce::String(v >= .5 ? "24 dB/oct" : "12 dB/oct"); };
    on.setRange(0, 1, 1);
    on.textFromValueFunction = [](double v) { return juce::String(v >= .5 ? "On" : "Off"); };
    for (auto *c : {&type, &slope, &on}) c->updateText();
    sync();
}
GlobalEqPanel::~GlobalEqPanel() { stopTimer(); }

void GlobalEqPanel::showOutput(std::size_t pair) {
    pair = std::min(pair, devicePairs - 1);
    if (pair == pair_) return;
    cancelDrag();
    pair_ = pair;
    refreshControls();
}
void GlobalEqPanel::setSampleRate(double rate) {
    if (!(rate > 0) || rate == curve_.sampleRate) return;
    curve_.sampleRate = rate;
    curve_.repaint();
}
void GlobalEqPanel::sync() {
    if (gestures_ > 0) return; // What a drag is changing is not put back meanwhile.
    GlobalSetup setup;
    eq_ = setup.read().outputEq;
    seen_ = setup.file().getLastModificationTime();
    unsaved_ = false;
    refreshControls();
}
void GlobalEqPanel::cancelDrag() {
    curve_.cancelDrag(); // Its gesture end writes what it changed.
    if (gestures_ > 0) { // A knob drag cut short.
        gestures_ = 0;
        if (unsaved_) store();
    }
}
void GlobalEqPanel::edit(int band, const std::string &id, float value) {
    if (band < 0 || band >= static_cast<int>(globalEqBands) || !std::isfinite(value)) return;
    auto &b = eq_[pair_].bands[static_cast<std::size_t>(band)];
    if (id == "on") b.on = value >= .5f;
    else if (id == "type") b.type = std::clamp(static_cast<int>(std::lround(value)), 0, 4);
    else if (id == "slope") b.slope = value >= .5f ? 1 : 0;
    else if (id == "freq") b.frequencyHz = std::clamp(value, 20.f, 20000.f);
    else if (id == "q") b.q = std::clamp(value, .2f, 16.f);
    else if (id == "gain") b.gainDb = std::clamp(value, -globalEqGainLimitDb, globalEqGainLimitDb);
    else return;
    unsaved_ = true;
    if (onLive) onLive(pair_, eq_[pair_]);
    if (gestures_ == 0) store();
    refreshControls();
}
void GlobalEqPanel::store() {
    GlobalSetup setup;
    auto global = setup.read(); // Only this pair's EQ changes; the rest is as the file has it now.
    global.outputEq[pair_] = eq_[pair_];
    if (!setup.write(global)) { // Plays, but is not kept: said, and tried again with the next change.
        note_.setText("Could not save Global Setup: this change is heard but not kept.", juce::dontSendNotification);
        return;
    }
    seen_ = setup.file().getLastModificationTime();
    // The other pairs as the file has them (another window may have changed them).
    for (std::size_t pair = 0; pair < devicePairs; ++pair)
        if (pair != pair_) eq_[pair] = global.outputEq[pair];
    unsaved_ = false;
    note_.setText(noteText_, juce::dontSendNotification);
}
void GlobalEqPanel::refreshControls() {
    const juce::ScopedValueSetter<bool> quiet(updating_, true);
    const auto &eq = eq_[pair_];
    EqCurveView::Bands bands;
    for (std::size_t b = 0; b < globalEqBands; ++b) bands[b] = bandOf(eq.bands[b]);
    curve_.show(bands, true);
    const auto &band = eq.bands[static_cast<std::size_t>(curve_.selected())];
    const std::array<double, controlCount> values{band.frequencyHz, band.gainDb, band.q, static_cast<double>(band.type),
                                                  static_cast<double>(band.slope), band.on ? 1.0 : 0.0};
    for (std::size_t i = 0; i < controlCount; ++i)
        if (!controls_[i].isMouseButtonDown()) controls_[i].setValue(values[i], juce::dontSendNotification);
    controls_[1].setEnabled(band.type <= 2); // Gain: a peak's or a shelf's.
    controls_[2].setEnabled(band.type == 0); // Q: a peak's.
    controls_[4].setEnabled(band.type >= 3); // Slope: a pass filter's.
    for (std::size_t i = 0; i < controlCount; ++i)
        captions_[i].setText("Band " + juce::String(curve_.selected() + 1) + " " + controlCaptions[i], juce::dontSendNotification);
    on_.setToggleState(eq.on, juce::dontSendNotification);
    for (std::size_t pair = 0; pair < devicePairs; ++pair) {
        const auto &p = currentPalette();
        outputs_[pair].setToggleState(pair == pair_, juce::dontSendNotification);
        outputs_[pair].setColour(juce::TextButton::buttonColourId, pair == pair_ ? p.accent : p.raised);
        outputs_[pair].setColour(juce::TextButton::textColourOffId, pair == pair_ ? p.onAccent : p.text);
    }
    if (mode_ == Mode::card)
        title_.setText("Global EQ (this machine): OUT" + juce::String(static_cast<int>(pair_) + 1), juce::dontSendNotification);
    repaint();
}
void GlobalEqPanel::visibilityChanged() {
    if (isVisible()) {
        sync();
        startTimerHz(4);
    } else {
        cancelDrag();
        stopTimer();
    }
}
// Another window (or the Standalone's settings page) may have changed the file.
void GlobalEqPanel::timerCallback() {
    if (gestures_ == 0 && !curve_.dragging() && GlobalSetup().file().getLastModificationTime() != seen_) sync();
}

juce::Rectangle<int> GlobalEqPanel::panel() const {
    if (mode_ == Mode::card) return getLocalBounds();
    return getLocalBounds().withSizeKeepingCentre(juce::jmin(getWidth() - 20, 860), juce::jmin(getHeight() - 20, 560));
}
void GlobalEqPanel::paint(juce::Graphics &g) {
    const auto &p = currentPalette();
    if (mode_ == Mode::card) return; // The card is drawn by the inspector behind it.
    g.fillAll(juce::Colours::black.withAlpha(.45f));
    const auto area = panel().toFloat();
    g.setColour(p.panel);
    g.fillRoundedRectangle(area, 8);
    g.setColour(p.line);
    g.drawRoundedRectangle(area, 8, 1);
}
void GlobalEqPanel::resized() {
    for (auto &l : captions_) l.setColour(juce::Label::textColourId, currentPalette().muted);
    note_.setColour(juce::Label::textColourId, currentPalette().muted);
    title_.setColour(juce::Label::textColourId, currentPalette().text);
    if (mode_ == Mode::card) {
        // Header: title, note, On, Reset. Below: the curve (left) and two rows of three controls.
        auto area = getLocalBounds();
        auto header = area.removeFromTop(20);
        reset_.setBounds(header.removeFromRight(64).reduced(0, 1));
        header.removeFromRight(6);
        on_.setBounds(header.removeFromRight(74));
        title_.setBounds(header.removeFromLeft(220));
        note_.setBounds(header);
        area.removeFromTop(4);
        auto controls = area.removeFromRight(juce::jmin(area.getWidth() / 2, 250));
        area.removeFromRight(8);
        curve_.setBounds(area);
        const int w = controls.getWidth() / 3, h = controls.getHeight() / 2;
        for (std::size_t i = 0; i < controlCount; ++i) {
            const auto cell = juce::Rectangle<int>(controls.getX() + static_cast<int>(i % 3) * w,
                                                   controls.getY() + static_cast<int>(i / 3) * h, w, h);
            auto c = cell;
            captions_[i].setBounds(c.removeFromTop(12));
            controls_[i].setBounds(c);
        }
        return;
    }
    auto area = panel().reduced(20, 14);
    auto top = area.removeFromTop(28);
    close_.setBounds(top.removeFromRight(90));
    title_.setBounds(top);
    note_.setBounds(area.removeFromTop(20));
    area.removeFromTop(6);
    auto row = area.removeFromTop(28);
    for (auto &tab : outputs_) {
        tab.setBounds(row.removeFromLeft(72).reduced(0, 2));
        row.removeFromLeft(4);
    }
    reset_.setBounds(row.removeFromRight(80).reduced(0, 2));
    row.removeFromRight(8);
    on_.setBounds(row.removeFromRight(90));
    area.removeFromTop(8);
    auto controls = area.removeFromBottom(juce::jmin(110, area.getHeight() / 3));
    area.removeFromBottom(8);
    curve_.setBounds(area);
    const int w = controls.getWidth() / static_cast<int>(controlCount);
    for (std::size_t i = 0; i < controlCount; ++i) {
        auto c = juce::Rectangle<int>(controls.getX() + static_cast<int>(i) * w, controls.getY(), w, controls.getHeight());
        captions_[i].setBounds(c.removeFromTop(14));
        controls_[i].setBounds(c.reduced(6, 0));
    }
}
} // namespace bessel::desktop

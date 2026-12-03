#include "EqCurveView.hpp"
#include "AnalyserView.hpp"
#include "Appearance.hpp"

#include <algorithm>
#include <cmath>

namespace bessel::desktop {
namespace {
constexpr double lowHz = 20, highHz = 20000, rangeDb = 18;
constexpr float dotRadius = 8, hitRadius = 13;
constexpr std::size_t spectrumFrames = 4096;
constexpr double spectrumFloorDb = -96; // The spectrum's own scale: -96..0 dBFS, bottom to top.
float roundTo(float v, float step) { return std::round(v / step) * step; }
} // namespace

EqCurveView::EqCurveView() {
    setComponentID("eqCurve");
    setRepaintsOnMouseActivity(false);
}
EqCurveView::~EqCurveView() { stopTimer(); }

void EqCurveView::show(const Bands &next, bool enabled) {
    if (!enabled) cancelDrag();
    updateTimer(); // spectrum may have been given after the view was added.
    auto shown = next;
    // What the pointer is moving follows the pointer, not the readback.
    if (drag_.band >= 0) {
        auto &b = shown[static_cast<std::size_t>(drag_.band)];
        const auto &own = bands_[static_cast<std::size_t>(drag_.band)];
        if (drag_.q) b.q = own.q;
        else { b.freq = own.freq; b.gain = own.gain; }
    }
    if (shown == bands_ && enabled == enabled_) return;
    bands_ = shown;
    enabled_ = enabled;
    repaint();
}
void EqCurveView::select(int band) {
    band = std::clamp(band, 0, static_cast<int>(peqBands) - 1);
    if (band == selected_) return;
    selected_ = band;
    repaint();
}
void EqCurveView::cancelDrag() {
    if (drag_.band < 0) return;
    const auto ended = drag_;
    drag_ = {};
    if (!onGesture) return;
    if (ended.q) onGesture(ended.band, "q", false);
    else {
        onGesture(ended.band, "freq", false);
        onGesture(ended.band, "gain", false);
    }
}

juce::Rectangle<float> EqCurveView::plot() const {
    return getLocalBounds().toFloat().withTrimmedLeft(30).withTrimmedRight(8).withTrimmedTop(8).withTrimmedBottom(16);
}
float EqCurveView::xOf(double hz) const {
    const auto p = plot();
    const double t = std::log(std::clamp(hz, lowHz, highHz) / lowHz) / std::log(highHz / lowHz);
    return p.getX() + static_cast<float>(t) * p.getWidth();
}
double EqCurveView::hzAt(float x) const {
    const auto p = plot();
    const double t = std::clamp(static_cast<double>((x - p.getX()) / std::max(1.f, p.getWidth())), 0.0, 1.0);
    return lowHz * std::pow(highHz / lowHz, t);
}
float EqCurveView::yOf(double db) const {
    const auto p = plot();
    return p.getCentreY() - static_cast<float>(std::clamp(db, -rangeDb, rangeDb) / rangeDb) * p.getHeight() * .5f;
}
double EqCurveView::dbAt(float y) const {
    const auto p = plot();
    return (p.getCentreY() - y) / std::max(1.f, p.getHeight() * .5f) * rangeDb;
}
juce::Point<float> EqCurveView::dotAt(int band) const {
    const auto &b = bands_[static_cast<std::size_t>(band)];
    // A pass filter has no gain: its dot sits on the 0 dB line.
    return {xOf(b.freq), yOf(hasGain(b) ? b.gain : 0)};
}
int EqCurveView::dotNear(juce::Point<float> p) const {
    int best = -1;
    float nearest = hitRadius;
    // The selected band's dot is on top, so it wins a tie.
    for (int i = static_cast<int>(peqBands); i-- > 0;) {
        const int band = (i + selected_ + 1) % static_cast<int>(peqBands);
        if (const auto d = dotAt(band).getDistanceFrom(p); d < nearest) { nearest = d; best = band; }
    }
    return best;
}
PeqBand EqCurveView::peqOf(const Band &b) {
    return {b.on, b.type, b.slope, static_cast<double>(b.freq), static_cast<double>(b.q), static_cast<double>(b.gain)};
}

juce::PopupMenu EqCurveView::menuFor(int band) const {
    const auto &b = bands_[static_cast<std::size_t>(band)];
    juce::PopupMenu menu;
    const auto types = effectParameterChoices("eq.parametric", "b1_type");
    for (std::size_t t = 0; t < types.size(); ++t)
        menu.addItem(static_cast<int>(t) + 1, juce::String(std::string(types[t])), true, b.type == static_cast<int>(t));
    menu.addSeparator();
    const bool pass = b.type >= 3;
    menu.addItem(11, "12 dB/oct", pass, pass && b.slope == 0);
    menu.addItem(12, "24 dB/oct", pass, pass && b.slope == 1);
    menu.addSeparator();
    menu.addItem(21, "Band on", true, b.on);
    menu.addItem(31, "Reset band", static_cast<bool>(bandDefault));
    return menu;
}
void EqCurveView::runMenu(int band, int id) {
    if (band < 0 || band >= static_cast<int>(peqBands) || !enabled_) return;
    const auto &b = bands_[static_cast<std::size_t>(band)];
    if (id >= 1 && id <= 5) editOnce(band, "type", static_cast<float>(id - 1));
    else if ((id == 11 || id == 12) && b.type >= 3) editOnce(band, "slope", static_cast<float>(id - 11));
    else if (id == 21) editOnce(band, "on", b.on ? 0.f : 1.f);
    else if (id == 31 && bandDefault) {
        const auto d = bandDefault(band);
        const auto now = b; // Changes below may come back through show().
        if (now.type != d.type) editOnce(band, "type", static_cast<float>(d.type));
        if (now.slope != d.slope) editOnce(band, "slope", static_cast<float>(d.slope));
        if (now.freq != d.freq) editOnce(band, "freq", d.freq);
        if (now.q != d.q) editOnce(band, "q", d.q);
        if (now.gain != d.gain) editOnce(band, "gain", d.gain);
        if (now.on != d.on) editOnce(band, "on", d.on ? 1.f : 0.f);
    }
}
void EqCurveView::editOnce(int band, const std::string &id, float value) {
    auto &b = bands_[static_cast<std::size_t>(band)];
    if (id == "on") b.on = value != 0;
    else if (id == "type") b.type = static_cast<int>(value);
    else if (id == "slope") b.slope = static_cast<int>(value);
    else if (id == "freq") b.freq = value;
    else if (id == "q") b.q = value;
    else if (id == "gain") b.gain = value;
    repaint();
    if (onGesture) onGesture(band, id, true);
    if (onEdit) onEdit(band, id, value);
    if (onGesture) onGesture(band, id, false);
}

void EqCurveView::mouseDown(const juce::MouseEvent &e) {
    if (!enabled_) return;
    const int band = dotNear(e.position);
    if (e.mods.isPopupMenu()) {
        if (band < 0) return;
        select(band);
        if (onSelect) onSelect(band);
        menuBand_ = band;
        menuFor(band).showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(),
                                    [safe = juce::Component::SafePointer<EqCurveView>(this), band](int result) {
                                        if (safe && result > 0) safe->runMenu(band, result);
                                    });
        return;
    }
    if (band < 0) return;
    select(band);
    if (onSelect) onSelect(band);
    // The kind of drag is decided here and kept until the button is released. Q is a peak's only:
    // an Option-drag on any other band does nothing.
    if (e.mods.isAltDown() && bands_[static_cast<std::size_t>(band)].type != 0) return;
    drag_ = {band, e.mods.isAltDown(), e.position.y, bands_[static_cast<std::size_t>(band)].q};
    if (!onGesture) return;
    if (drag_.q) onGesture(band, "q", true);
    else {
        onGesture(band, "freq", true);
        onGesture(band, "gain", true);
    }
}
void EqCurveView::mouseDrag(const juce::MouseEvent &e) {
    if (drag_.band < 0 || !enabled_) return;
    auto &b = bands_[static_cast<std::size_t>(drag_.band)];
    const auto send = [&](const char *id, float &field, float value) {
        if (value == field) return;
        field = value;
        repaint();
        if (onEdit) onEdit(drag_.band, id, value);
    };
    if (drag_.q) {
        // Up narrows: twice the Q every 40 pixels.
        const auto q = std::clamp(drag_.startQ * std::pow(2.f, (drag_.startY - e.position.y) / 40.f), .2f, 16.f);
        send("q", b.q, roundTo(q, .01f));
        return;
    }
    const auto hz = static_cast<float>(hzAt(e.position.x));
    send("freq", b.freq, std::clamp(hz >= 1000 ? roundTo(hz, 1) : roundTo(hz, .1f), 20.f, 20000.f));
    if (hasGain(b))
        send("gain", b.gain, std::clamp(roundTo(static_cast<float>(dbAt(e.position.y)), .1f), -gainLimit, gainLimit));
}
void EqCurveView::mouseUp(const juce::MouseEvent &) { cancelDrag(); }
void EqCurveView::mouseDoubleClick(const juce::MouseEvent &e) {
    if (!enabled_ || e.mods.isPopupMenu() || dotNear(e.position) >= 0 || !plot().contains(e.position)) return;
    const auto hz = std::clamp(static_cast<float>(std::round(hzAt(e.position.x))), 20.f, 20000.f);
    const auto db = std::clamp(roundTo(static_cast<float>(dbAt(e.position.y)), .1f), -gainLimit, gainLimit);
    // The nearest band (in octaves) that is off comes on here; all on, the nearest band moves here.
    const auto nearestBand = [&](bool offOnly) {
        int found = -1;
        double nearest = 1e9;
        for (int b = 0; b < static_cast<int>(peqBands); ++b) {
            const auto &band = bands_[static_cast<std::size_t>(b)];
            if (offOnly && band.on) continue;
            if (const auto d = std::abs(std::log2(band.freq / hz)); d < nearest) { nearest = d; found = b; }
        }
        return found;
    };
    int band = nearestBand(true);
    const bool wasOff = band >= 0;
    if (!wasOff) band = nearestBand(false);
    select(band);
    if (onSelect) onSelect(band);
    editOnce(band, "freq", hz);
    if (hasGain(bands_[static_cast<std::size_t>(band)])) editOnce(band, "gain", db);
    if (wasOff) editOnce(band, "on", 1);
}
void EqCurveView::mouseWheelMove(const juce::MouseEvent &e, const juce::MouseWheelDetails &wheel) {
    if (!enabled_ || drag_.band >= 0) return;
    const int pointed = dotNear(e.position);
    const int band = pointed >= 0 ? pointed : selected_;
    const auto &b = bands_[static_cast<std::size_t>(band)];
    if (b.type != 0 || wheel.deltaY == 0) return; // Q shapes a peak only.
    const auto q = std::clamp(roundTo(b.q * std::pow(2.f, wheel.deltaY * 2), .01f), .2f, 16.f);
    if (q == b.q) return;
    select(band);
    editOnce(band, "q", q);
}

// Shown: it and every parent visible, in a window that is not minimised (a window not yet on the
// screen counts: the editor's first paint must not wait for a tick).
bool EqCurveView::shown() const {
    for (const auto *c = static_cast<const juce::Component *>(this); c; c = c->getParentComponent())
        if (!c->isVisible()) return false;
    if (const auto *peer = getPeer()) return !peer->isMinimised();
    return true;
}
// The timer runs while the view itself is visible and in a window; JUCE tells a component only
// of its own visibility, not a parent's or the window's, so the timer checks those itself: while
// any of them hides it, it ticks slowly and reads nothing; shown again, it reads at 15 Hz.
void EqCurveView::updateTimer() {
    if (spectrum && isVisible() && getParentComponent() != nullptr) {
        if (!isTimerRunning()) startTimerHz(15);
    } else if (isTimerRunning()) {
        stopTimer();
        average_.clear();
    }
}
void EqCurveView::timerCallback() {
    if (!spectrum) { updateTimer(); return; }
    if (!shown()) {
        if (getTimerInterval() < 250) { startTimerHz(4); average_.clear(); }
        return;
    }
    if (getTimerInterval() > 100) startTimerHz(15);
    if (!spectrum(left_, right_) || left_.size() != spectrumFrames || right_.size() != spectrumFrames) return;
    for (std::size_t n = 0; n < spectrumFrames; ++n) left_[n] = (left_[n] + right_[n]) * .5f;
    const auto db = spectrumDb(left_);
    if (average_.size() != db.size()) average_ = db;
    for (std::size_t k = 0; k < db.size(); ++k) { // About a quarter of a second, on power.
        const double p = std::pow(10.0, average_[k] / 10) * .75 + std::pow(10.0, db[k] / 10) * .25;
        average_[k] = static_cast<float>(10 * std::log10(std::max(p, 1e-18)));
    }
    repaint();
}

void EqCurveView::paint(juce::Graphics &g) {
    const auto &pal = currentPalette();
    g.setColour(pal.field);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 6);
    const auto p = plot();
    // The spectrum, behind everything.
    if (!average_.empty()) {
        juce::Path fill;
        fill.startNewSubPath(p.getX(), p.getBottom());
        const auto bins = average_.size() - 1;
        for (std::size_t k = 1; k <= bins; ++k) {
            const double hz = static_cast<double>(k) * sampleRate / static_cast<double>(spectrumFrames);
            if (hz < lowHz || hz > highHz) continue;
            const double t = std::clamp((average_[k] - spectrumFloorDb) / -spectrumFloorDb, 0.0, 1.0);
            fill.lineTo(xOf(hz), p.getBottom() - static_cast<float>(t) * p.getHeight());
        }
        fill.lineTo(p.getRight(), p.getBottom());
        fill.closeSubPath();
        g.setColour(pal.muted.withAlpha(.22f));
        g.fillPath(fill);
    }
    // The grid: 50 Hz-10 kHz, and every 6 dB.
    g.setFont(juce::FontOptions(9.5f));
    for (const double hz : {50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0}) {
        g.setColour(pal.line.withAlpha(.35f));
        g.drawVerticalLine(juce::roundToInt(xOf(hz)), p.getY(), p.getBottom());
        g.setColour(pal.muted);
        g.drawText(hz >= 1000 ? juce::String(hz / 1000, 0) + "k" : juce::String(hz, 0),
                   juce::Rectangle<float>(xOf(hz) - 16, p.getBottom() + 2, 32, 12), juce::Justification::centred);
    }
    for (double db = -rangeDb; db <= rangeDb; db += 6) {
        g.setColour(pal.line.withAlpha(db == 0 ? .7f : .3f));
        g.drawHorizontalLine(juce::roundToInt(yOf(db)), p.getX(), p.getRight());
        g.setColour(pal.muted);
        g.drawText((db > 0 ? "+" : "") + juce::String(static_cast<int>(db)), juce::Rectangle<float>(0, yOf(db) - 6, 26, 12),
                   juce::Justification::centredRight);
    }
    // Each band's own response dashed (the selected one in the accent), then all of them solid.
    const int points = std::max(2, juce::roundToInt(p.getWidth() / 2));
    const auto curveOf = [&](const std::function<double(double)> &db) {
        juce::Path path;
        for (int i = 0; i <= points; ++i) {
            const float x = p.getX() + p.getWidth() * static_cast<float>(i) / static_cast<float>(points);
            const auto at = juce::Point<float>(x, yOf(db(hzAt(x))));
            if (i == 0) path.startNewSubPath(at); else path.lineTo(at);
        }
        return path;
    };
    g.saveState();
    g.reduceClipRegion(p.toNearestInt());
    for (int b = 0; b < static_cast<int>(peqBands); ++b) {
        const auto &band = bands_[static_cast<std::size_t>(b)];
        if (!band.on) continue;
        const auto path = curveOf([&](double hz) { return peqBandResponseDb(peqOf(band), sampleRate, hz); });
        juce::Path dashed;
        const float dashes[] = {4, 3};
        juce::PathStrokeType(1).createDashedStroke(dashed, path, dashes, 2);
        g.setColour(b == selected_ ? pal.accent.withAlpha(.8f) : pal.text.withAlpha(.3f));
        g.fillPath(dashed);
    }
    std::array<PeqBand, peqBands> all;
    for (std::size_t b = 0; b < peqBands; ++b) all[b] = peqOf(bands_[b]);
    g.setColour(enabled_ ? pal.accent : pal.muted);
    g.strokePath(curveOf([&](double hz) { return peqResponseDb(all, sampleRate, hz); }), juce::PathStrokeType(2));
    g.restoreState();
    // The dots: filled when the band is on, outlined when off; the selected one ringed.
    g.setFont(juce::FontOptions(10.f, juce::Font::bold));
    for (int i = 0; i < static_cast<int>(peqBands); ++i) {
        const int b = (i + selected_ + 1) % static_cast<int>(peqBands); // The selected one last, on top.
        const auto &band = bands_[static_cast<std::size_t>(b)];
        const auto dot = juce::Rectangle<float>(dotRadius * 2, dotRadius * 2).withCentre(dotAt(b));
        const auto colour = enabled_ ? pal.accent : pal.muted;
        if (band.on) {
            g.setColour(colour);
            g.fillEllipse(dot);
            g.setColour(pal.onAccent);
        } else {
            g.setColour(pal.field);
            g.fillEllipse(dot);
            g.setColour(pal.muted);
            g.drawEllipse(dot.reduced(1), 1.5f);
        }
        g.drawText(juce::String(b + 1), dot, juce::Justification::centred);
        if (b == selected_) {
            g.setColour(pal.text);
            g.drawEllipse(dot.expanded(3), 1.5f);
        }
    }
}
} // namespace bessel::desktop

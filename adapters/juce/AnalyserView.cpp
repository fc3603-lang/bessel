#include "AnalyserView.hpp"
#include "Appearance.hpp"
#include "BesselProcessor.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace bessel::desktop {
namespace {
constexpr std::size_t fftSize = 8192;
void fft(std::vector<std::complex<double>> &a) {
    const auto n = a.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        auto bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (std::size_t length = 2; length <= n; length <<= 1) {
        const auto angle = -2 * std::numbers::pi / static_cast<double>(length);
        const std::complex<double> step(std::cos(angle), std::sin(angle));
        for (std::size_t start = 0; start < n; start += length) {
            std::complex<double> w(1, 0);
            for (std::size_t k = 0; k < length / 2; ++k, w *= step) {
                const auto even = a[start + k], odd = a[start + k + length / 2] * w;
                a[start + k] = even + odd;
                a[start + k + length / 2] = even - odd;
            }
        }
    }
}
// Colours by role from the appearance in use.
const Palette &pal = currentPalette();
const juce::Colour &ink = pal.text, &paper = pal.field;
} // namespace

std::vector<float> spectrumDb(const std::vector<float> &block) {
    const auto n = block.size();
    std::vector<std::complex<double>> a(n);
    double windowSum = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2 * std::numbers::pi * static_cast<double>(i) / static_cast<double>(n));
        windowSum += w;
        a[i] = block[i] * w;
    }
    fft(a);
    std::vector<float> db(n / 2 + 1);
    for (std::size_t k = 0; k <= n / 2; ++k) {
        // A full-scale sine reads 0 dBFS at its bin.
        const double amplitude = 2 * std::abs(a[k]) / windowSum;
        db[k] = static_cast<float>(20 * std::log10(std::max(amplitude, 1e-9)));
    }
    return db;
}

AnalyserView::AnalyserView(BesselProcessor &processor, std::function<AnalyserSettings()> settings)
    : processor_(processor), settings_(std::move(settings)) {
    setComponentID("analyserView");
    addAndMakeVisible(close_);
    addAndMakeVisible(clear_);
    close_.onClick = [this] { show({}); };
    clear_.onClick = [this] { for (auto &p : peak_) p.clear(); };
}
void AnalyserView::show(std::string instanceId) {
    instanceId_ = std::move(instanceId);
    for (auto *v : {&average_[0], &average_[1], &peak_[0], &peak_[1]}) v->clear();
    setVisible(!instanceId_.empty());
    if (instanceId_.empty()) stopTimer();
    else startTimerHz(15);
    repaint();
}
void AnalyserView::resized() {
    close_.setBounds(getWidth() - 86, 4, 80, 22);
    clear_.setBounds(getWidth() - 196, 4, 104, 22);
}
void AnalyserView::mouseDown(const juce::MouseEvent &) {} // Its own area: nothing behind takes the click.
void AnalyserView::timerCallback() {
    if (instanceId_.empty() || !processor_.readAnalyser(instanceId_, left_, right_, fftSize)) return;
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const double elapsed = lastMs_ > 0 ? now - lastMs_ : 66;
    lastMs_ = now;
    const auto s = settings_();
    const float keep = s.averageMs <= 0 ? 0.f : static_cast<float>(std::exp(-elapsed / s.averageMs));
    for (std::size_t c = 0; c < 2; ++c) {
        const auto db = spectrumDb(c == 0 ? left_ : right_);
        auto &avg = average_[c];
        if (avg.size() != db.size()) avg = db;
        for (std::size_t k = 0; k < db.size(); ++k) {
            // Averaged on power, shown in dB.
            const double p = std::pow(10.0, avg[k] / 10) * keep + std::pow(10.0, db[k] / 10) * (1 - keep);
            avg[k] = static_cast<float>(10 * std::log10(std::max(p, 1e-18)));
        }
        auto &peak = peak_[c];
        auto &when = peakTime_[c];
        if (s.hold == 0) { peak.clear(); continue; }
        if (peak.size() != avg.size()) { peak = avg; when.assign(avg.size(), now); }
        for (std::size_t k = 0; k < avg.size(); ++k)
            if (avg[k] >= peak[k] || (s.hold == 1 && now - when[k] > 1000)) { peak[k] = avg[k]; when[k] = now; }
    }
    repaint();
}
void AnalyserView::paint(juce::Graphics &g) {
    g.fillAll(paper);
    g.setColour(ink);
    g.drawRect(getLocalBounds());
    auto area = getLocalBounds().toFloat().reduced(40, 28);
    area.removeFromTop(8);
    const auto s = settings_();
    const double rate = processor_.getSampleRate() > 0 ? processor_.getSampleRate() : 48000;
    const double nyquist = rate / 2, lowHz = 20;
    const auto x = [&](double hz) {
        const double t = s.linear ? hz / nyquist : std::log(std::max(hz, lowHz) / lowHz) / std::log(nyquist / lowHz);
        return area.getX() + static_cast<float>(t) * area.getWidth();
    };
    const auto y = [&](float db) {
        const float t = (std::clamp(db, s.floorDb, 0.f) - 0) / s.floorDb;
        return area.getY() + t * area.getHeight();
    };
    g.setFont(12.0f);
    for (float db = 0; db >= s.floorDb; db -= 12) {
        g.setColour(ink.withAlpha(.2f));
        g.drawHorizontalLine(static_cast<int>(y(db)), area.getX(), area.getRight());
        g.setColour(ink);
        g.drawText(juce::String(static_cast<int>(db)), juce::Rectangle<float>(4, y(db) - 7, 32, 14), juce::Justification::right);
    }
    for (const double hz : {50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0}) {
        if (hz >= nyquist) continue;
        g.setColour(ink.withAlpha(.2f));
        g.drawVerticalLine(static_cast<int>(x(hz)), area.getY(), area.getBottom());
        g.setColour(ink);
        g.drawText(hz >= 1000 ? juce::String(hz / 1000, 0) + "k" : juce::String(hz, 0),
                   juce::Rectangle<float>(x(hz) - 20, area.getBottom() + 2, 40, 14), juce::Justification::centred);
    }
    g.drawText("Spectrum: " + juce::String(instanceId_), juce::Rectangle<float>(area.getX(), 4, 400, 18), juce::Justification::left);
    const auto curve = [&](const std::vector<float> &db, juce::Colour colour, float thickness) {
        if (db.size() < 2) return;
        juce::Path path;
        bool started = false;
        for (std::size_t k = 1; k < db.size(); ++k) {
            const double hz = static_cast<double>(k) * rate / static_cast<double>(fftSize);
            if (hz < lowHz && !s.linear) continue;
            const auto point = juce::Point<float>(x(hz), y(db[k]));
            if (!started) { path.startNewSubPath(point); started = true; }
            else path.lineTo(point);
        }
        g.setColour(colour);
        g.strokePath(path, juce::PathStrokeType(thickness));
    };
    for (std::size_t c = 0; c < 2; ++c) {
        if (s.channel != 2 && static_cast<int>(c) != s.channel) continue;
        const auto colour = c == 0 ? juce::Colour(pal.dark ? 0xff6fa8dc : 0xff2f6fb0) : juce::Colour(pal.dark ? 0xffe08a4f : 0xffc0562f);
        curve(peak_[c], colour.withAlpha(0.35f), 1.0f);
        curve(average_[c], colour, 1.5f);
    }
    if (average_[0].empty()) {
        g.setColour(ink);
        g.drawText("No signal through this analyser yet", area, juce::Justification::centred);
    }
}
} // namespace bessel::desktop

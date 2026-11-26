#include "Appearance.hpp"
#include <cmath>

namespace bessel::desktop {
namespace {
float channel(std::uint8_t v) {
    const auto c = v / 255.0f;
    return c <= 0.03928f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}
float luminance(juce::Colour c) {
    return 0.2126f * channel(c.getRed()) + 0.7152f * channel(c.getGreen()) + 0.0722f * channel(c.getBlue());
}
juce::Colour readableOn(juce::Colour fill) {
    const juce::Colour light(0xffffffff), dark(0xff000000);
    return contrastRatio(light, fill) >= contrastRatio(dark, fill) ? light : dark;
}
Palette &current() {
    static Palette palette = nightPalette();
    return palette;
}
std::uint64_t &generation() {
    static std::uint64_t value = 1;
    return value;
}
GlobalSettings &chosen() {
    static GlobalSettings settings;
    return settings;
}
void use(const Palette &palette) {
    if (palette == current()) return;
    current() = palette;
    ++generation();
}
} // namespace

Palette nightPalette() {
    return {true,
            juce::Colour(0xff121416), juce::Colour(0xff1a1d20), juce::Colour(0xff0f1113), juce::Colour(0xff23272b),
            juce::Colour(0xff3a4147), juce::Colour(0xffe6e8ea), juce::Colour(0xff9aa0a7),
            juce::Colour(0xff5fb3a5), juce::Colour(0xff0e1012),
            juce::Colour(0xff4a5259), juce::Colour(0xffd9dde1),
            juce::Colour(0xffe68080), juce::Colour(0xff8cc072)};
}
Palette dayPalette() {
    return {false,
            juce::Colour(0xffece9e3), juce::Colour(0xfff3f1ec), juce::Colour(0xffffffff), juce::Colour(0xfffbfaf7),
            juce::Colour(0xffbdb6aa), juce::Colour(0xff24221f), juce::Colour(0xff645e55),
            juce::Colour(0xff1a7064), juce::Colour(0xffffffff),
            juce::Colour(0xffc9c3b8), juce::Colour(0xff4a463f),
            juce::Colour(0xffb3261e), juce::Colour(0xff2f7f3e)};
}
Palette customPalette(const GlobalSettings &s) {
    auto p = s.customLight ? dayPalette() : nightPalette();
    // Background tint: hue and a little saturation on the neutral colours; brightness stays.
    const auto hue = static_cast<float>(s.customTintHue) / 360.0f;
    const auto saturation = static_cast<float>(s.customTint) / 100.0f * 0.22f;
    for (auto *c : {&p.background, &p.panel, &p.field, &p.raised, &p.line, &p.muted, &p.bypassed})
        *c = c->withHue(hue).withSaturation(saturation);
    // Tinting changes luminance: text colours are moved away from what they sit on until they read.
    const auto settle = [dark = p.dark](juce::Colour &c, float ratio, std::initializer_list<juce::Colour> on) {
        const auto worst = [&] {
            auto r = 21.0f;
            for (const auto b : on) r = juce::jmin(r, contrastRatio(c, b));
            return r;
        };
        for (int step = 0; step < 60 && worst() < ratio; ++step) c = dark ? c.brighter(0.04f) : c.darker(0.04f);
    };
    settle(p.muted, 4.5f, {p.background, p.panel, p.field});
    settle(p.danger, 4.5f, {p.background, p.panel, p.field});
    settle(p.ok, 3.0f, {p.background, p.panel, p.field});
    settle(p.onBypassed, 4.5f, {p.bypassed});
    // Accent: the chosen hue and saturation, lightness moved until it reads on the panel.
    float h{}, sat{}, l{};
    juce::Colour(s.customAccent).withAlpha(1.0f).getHSL(h, sat, l);
    auto accent = juce::Colour::fromHSL(h, sat, l, 1.0f);
    for (int step = 0; step < 50 && juce::jmin(contrastRatio(accent, p.panel), contrastRatio(accent, p.background)) < 4.5f; ++step) {
        l = juce::jlimit(0.0f, 1.0f, l + (p.dark ? 0.02f : -0.02f));
        accent = juce::Colour::fromHSL(h, sat, l, 1.0f);
    }
    p.accent = accent;
    p.onAccent = readableOn(accent);
    return p;
}
Palette paletteFor(const GlobalSettings &s, bool systemDark) {
    switch (s.appearance) {
    case Appearance::day: return dayPalette();
    case Appearance::system: return systemDark ? nightPalette() : dayPalette();
    case Appearance::custom: return customPalette(s);
    case Appearance::night: break;
    }
    return nightPalette();
}
const Palette &currentPalette() { return current(); }
void useAppearance(const GlobalSettings &s) {
    chosen() = s;
    use(paletteFor(s, juce::Desktop::getInstance().isDarkModeActive()));
}
void followSystemAppearance() {
    if (chosen().appearance == Appearance::system)
        use(paletteFor(chosen(), juce::Desktop::getInstance().isDarkModeActive()));
}
std::uint64_t appearanceGeneration() { return generation(); }
float contrastRatio(juce::Colour a, juce::Colour b) {
    const auto x = luminance(a), y = luminance(b);
    return (std::max(x, y) + 0.05f) / (std::min(x, y) + 0.05f);
}
void applyPalette(juce::LookAndFeel_V4 &look, const Palette &p) {
    using C = juce::LookAndFeel_V4::ColourScheme;
    look.setColourScheme(C(p.background, p.panel, p.panel, p.line, p.text, p.raised, p.onAccent, p.accent, p.text));
    look.setColour(juce::Slider::rotarySliderFillColourId, p.accent);
    look.setColour(juce::Slider::rotarySliderOutlineColourId, p.line);
    look.setColour(juce::Slider::thumbColourId, p.text);
    look.setColour(juce::Slider::textBoxTextColourId, p.text);
    look.setColour(juce::Slider::textBoxBackgroundColourId, p.field);
    look.setColour(juce::Slider::textBoxOutlineColourId, p.line);
    look.setColour(juce::TextButton::buttonColourId, p.raised);
    look.setColour(juce::TextButton::buttonOnColourId, p.accent);
    look.setColour(juce::TextButton::textColourOffId, p.text);
    look.setColour(juce::TextButton::textColourOnId, p.onAccent);
    look.setColour(juce::ComboBox::backgroundColourId, p.field);
    look.setColour(juce::ComboBox::textColourId, p.text);
    look.setColour(juce::ComboBox::outlineColourId, p.line);
    look.setColour(juce::ComboBox::arrowColourId, p.text);
    look.setColour(juce::TextEditor::backgroundColourId, p.field);
    look.setColour(juce::TextEditor::textColourId, p.text);
    look.setColour(juce::TextEditor::outlineColourId, p.line);
    look.setColour(juce::Label::textColourId, p.text);
    look.setColour(juce::ToggleButton::textColourId, p.text);
    look.setColour(juce::ToggleButton::tickColourId, p.text);
    look.setColour(juce::ToggleButton::tickDisabledColourId, p.line);
    look.setColour(juce::PopupMenu::backgroundColourId, p.panel);
    look.setColour(juce::PopupMenu::textColourId, p.text);
    look.setColour(juce::PopupMenu::highlightedBackgroundColourId, p.accent);
    look.setColour(juce::PopupMenu::highlightedTextColourId, p.onAccent);
    look.setColour(juce::TooltipWindow::backgroundColourId, p.raised);
    look.setColour(juce::TooltipWindow::textColourId, p.text);
    look.setColour(juce::TooltipWindow::outlineColourId, p.line);
    look.setColour(juce::ScrollBar::thumbColourId, p.line);
    // Typing: the caret, the selection and the focused field's outline.
    look.setColour(juce::CaretComponent::caretColourId, p.text);
    look.setColour(juce::TextEditor::highlightColourId, p.accent.withAlpha(.35f));
    look.setColour(juce::TextEditor::highlightedTextColourId, p.text);
    look.setColour(juce::TextEditor::focusedOutlineColourId, p.accent);
    look.setColour(juce::Slider::textBoxHighlightColourId, p.accent.withAlpha(.35f));
}
} // namespace bessel::desktop

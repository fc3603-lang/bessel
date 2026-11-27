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
            // Cool graphite under a sky-cyan accent: the glass blocks read as lit from within.
            juce::Colour(0xff0d1016), juce::Colour(0xff141922), juce::Colour(0xff0a0d12), juce::Colour(0xff1c2230),
            juce::Colour(0xff2e3646), juce::Colour(0xffe8ecf2), juce::Colour(0xff98a2b3),
            juce::Colour(0xff64c8f0), juce::Colour(0xff071018),
            juce::Colour(0xff48505e), juce::Colour(0xffdde2ea),
            juce::Colour(0xfff08080), juce::Colour(0xff8cc872)};
}
Palette dayPalette() {
    return {false,
            // Frosted blue-grey under a deep blue accent.
            juce::Colour(0xffedf0f5), juce::Colour(0xfff5f7fa), juce::Colour(0xffffffff), juce::Colour(0xffffffff),
            juce::Colour(0xffc2cad6), juce::Colour(0xff1a1e25), juce::Colour(0xff566070),
            juce::Colour(0xff0a64b4), juce::Colour(0xffffffff),
            juce::Colour(0xffc8ced8), juce::Colour(0xff3e4552),
            juce::Colour(0xffb3261e), juce::Colour(0xff2f7f3e)};
}
juce::Colour moduleTint(std::string_view typeId, const Palette &p) {
    const auto family = typeId.substr(0, typeId.find('.'));
    // Hue in degrees per family: amps warm, cabinets cool, drives hot, time effects blue to violet.
    struct Hue { std::string_view family; float degrees; };
    static constexpr Hue hues[] = {
        {"head", 38}, {"cab", 188}, {"ir", 188}, {"drive", 18}, {"distortion", 8},
        {"dynamics", 140}, {"volume", 140}, {"eq", 96}, {"filter", 96}, {"modulation", 278},
        {"delay", 214}, {"reverb", 248}, {"pitch", 326}, {"analysis", 168}};
    for (const auto &h : hues)
        if (h.family == family)
            return juce::Colour::fromHSV(h.degrees / 360.0f, p.dark ? .62f : .70f, p.dark ? .86f : .62f, 1.0f);
    // Routing, utility and tool modules: a quiet grey-blue.
    if (family == "routing" || family == "utility" || family == "tool" || family == "stereo")
        return juce::Colour::fromHSV(210.0f / 360.0f, .14f, p.dark ? .66f : .50f, 1.0f);
    return p.accent;
}
namespace {
// A rounded glass surface: base colour, a soft top-to-bottom sheen, a bright upper rim.
void glass(juce::Graphics &g, juce::Rectangle<float> r, juce::Colour base, float radius, bool over, bool down) {
    const auto &p = currentPalette();
    // On a coloured base (a toggled button, a swatch) the sheen stays faint, so its label keeps
    // its contrast; on the plain surface it is the glass's light.
    const bool plain = base == p.raised;
    auto fill = base;
    if (over) fill = fill.brighter(.08f);
    if (down) fill = fill.darker(.12f);
    g.setColour(juce::Colours::black.withAlpha(p.dark ? .28f : .08f));
    g.fillRoundedRectangle(r.translated(0, 1), radius);
    juce::ColourGradient body(fill.brighter(p.dark ? .10f : .02f), r.getX(), r.getY(), fill.darker(p.dark ? .10f : .03f),
                              r.getX(), r.getBottom(), false);
    g.setGradientFill(body);
    g.fillRoundedRectangle(r, radius);
    juce::ColourGradient sheen(juce::Colours::white.withAlpha(plain ? (p.dark ? .10f : .55f) : .10f), r.getX(), r.getY(),
                               juce::Colours::white.withAlpha(0.f), r.getX(), r.getCentreY(), false);
    g.setGradientFill(sheen);
    g.fillRoundedRectangle(r.reduced(1).withHeight(r.getHeight() * .5f), radius - 1);
    juce::ColourGradient rim(juce::Colours::white.withAlpha(p.dark ? .22f : .9f), r.getX(), r.getY(),
                             juce::Colours::white.withAlpha(p.dark ? .04f : .3f), r.getX(), r.getBottom(), false);
    g.setGradientFill(rim);
    g.drawRoundedRectangle(r.reduced(.5f), radius, 1);
    g.setColour(p.line.withAlpha(p.dark ? .6f : .9f));
    g.drawRoundedRectangle(r.expanded(.5f), radius + .5f, .8f);
}
} // namespace
void GlassLook::drawButtonBackground(juce::Graphics &g, juce::Button &button, const juce::Colour &background, bool over,
                                     bool down) {
    const auto &p = currentPalette();
    const auto r = button.getLocalBounds().toFloat().reduced(1.5f);
    // The button's own colour (palette raised / accent, or one a panel set: a footswitch, a
    // swatch, MIDI Learn) under the glass.
    glass(g, r, background, juce::jmin(8.f, r.getHeight() * .35f), over && button.isEnabled(), down);
    if (!button.isEnabled()) {
        g.setColour(p.panel.withAlpha(.45f));
        g.fillRoundedRectangle(r, juce::jmin(8.f, r.getHeight() * .35f));
    }
}
void GlassLook::drawComboBox(juce::Graphics &g, int width, int height, bool down, int, int, int, int, juce::ComboBox &box) {
    const auto &p = currentPalette();
    const auto r = juce::Rectangle<float>(0, 0, static_cast<float>(width), static_cast<float>(height)).reduced(1.5f);
    glass(g, r, p.raised, juce::jmin(8.f, r.getHeight() * .35f), box.isMouseOver(true) && box.isEnabled(), down);
    const auto arrow = juce::Rectangle<float>(r.getRight() - r.getHeight(), r.getY(), r.getHeight(), r.getHeight()).reduced(r.getHeight() * .33f);
    juce::Path chevron;
    chevron.startNewSubPath(arrow.getX(), arrow.getY() + arrow.getHeight() * .3f);
    chevron.lineTo(arrow.getCentreX(), arrow.getBottom() - arrow.getHeight() * .2f);
    chevron.lineTo(arrow.getRight(), arrow.getY() + arrow.getHeight() * .3f);
    g.setColour(box.isEnabled() ? p.text : p.muted);
    g.strokePath(chevron, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
void GlassLook::drawRotarySlider(juce::Graphics &g, int x, int y, int width, int height, float position, float start,
                                 float end, juce::Slider &slider) {
    const auto &p = currentPalette();
    const auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y), static_cast<float>(width),
                                               static_cast<float>(height)).reduced(4);
    const auto radius = juce::jmin(bounds.getWidth(), bounds.getHeight()) * .5f;
    const auto centre = bounds.getCentre();
    const auto angle = start + position * (end - start);
    const auto track = radius - 3;
    juce::Path back;
    back.addCentredArc(centre.x, centre.y, track, track, 0, start, end, true);
    g.setColour(p.line);
    g.strokePath(back, juce::PathStrokeType(4, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    if (slider.isEnabled()) {
        juce::Path value;
        value.addCentredArc(centre.x, centre.y, track, track, 0, start, angle, true);
        g.setColour(p.accent.withAlpha(.25f));
        g.strokePath(value, juce::PathStrokeType(8, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(p.accent);
        g.strokePath(value, juce::PathStrokeType(4, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    // The knob: a glass dome with a pointer.
    const auto dome = radius * .62f;
    const juce::Rectangle<float> body(centre.x - dome, centre.y - dome, dome * 2, dome * 2);
    g.setColour(juce::Colours::black.withAlpha(p.dark ? .35f : .12f));
    g.fillEllipse(body.translated(0, 2));
    juce::ColourGradient fill(p.raised.brighter(p.dark ? .25f : .02f), centre.x - dome * .4f, centre.y - dome * .6f,
                              p.raised.darker(p.dark ? .25f : .08f), centre.x, centre.y + dome, true);
    g.setGradientFill(fill);
    g.fillEllipse(body);
    juce::ColourGradient shine(juce::Colours::white.withAlpha(p.dark ? .22f : .8f), centre.x, body.getY(),
                               juce::Colours::white.withAlpha(0.f), centre.x, centre.y, false);
    g.setGradientFill(shine);
    g.fillEllipse(body.reduced(dome * .2f, 0).withHeight(dome).translated(0, 1));
    g.setColour(juce::Colours::white.withAlpha(p.dark ? .18f : .9f));
    g.drawEllipse(body.reduced(.5f), 1);
    const juce::Point<float> tip(centre.x + std::sin(angle) * dome * .8f, centre.y - std::cos(angle) * dome * .8f);
    const juce::Point<float> from(centre.x + std::sin(angle) * dome * .3f, centre.y - std::cos(angle) * dome * .3f);
    g.setColour(slider.isEnabled() ? p.text : p.muted);
    g.drawLine({from, tip}, 2.2f);
}
void GlassLook::drawTickBox(juce::Graphics &g, juce::Component &, float x, float y, float w, float h, bool ticked,
                            bool enabled, bool over, bool down) {
    const auto &p = currentPalette();
    const juce::Rectangle<float> r(x, y, w, h);
    glass(g, r.reduced(1), ticked ? p.accent : p.raised, 5, over && enabled, down);
    if (ticked) {
        juce::Path tick;
        tick.startNewSubPath(r.getX() + w * .28f, r.getCentreY());
        tick.lineTo(r.getX() + w * .44f, r.getBottom() - h * .3f);
        tick.lineTo(r.getRight() - w * .26f, r.getY() + h * .3f);
        g.setColour(p.onAccent);
        g.strokePath(tick, juce::PathStrokeType(2, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}
void GlassLook::drawLabel(juce::Graphics &g, juce::Label &label) {
    // A slider's value box: a small frosted pill instead of a square field.
    if (dynamic_cast<juce::Slider *>(label.getParentComponent()) != nullptr && !label.isBeingEdited()) {
        const auto &p = currentPalette();
        const auto r = label.getLocalBounds().toFloat().reduced(2, 1);
        g.setColour((p.dark ? juce::Colours::white : juce::Colours::black).withAlpha(p.dark ? .05f : .04f));
        g.fillRoundedRectangle(r, r.getHeight() * .5f);
        g.setColour(p.line.withAlpha(.8f));
        g.drawRoundedRectangle(r, r.getHeight() * .5f, .8f);
        g.setColour(label.findColour(juce::Label::textColourId).withMultipliedAlpha(label.isEnabled() ? 1.f : .5f));
        g.setFont(getLabelFont(label));
        g.drawFittedText(label.getText(), r.toNearestInt(), juce::Justification::centred, 1, 1.f);
        return;
    }
    juce::LookAndFeel_V4::drawLabel(g, label);
}
juce::Colour textOn(juce::Colour c) {
    return contrastRatio(c, juce::Colours::black) >= contrastRatio(c, juce::Colours::white) ? juce::Colours::black
                                                                                                : juce::Colours::white;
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

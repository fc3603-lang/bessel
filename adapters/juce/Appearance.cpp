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
            // Cool graphite under a sky-cyan accent: calm, flat blocks on it.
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
    // Calm colours: every family a muted tone within a narrow band around the accent's hue, so
    // blocks are told apart without a rainbow. Routing and utility modules stay grey.
    struct Hue { std::string_view family; float offset; };
    static constexpr Hue hues[] = {
        {"head", -30}, {"cab", -8}, {"ir", -8}, {"drive", -44}, {"distortion", -44},
        {"dynamics", 20}, {"volume", 20}, {"eq", 10}, {"filter", 10}, {"modulation", 40},
        {"delay", 0}, {"reverb", 30}, {"pitch", 54}, {"analysis", -18}};
    // A grey Custom accent has no hue to follow: a neutral blue then.
    const auto base = p.accent.getSaturation() < .15f ? 210.0f : p.accent.getHue() * 360.0f;
    for (const auto &h : hues)
        if (h.family == family) {
            const auto hue = std::fmod(base + h.offset + 360.0f, 360.0f) / 360.0f;
            return juce::Colour::fromHSV(hue, p.dark ? .36f : .42f, p.dark ? .78f : .60f, 1.0f);
        }
    if (family == "routing" || family == "utility" || family == "tool" || family == "stereo")
        return juce::Colour::fromHSV(base / 360.0f, .08f, p.dark ? .62f : .52f, 1.0f);
    return p.accent;
}
namespace {
// Hover and press eased over a few frames: the amount lives on the component, and the look
// asks for one more repaint until it settles (no timer is kept). A first paint shows the
// settled state.
float eased(juce::Component &c, const char *key, float target) {
    auto &properties = c.getProperties();
    const juce::Identifier id(key);
    const float value = properties.contains(id) ? static_cast<float>(properties[id]) : target;
    const float next = std::abs(target - value) < .03f ? target : value + (target - value) * .35f;
    properties.set(id, next);
    if (next != target)
        juce::Timer::callAfterDelay(16, [safe = juce::Component::SafePointer<juce::Component>(&c)] {
            if (safe) safe->repaint();
        });
    return next;
}
// A flat surface: one fill, a hairline border; hover tints it towards the accent, press darkens it.
void surface(juce::Graphics &g, juce::Rectangle<float> r, juce::Colour base, float radius, float hover, float press,
             bool enabled) {
    const auto &p = currentPalette();
    const bool plain = base == p.raised;
    auto fill = plain ? base.interpolatedWith(p.accent, .12f * hover) : base.brighter(.10f * hover);
    fill = fill.darker(.12f * press);
    if (!enabled) fill = fill.interpolatedWith(p.panel, .5f);
    g.setColour(fill);
    g.fillRoundedRectangle(r, radius);
    g.setColour(plain ? p.line.interpolatedWith(p.accent, .5f * hover) : fill.darker(.15f));
    g.drawRoundedRectangle(r.reduced(.5f), radius, 1);
}
} // namespace
void FlatLook::drawButtonBackground(juce::Graphics &g, juce::Button &button, const juce::Colour &background, bool over,
                                     bool down) {
    // The button's own colour (palette raised / accent, or one a panel set: a footswitch, a
    // swatch, MIDI Learn), flat.
    const auto r = button.getLocalBounds().toFloat().reduced(1.5f);
    const auto hover = eased(button, "flatHover", over && button.isEnabled() ? 1.f : 0.f);
    const auto press = eased(button, "flatPress", down ? 1.f : 0.f);
    surface(g, r.reduced(press), background, juce::jmin(6.f, r.getHeight() * .3f), hover, press, button.isEnabled());
}
void FlatLook::drawComboBox(juce::Graphics &g, int width, int height, bool down, int, int, int, int, juce::ComboBox &box) {
    const auto &p = currentPalette();
    const auto r = juce::Rectangle<float>(0, 0, static_cast<float>(width), static_cast<float>(height)).reduced(1.5f);
    const auto hover = eased(box, "flatHover", box.isMouseOver(true) && box.isEnabled() ? 1.f : 0.f);
    surface(g, r, p.raised, juce::jmin(6.f, r.getHeight() * .3f), hover, down ? 1.f : 0.f, box.isEnabled());
    const auto arrow = juce::Rectangle<float>(r.getRight() - r.getHeight(), r.getY(), r.getHeight(), r.getHeight()).reduced(r.getHeight() * .34f);
    juce::Path chevron;
    chevron.startNewSubPath(arrow.getX(), arrow.getY() + arrow.getHeight() * .3f);
    chevron.lineTo(arrow.getCentreX(), arrow.getBottom() - arrow.getHeight() * .2f);
    chevron.lineTo(arrow.getRight(), arrow.getY() + arrow.getHeight() * .3f);
    g.setColour(box.isEnabled() ? p.text : p.muted);
    g.strokePath(chevron, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
void FlatLook::drawRotarySlider(juce::Graphics &g, int x, int y, int width, int height, float position, float start,
                                 float end, juce::Slider &slider) {
    const auto &p = currentPalette();
    const auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y), static_cast<float>(width),
                                               static_cast<float>(height)).reduced(4);
    const auto radius = juce::jmin(bounds.getWidth(), bounds.getHeight()) * .5f;
    const auto centre = bounds.getCentre();
    const auto angle = start + position * (end - start);
    const auto hover = eased(slider, "flatHover", slider.isMouseOverOrDragging() && slider.isEnabled() ? 1.f : 0.f);
    const auto track = radius - 3;
    const auto stroke = 3.f + .8f * hover;
    juce::Path back;
    back.addCentredArc(centre.x, centre.y, track, track, 0, start, end, true);
    g.setColour(p.line);
    g.strokePath(back, juce::PathStrokeType(stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    if (slider.isEnabled()) {
        juce::Path value;
        value.addCentredArc(centre.x, centre.y, track, track, 0, start, angle, true);
        g.setColour(p.accent);
        g.strokePath(value, juce::PathStrokeType(stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    // A flat disc with a pointer; hover draws its border in the accent.
    const auto disc = radius * (.60f + .03f * hover);
    const juce::Rectangle<float> body(centre.x - disc, centre.y - disc, disc * 2, disc * 2);
    g.setColour(p.raised);
    g.fillEllipse(body);
    g.setColour(p.line.interpolatedWith(p.accent, hover));
    g.drawEllipse(body.reduced(.5f), 1);
    const juce::Point<float> tip(centre.x + std::sin(angle) * disc * .78f, centre.y - std::cos(angle) * disc * .78f);
    const juce::Point<float> from(centre.x + std::sin(angle) * disc * .25f, centre.y - std::cos(angle) * disc * .25f);
    g.setColour(slider.isEnabled() ? p.text : p.muted);
    g.drawLine({from, tip}, 2.f);
}
void FlatLook::drawTickBox(juce::Graphics &g, juce::Component &c, float x, float y, float w, float h, bool ticked,
                            bool enabled, bool over, bool down) {
    const auto &p = currentPalette();
    const juce::Rectangle<float> r(x, y, w, h);
    const auto hover = eased(c, "flatHover", over && enabled ? 1.f : 0.f);
    surface(g, r.reduced(1), ticked ? p.accent : p.raised, 4, hover, down ? 1.f : 0.f, enabled);
    if (ticked) {
        juce::Path tick;
        tick.startNewSubPath(r.getX() + w * .28f, r.getCentreY());
        tick.lineTo(r.getX() + w * .44f, r.getBottom() - h * .3f);
        tick.lineTo(r.getRight() - w * .26f, r.getY() + h * .3f);
        g.setColour(p.onAccent);
        g.strokePath(tick, juce::PathStrokeType(2, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}
void FlatLook::drawLabel(juce::Graphics &g, juce::Label &label) {
    // A slider's value box: a flat pill with a hairline border.
    if (dynamic_cast<juce::Slider *>(label.getParentComponent()) != nullptr && !label.isBeingEdited()) {
        const auto &p = currentPalette();
        const auto r = label.getLocalBounds().toFloat().reduced(2, 1);
        g.setColour(p.line.withAlpha(.9f));
        g.drawRoundedRectangle(r, r.getHeight() * .5f, 1);
        g.setColour(label.findColour(juce::Label::textColourId).withMultipliedAlpha(label.isEnabled() ? 1.f : .5f));
        // The box follows the window's scale (the knob card is laid out in scaled units), so its
        // text does too.
        g.setFont(getLabelFont(label).withHeight(juce::jmax(8.0f, r.getHeight() * .85f)));
        g.drawFittedText(label.getText(), r.toNearestInt(), juce::Justification::centred, 1, .8f);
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

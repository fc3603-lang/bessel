#pragma once

#include "GlobalSetup.hpp"
#include <juce_gui_basics/juce_gui_basics.h>
#include <cstdint>

namespace bessel::desktop {
// The editor's colours by role (Global Setup > Display > Appearance). Message thread only.
struct Palette {
    bool dark{};
    juce::Colour background, // The window.
        panel,               // Panels and the lower half of the editor.
        field,               // Value boxes, text fields.
        raised,              // Buttons.
        line,                // Borders, empty cells, knob tracks.
        text, muted,         // Body text; labels and notes.
        accent, onAccent,    // Selection, meters, wires; text drawn on the accent.
        bypassed, onBypassed,
        danger, ok;          // Errors and "out of tune"; "in tune".
    friend bool operator==(const Palette &, const Palette &) = default;
};
Palette nightPalette();
Palette dayPalette();
// A base (Night or Day) with the user's accent and background tint. The accent's lightness is
// moved until it reads on the panels; the text on it is black or white, whichever reads better.
Palette customPalette(const GlobalSettings &);
Palette paletteFor(const GlobalSettings &, bool systemDark);
// The palette in use: one per process (every window shows the same appearance). The reference
// stays valid; its contents change when useAppearance picks another palette.
const Palette &currentPalette();
// Takes the appearance from these settings (and, for Follow system, the system's setting).
void useAppearance(const GlobalSettings &);
// For Follow system: takes the system's current setting (each window's timer calls it).
void followSystemAppearance();
// Changes each time the palette in use changes (a window repaints when it sees a new value).
std::uint64_t appearanceGeneration();
// The WCAG contrast ratio of two colours (1 to 21).
float contrastRatio(juce::Colour, juce::Colour);
// The look-and-feel's own colours (menus, combo boxes, text fields, toggles) from the palette.
void applyPalette(juce::LookAndFeel_V4 &, const Palette &);
} // namespace bessel::desktop

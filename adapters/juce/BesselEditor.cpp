#include "BesselEditor.hpp"
#include "AssetLibrary.hpp"
#include "LibraryBackup.hpp"
#include "GlobalSetup.hpp"
#include "Appearance.hpp"
#include "bessel/application/graph_edit.hpp"
#include "bessel/modules/effects.hpp"
#include "bessel/modules/cab_models.hpp"
#include <cctype>
#include <regex>
#include <map>
#include <cmath>
#include <vector>

namespace bessel::desktop {
namespace {
// The knob pages of a module: one page when its knobs fit (slots in order, rows of `columns`).
// Otherwise tabs by function: the parameters of one group ("b1_..." a band, "t2_..." a tap,
// "v3_..." a voice; the others together as Main, first) stay together and start on a row with
// room for them, and as many groups as fit go on a tab, named by them ("Band 1-2").
struct KnobPage {
    juce::String name;
    std::vector<const EditorParameter *> slots; // nullptr: an empty slot.
};
// Where knob slot i sits on the knob card (layout units): its caption above, the knob and its
// value below; two rows of eight. The A and M buttons sit at its top right.
juce::Rectangle<int> knobSlot(std::size_t i) {
    return {196 + static_cast<int>(i % 8) * 82, 566 + static_cast<int>(i / 8) * 72, 80, 56};
}
std::vector<KnobPage> knobPages(const std::vector<const EditorParameter *> &all, std::size_t perPage, std::size_t columns) {
    // An amp head's graphic EQ ("geq_<Hz>") and Expert ("ex_") settings: pages of their own after
    // Main, however few the controls.
    const auto pageOf = [](const std::string &id) {
        if (id.rfind("ex_", 0) == 0) return std::string("ex");
        if (id.rfind("geq_", 0) == 0 && id.size() > 4 && std::isdigit(static_cast<unsigned char>(id[4]))) return std::string("geq");
        return std::string{};
    };
    const bool paged = std::any_of(all.begin(), all.end(), [&](const EditorParameter *p) { return !pageOf(p->id).empty(); });
    if (all.size() <= perPage && !paged) return {{{}, all}};
    const auto keyOf = [&](const std::string &id) {
        if (const auto page = pageOf(id); !page.empty()) return page;
        return id.size() > 3 && std::isalpha(static_cast<unsigned char>(id[0])) && std::isdigit(static_cast<unsigned char>(id[1])) && id[2] == '_'
                   ? id.substr(0, 2) : std::string{};
    };
    std::vector<std::pair<std::string, std::vector<const EditorParameter *>>> groups{{std::string{}, {}}};
    for (const auto *p : all) {
        const auto key = keyOf(p->id);
        auto it = std::find_if(groups.begin(), groups.end(), [&](const auto &g) { return g.first == key; });
        if (it == groups.end()) it = groups.insert(groups.end(), {key, {}});
        it->second.push_back(p);
    }
    if (groups.front().second.empty()) groups.erase(groups.begin());
    const auto title = [](const std::string &key) {
        if (key.empty()) return juce::String("Main");
        if (key == "ex") return juce::String("Expert");
        if (key == "geq") return juce::String("GEQ");
        const auto kind = key[0] == 'b' ? juce::String("Band") : key[0] == 't' ? juce::String("Tap") : key[0] == 'v' ? juce::String("Voice")
                                                                                                                    : juce::String(key.substr(0, 1)).toUpperCase();
        return kind + " " + juce::String(key.substr(1));
    };
    std::vector<KnobPage> pages;
    std::vector<juce::String> names;
    std::size_t at = perPage; // Next free slot on the last page (full: a new page).
    const auto finish = [&] {
        if (pages.empty()) return;
        // "Band 1", "Band 2" -> "Band 1-2"; otherwise joined.
        juce::String name;
        for (std::size_t i = 0; i < names.size(); ++i) {
            const auto kind = names[i].upToLastOccurrenceOf(" ", false, false);
            std::size_t j = i;
            while (j + 1 < names.size() && names[j + 1].upToLastOccurrenceOf(" ", false, false) == kind && kind != "Main") ++j;
            name << (name.isEmpty() ? "" : ", ") << names[i] << (j > i ? "-" + names[j].fromLastOccurrenceOf(" ", false, false) : juce::String{});
            i = j;
        }
        pages.back().name = name;
        names.clear();
    };
    for (const auto &[key, members] : groups) {
        if (key == "ex" || key == "geq") at = perPage; // A page of its own.
        for (std::size_t m = 0; m < members.size();) {
            const std::size_t left = members.size() - m;
            // A group starts where its row (or, longer than a row, the page) still has room.
            const std::size_t rowLeft = columns - at % columns;
            if (at < perPage && left <= columns && left > rowLeft) at += rowLeft;
            if (at >= perPage) {
                finish();
                pages.push_back({{}, std::vector<const EditorParameter *>(perPage, nullptr)});
                at = 0;
            }
            if (names.empty() || names.back() != title(key)) names.push_back(title(key));
            while (m < members.size() && at < perPage) pages.back().slots[at++] = members[m++];
        }
    }
    finish();
    return pages;
}
// A catalogue cab: its placement canvas takes the card's first three columns; the knobs fill the
// other five, two rows, a page per microphone ("Mic A": A's voicing, placement and mix, the cuts
// and the Single / Dual switch; "Mic B": B's).
std::vector<KnobPage> cabKnobPages(const std::vector<const EditorParameter *> &all, std::size_t perPage, std::size_t columns) {
    std::vector<KnobPage> pages{{"Mic A", std::vector<const EditorParameter *>(perPage, nullptr)},
                                {"Mic B", std::vector<const EditorParameter *>(perPage, nullptr)}};
    std::array<std::size_t, 2> used{};
    for (const auto *p : all) {
        const bool b = p->id.rfind("mic_b", 0) == 0 || p->id.rfind("b_", 0) == 0;
        auto &at = used[b ? 1 : 0];
        if (at >= 10) continue;
        pages[b ? 1 : 0].slots[(at / 5) * columns + 3 + at % 5] = p;
        ++at;
    }
    return pages;
}
bool isCatalogueCab(const std::string &type) { return findCabModel(type) != nullptr; }
// A Parametric EQ: its curve takes the card's first five columns; a page per band ("Band 1" ...),
// whose Freq, Gain and Q fill the last three columns of the first row, Type, Slope and On those of
// the second. The page shown is the band selected on the curve.
std::vector<KnobPage> peqKnobPages(const std::vector<const EditorParameter *> &all, std::size_t perPage, std::size_t columns) {
    std::vector<KnobPage> pages;
    static constexpr std::array<const char *, 6> order{"freq", "gain", "q", "type", "slope", "on"};
    for (std::size_t b = 0; b < peqBands; ++b) {
        KnobPage page{"Band " + juce::String(static_cast<int>(b) + 1), std::vector<const EditorParameter *>(perPage, nullptr)};
        for (std::size_t i = 0; i < order.size(); ++i) {
            const auto id = "b" + std::to_string(b + 1) + "_" + order[i];
            for (const auto *p : all)
                if (p->id == id) page.slots[(i / 3) * columns + columns - 3 + i % 3] = p;
        }
        pages.push_back(std::move(page));
    }
    return pages;
}
bool isParametricEq(const std::string &type) { return type == "eq.parametric"; }
// Colours by role from the appearance in use (they follow its changes: Global Setup > Display).
const Palette &pal = currentPalette();
const juce::Colour &paper = pal.background, &ink = pal.text, &line = pal.line, &accent = pal.accent;
// Levels are linear gains in the rig and decibels on screen. The bottom of
// the knob is silence.
const double levelFloorDb = -60, levelCeilingDb = 24;
double toDb(float linear) {
    const auto level = std::abs(static_cast<double>(linear));
    return level < 1e-3 ? levelFloorDb : juce::jlimit(levelFloorDb, levelCeilingDb, 20 * std::log10(level));
}
float toLinear(double db) { return db <= levelFloorDb ? 0.f : static_cast<float>(std::pow(10.0, db / 20)); }
juce::String levelText(double db) {
    return db <= levelFloorDb ? juce::String("-inf dB") : juce::String(db, 1) + " dB";
}
juce::String number(float value) { return levelText(toDb(value)); }
bool isLevel(const std::string &id) {
    for (std::int32_t pair = 0; pair < interfacePairs; ++pair)
        if (id == interfaceLevelId(true, pair) || id == interfaceLevelId(false, pair)) return true;
    return false;
}
bool isAmp(const std::string &type) { return type.rfind("amp.", 0) == 0; }
// File-backed impulse responses: the Cab and the IR Player both take a WAV file.
bool isCab(const std::string &type) { return type == "cab.ir" || type == "ir.player"; }
// Stable component IDs: the three original modules keep their established IDs.
juce::String moduleComponentId(const std::string &id) {
    if (id == "g") return "moduleGain";
    if (id == "amp") return "moduleAmp";
    if (id == "cab") return "moduleCab";
    return "module:" + juce::String(id);
}
juce::String moduleCaption(const std::string &type) {
    if (isAmp(type)) return "AMP";
    if (type == "ir.player") return "IR";
    if (isCab(type)) return "CAB";
    for (const auto &effect : bessel::effectTypes())
        if (effect.typeId == type) return juce::String(std::string(effect.caption));
    // "utility.gain" -> GAIN.
    return juce::String(type).fromFirstOccurrenceOf(".", false, false).toUpperCase().substring(0, 6);
}
juce::String moduleTitle(const EditorNode &node) {
    // A shunt is shown as a point on its cable, not as a module.
    return node.typeId == "utility.shunt" ? juce::String("Cable point") : juce::String(editorModuleTitle(node.instanceId, node.typeId));
}
juce::String parameterCaption(const std::string &id) { return editorParameterCaption(id); }
// The 1000 x 760 design scaled evenly into the window and centred: circles stay round at any
// window shape. Everything placed, drawn or hit-tested goes through this.
struct View {
    float scale, x, y;
    juce::Point<float> toScreen(juce::Point<float> p) const { return {x + p.x * scale, y + p.y * scale}; }
    juce::Point<float> toDesign(juce::Point<float> p) const { return {(p.x - x) / scale, (p.y - y) / scale}; }
    juce::Rectangle<int> toScreen(juce::Rectangle<float> r) const {
        return juce::Rectangle<float>(x + r.getX() * scale, y + r.getY() * scale, r.getWidth() * scale, r.getHeight() * scale).toNearestInt();
    }
};
View viewOf(float width, float height) {
    const auto scale = juce::jmax(.01f, juce::jmin(width / 1000.0f, height / 760.0f));
    return {scale, (width - 1000 * scale) / 2, (height - 760 * scale) / 2};
}
// Twelve columns between the IN and OUT markers (the member functions use BesselEditor's own).
constexpr float gridTop = BesselEditor::gridTop, gridStepY = BesselEditor::gridStepY;
// IN n / OUT n beside grid row n - 1; IN1 and OUT1 are the main bus.
constexpr float inputX = 46, outputX = 954;
// Beside the row the rig draws that pair at (EditorState::inputRows / outputRows).
juce::Point<float> markerPoint(const EditorState &state, bool input, std::int32_t pair) {
    const auto row = pair >= 0 && pair < interfacePairs ? (input ? state.inputRows : state.outputRows)[static_cast<std::size_t>(pair)] : 0;
    return {input ? inputX : outputX, gridTop + static_cast<float>(row) * gridStepY};
}
bool atOutputMarker(juce::Point<float> p) { return p.x == outputX; }
struct Marker {
    bool input{};
    std::int32_t pair{};
    const EditorInterface &shown;
    // The endpoint a cable names at this marker (the one to add when absent).
    std::string endpoint() const { return shown.endpointId.empty() ? interfaceEndpointId(input, pair) : shown.endpointId; }
    juce::String title() const { return juce::String(input ? "IN" : "OUT") + juce::String(pair + 1); }
};
// The marker a node (endpoint, adaptor, level trim) or endpoint name stands at.
std::optional<Marker> markerOf(const EditorState &state, const std::string &id) {
    for (std::int32_t pair = 0; pair < interfacePairs; ++pair)
        for (const bool input : {true, false}) {
            const Marker marker{input, pair, (input ? state.inputs : state.outputs)[static_cast<std::size_t>(pair)]};
            const auto &members = marker.shown.members;
            if (id == marker.endpoint() || id == interfaceLevelId(input, pair) ||
                std::find(members.begin(), members.end(), id) != members.end())
                return marker;
        }
    return std::nullopt;
}
juce::String db(float value) {
    return value > 0 ? juce::String(juce::Decibels::gainToDecibels(value), 1) + " dBFS"
                     : juce::String("-inf dBFS");
}
}
BesselEditor::ModuleButton::ModuleButton(BesselEditor &owner, std::string id)
    : juce::Button(juce::String(id)), instanceId(std::move(id)), owner_(owner) {
    setComponentID(moduleComponentId(instanceId));
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(true);
}
void BesselEditor::ModuleButton::mouseDown(const juce::MouseEvent &event) {
    // A context click opens the module menu and is never a click or a drag.
    menuClick_ = event.mods.isPopupMenu();
    // The level trims in the IN / OUT markers are selected, nothing else:
    // no menu, no drag.
    const bool level = isLevel(instanceId);
    if (menuClick_) {
        if (isEnabled() && !level) owner_.showModuleMenu(instanceId);
        else if (isEnabled())
            if (const auto marker = markerOf(owner_.state_, instanceId))
                owner_.showPortMenu(marker->input,
                    (marker->input ? owner_.state_.inputRows : owner_.state_.outputRows)[static_cast<std::size_t>(marker->pair)]);
        return;
    }
    if (isEnabled() && !level) owner_.beginDrag(*this);
    juce::Button::mouseDown(event);
}
void BesselEditor::ModuleButton::mouseDoubleClick(const juce::MouseEvent &event) {
    if (!isEnabled() || event.mods.isPopupMenu() || isLevel(instanceId)) return;
    if (!owner_.isShunt(instanceId)) owner_.toggleBypass(instanceId); // An older rig's cable point has none.
}
void BesselEditor::ModuleButton::mouseDrag(const juce::MouseEvent &event) {
    if (menuClick_) return;
    juce::Button::mouseDrag(event);
    if (event.getDistanceFromDragStart() > 6)
        owner_.dragTo(*this, event.getEventRelativeTo(&owner_).getPosition());
}
void BesselEditor::ModuleButton::mouseUp(const juce::MouseEvent &event) {
    if (menuClick_) return;
    // A drop outside this button is not a click, so selection stays unchanged.
    owner_.endDrag(*this, event.getEventRelativeTo(&owner_).getPosition());
    juce::Button::mouseUp(event);
}
bool BesselEditor::ModuleButton::hitTest(int x, int y) {
    const auto area = getLocalBounds().toFloat().reduced(2);
    if (area.isEmpty()) return false;
    const auto dx = (x - area.getCentreX()) / (area.getWidth() * .5f);
    const auto dy = (y - area.getCentreY()) / (area.getHeight() * .5f);
    return dx * dx + dy * dy <= 1;
}
bool BesselEditor::ModuleButton::keyPressed(const juce::KeyPress &key) {
    // Handle a key routed to this focused component, never a global shortcut
    // shared by all modules (which could activate several or reach transport).
    if (isEnabled() && key.isKeyCode(juce::KeyPress::spaceKey) &&
        !key.getModifiers().isAnyModifierKeyDown()) {
        triggerClick();
        return true;
    }
    return juce::Button::keyPressed(key);
}
bool BesselEditor::ModuleButton::Spring::step(float target, float seconds) {
    // Stiff and slightly underdamped: a quick settle with a small overshoot.
    constexpr float stiffness = 420, damping = 26;
    velocity += (stiffness * (target - value) - damping * velocity) * seconds;
    value += velocity * seconds;
    if (std::abs(target - value) < .002f && std::abs(velocity) < .01f) { value = target; velocity = 0; return false; }
    return true;
}
void BesselEditor::ModuleButton::animateTowards(bool over, bool down) {
    overTarget_ = over;
    downTarget_ = down;
    const auto selectTarget = getToggleState() ? 1.f : 0.f;
    if ((hover_.value != (over ? 1.f : 0.f) || press_.value != (down ? 1.f : 0.f) || select_.value != selectTarget) &&
        !isTimerRunning())
        startTimerHz(60);
}
void BesselEditor::ModuleButton::timerCallback() {
    constexpr float frame = 1.0f / 60;
    bool moving = hover_.step(overTarget_ ? 1.f : 0.f, frame);
    moving = press_.step(downTarget_ ? 1.f : 0.f, frame) || moving;
    moving = select_.step(getToggleState() ? 1.f : 0.f, frame) || moving;
    if (!moving) stopTimer();
    repaint();
}
void BesselEditor::ModuleButton::mouseMove(const juce::MouseEvent &event) { juce::Button::mouseMove(event); }
void BesselEditor::ModuleButton::paintButton(juce::Graphics &g, bool over, bool down) {
    animateTowards(over && isEnabled(), down && isEnabled());
    const auto area = getLocalBounds().toFloat();
    const auto centre = area.getCentre();
    const auto hover = juce::jlimit(0.f, 1.2f, hover_.value), press = juce::jlimit(0.f, 1.2f, press_.value);
    const auto select = juce::jlimit(0.f, 1.2f, select_.value);
    if (owner_.isShunt(instanceId)) {
        // A point on its cable: a "+" slot the cable runs into, where a module can go or a
        // branch can leave or join.
        const auto r = 11.f + 2.f * hover - 1.5f * press;
        const auto slot = juce::Rectangle<float>(r * 2, r * 2).withCentre(centre);
        g.setColour(paper);
        g.fillEllipse(slot);
        g.setColour(accent.withAlpha(isEnabled() ? .55f + .45f * juce::jmin(1.f, hover + select) : .35f));
        g.drawEllipse(slot, 1.5f);
        g.drawLine(centre.x - 4, centre.y, centre.x + 4, centre.y, 1.5f);
        g.drawLine(centre.x, centre.y - 4, centre.x, centre.y + 4, 1.5f);
        if (getToggleState() || hasKeyboardFocus(true)) {
            g.setColour(ink.withAlpha(juce::jmin(1.f, .3f + select)));
            g.drawEllipse(slot.expanded(4), 2.f);
        }
        return;
    }
    // A flat disc in its family's calm colour: hover lifts it a little and tints it, a press
    // presses it in, selection grows a ring around it (springs, as the controls below ease).
    const auto *node = owner_.shownNode(instanceId);
    const bool level = isLevel(instanceId);
    auto tint = level || !node ? accent : moduleTint(node->typeId, pal);
    if (level) // A muted OUT shows it on its disc.
        if (const auto marker = markerOf(owner_.state_, instanceId); marker && !marker->input)
            for (const auto &parameter : marker->shown.parameters)
                if (parameter.id == "mute" && parameter.value != 0) tint = pal.danger;
    if (bypassed) tint = pal.bypassed;
    if (!isEnabled()) tint = tint.interpolatedWith(paper, .45f);
    const auto base = juce::jmin(area.getWidth(), area.getHeight()) * .5f - 6;
    const auto r = base * (1 + .04f * hover - .06f * press);
    const auto disc = juce::Rectangle<float>(r * 2, r * 2).withCentre(centre);
    if (getToggleState() || select > .01f) {
        const auto grow = .4f + .6f * juce::jmin(1.2f, select);
        g.setColour(ink.withAlpha(getToggleState() ? 1.f : juce::jmin(1.f, select)));
        g.drawEllipse(disc.expanded(3.f * grow + 1), 2.f);
    } else if (hasKeyboardFocus(true)) {
        g.setColour(ink.withAlpha(.6f));
        g.drawEllipse(disc.expanded(3), 1.5f);
    }
    g.setColour(tint.brighter(.08f * hover));
    g.fillEllipse(disc);
    g.setColour(tint.darker(.25f));
    g.drawEllipse(disc.reduced(.5f), 1);
    g.setColour(bypassed && isEnabled() ? pal.onBypassed : textOn(tint));
    g.setFont(juce::FontOptions(juce::jlimit(9.f, 12.f, getWidth() * .18f), juce::Font::bold));
    g.drawText(getButtonText(), disc.reduced(3), juce::Justification::centred);
}
BesselEditor::BesselEditor(BesselProcessor &processor)
    : AudioProcessorEditor(processor), processor_(processor) {
    { // The tuner's settings are this user's (Global Setup), the same in every window.
        const auto global = GlobalSetup().read();
        processor_.setTunerReference(global.tunerReference);
        displayScale_ = global.displayScale;
        useAppearance(global);
        shownAppearance_ = global.appearance;
    }
    applyPalette(look_, pal);
    paletteSeen_ = appearanceGeneration();
    setLookAndFeel(&look_);
    // JUCE V2::createSliderTextBox copies explicit slider colours into its Label
    // and TextEditor. Set them on the slider before creating its text box.
    gain_.setColour(juce::Slider::textBoxTextColourId, ink);
    gain_.setColour(juce::Slider::textBoxBackgroundColourId, pal.field);
    gain_.setColour(juce::Slider::textBoxOutlineColourId, line);
    gain_.setComponentID("gain");
    gain_.setName("Level");
    gain_.setRange(levelFloorDb, levelCeilingDb, 0);
    gain_.textFromValueFunction = [](double value) { return levelText(value); };
    gain_.valueFromTextFunction = [](const juce::String &text) {
        return text.trim().startsWithIgnoreCase("-inf") ? levelFloorDb : text.getDoubleValue();
    };
    gain_.setSliderStyle(juce::Slider::RotaryVerticalDrag);
    gain_.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 110, 26);
    gain_.updateText(); // The box was made before the dB text function: show "0.0 dB", not the raw number.
    for (auto *child : gain_.getChildren())
        if (auto *label = dynamic_cast<juce::Label *>(child)) {
            label->setColour(juce::Label::textColourId, ink);
            label->setColour(juce::Label::textWhenEditingColourId, ink);
            label->setColour(juce::TextEditor::textColourId, ink);
            label->setColour(juce::TextEditor::backgroundColourId, pal.field);
        }
    gain_.setDoubleClickReturnValue(true, 0);
    gain_.setTooltip("Level in dB: 0 dB leaves the signal as it is, the bottom is silence. "
                     "Drag, use arrow keys, enter a value or double-click for 0 dB.");
    gain_.onDragStart = [this] {
        if (gain_.isEnabled() && !gesture_ && selected_ == inputLevelId) {
            processor_.getParameters()[0]->beginChangeGesture();
            gesture_ = true;
        }
    };
    gain_.onDragEnd = [this] {
        if (gesture_) {
            processor_.getParameters()[0]->endChangeGesture();
            gesture_ = false;
            refreshFromProcessor();
        }
    };
    gain_.onValueChange = [this] { sendGain(); };
    inspectorTitle_.setComponentID("moduleInspectorTitle");
    // Text only: it spans the inspector header and must not take clicks meant
    // for controls placed on it (the model selector).
    inspectorTitle_.setInterceptsMouseClicks(false, false);
    swapPrev_.setComponentID("swapPrev");
    swapNext_.setComponentID("swapNext");
    swapPrev_.setTooltip("Swap this module with the one before it in the signal path");
    swapNext_.setTooltip("Swap this module with the one after it in the signal path");
    undo_.setComponentID("undo");
    redo_.setComponentID("redo");
    undo_.setTooltip("Undo the last change to the signal routing (Cmd/Ctrl+Z)");
    redo_.setTooltip("Redo the change that was undone (Shift+Cmd/Ctrl+Z)");
    for (std::size_t i = 0; i < scenes_.size(); ++i) {
        auto &button = scenes_[i];
        button.setButtonText(juce::String(static_cast<int>(i) + 1));
        button.setComponentID("scene" + juce::String(static_cast<int>(i) + 1));
        button.setTooltip("Scene " + juce::String(static_cast<int>(i) + 1) +
                          ": its own setting of every switch and knob. Changes belong to the Scene they are made in.");
        button.onClick = [this, i] { requestScene(static_cast<std::uint32_t>(i)); };
        addAndMakeVisible(button);
    }
    undo_.onClick = [this] { requestUndo(false); };
    redo_.onClick = [this] { requestUndo(true); };
    swapPrev_.onClick = [this] { swapSelected(-1); };
    swapNext_.onClick = [this] { swapSelected(1); };
    for (std::size_t m = 0; m < menus_.size(); ++m) {
        menus_[m].setButtonText(menuNames[m]);
        menus_[m].setComponentID("menu" + juce::String(menuNames[m]));
        menus_[m].onClick = [this, m] { showMenu(m); };
        addAndMakeVisible(menus_[m]);
    }
    tap_.setComponentID("tapTempo");
    tap_.setTooltip("Tap the tempo (used while the host sends none)");
    tap_.onClick = [this] { tapTempoAt(juce::Time::getMillisecondCounterHiRes()); };
    tempo_.setComponentID("tempo");
    tempo_.setJustificationType(juce::Justification::centred);
    tempo_.setEditable(true, true, false);
    tempo_.onTextChange = [this] { typeTempo(tempo_.getText()); };
    addAndMakeVisible(tempo_);
    addHere_.setComponentID("addHere");
    addHere_.onClick = [this] { if (selectedCell_ >= 0) showAddMenu(selectedCell_); };
    addChildComponent(addHere_);
    for (std::size_t t = 0; t < knobTabs_.size(); ++t) {
        knobTabs_[t].setComponentID("knobTab" + juce::String(static_cast<int>(t)));
        knobTabs_[t].onClick = [this, t] {
            knobPage_ = t;
            learning_.reset(); // Learn was for a knob of the other tab.
            refreshFromProcessor();
        };
        addChildComponent(knobTabs_[t]);
    }
    midi_.setComponentID("midi");
    midi_.setTooltip("Control Map: the MIDI controls mapped to this rig's knobs");
    midi_.onClick = [this] { toggleMapPanel(); };
    live_.setComponentID("live");
    live_.setTooltip("Live: footswitches, Setlists and Songs, and the Performance page");
    live_.onClick = [this] { toggleLivePanel(); };
    addAndMakeVisible(live_);
    addChildComponent(livePanel_);
    addChildComponent(globalPanel_);
    tuner_.setComponentID("tuner");
    tuner_.onOpen = [this] { showTuner(true); };
    addAndMakeVisible(tuner_);
    tunerMute_.setComponentID("mute");
    tunerMute_.setTooltip("Silence the output (to tune quietly); click again to play");
    tunerMute_.onClick = [this] { setTunerMuted(!tunerMuted_); }; // Shown on / off by refresh.
    tunerOverlay_.setComponentID("tunerOverlay");
    tunerOverlay_.setAlwaysOnTop(true); // Module buttons added later go beneath it.
    addChildComponent(tunerOverlay_);
    addChildComponent(presetBrowser_);
    addChildComponent(savePanel_);
    addChildComponent(mapPanel_);
    presetBrowser_.onClose = [this] { presetBrowser_.setVisible(false); };
    presetBrowser_.onChoose = [this](const PresetRow &row, bool close) { choosePreset(row, close); };
    presetBrowser_.onRowMenu = [this](const PresetRow &row) { presetRowMenu(row); };
    presetBrowser_.onFileMenu = [this] { presetFileMenu(); };
    tunerOverlay_.sync();
    for (std::size_t i = 0; i < auxCount; ++i) {
        aux_[i].setComponentID("auxInput" + juce::String(static_cast<int>(i)));
        aux_[i].setTooltip("Aux / Sidechain input: where this module's second input takes its signal from");
        aux_[i].onChange = [this, i] {
            const auto chosen = aux_[i].getSelectedId();
            if (chosen < 1 || auxPorts_[i].empty()) return;
            const auto &[source, port] = auxSources_[i][static_cast<std::size_t>(chosen - 1)];
            if (!requestAuxInput(selected_, auxPorts_[i], source, port)) refreshFromProcessor();
        };
        addChildComponent(aux_[i]);
    }
    library_.setComponentID("presetLibrary");
    preset_.setComponentID("presetSelector");
    save_.setComponentID("presetSave");
    saveAs_.setComponentID("presetSaveAs");
    presetState_.setComponentID("presetState");
    library_.onClick = [this] { chooseLibrary(); };
    preset_.onClick = [this] { showPresets(); };
    save_.onClick = [this] { savePreset(); };
    saveAs_.onClick = [this] { showSaveAs(); };
    selectAmp_.setComponentID("selectAmp");
    selectCab_.setComponentID("selectCab");
    removeAmp_.setComponentID("removeAmp");
    removeCab_.setComponentID("removeCab");
    selectAmp_.onClick = [this] { chooseAsset(true); };
    selectCab_.onClick = [this] { chooseAsset(false); };
    micB_.setComponentID("micB");
    micB_.onClick = [this] { chooseMicB(); };
    for (std::size_t b = 0; b < looper_.size(); ++b) {
        static constexpr std::array<const char *, 5> ids{"record", "play", "overdub", "undo", "stop"};
        looper_[b].setComponentID(juce::String("looper_") + ids[b]);
        looper_[b].onClick = [this, b] {
            const std::string id = ids[b];
            if (processor_.requestEditorParameter(selected_, id, 1))
                releases_.push_back({selected_, id, processor_.processedBlocks()});
        };
        addChildComponent(looper_[b]);
    }
    for (std::size_t b = 0; b < channels_.size(); ++b) {
        channels_[b].setComponentID("channel_" + juce::String(static_cast<int>(b)));
        channels_[b].setClickingTogglesState(false);
        channels_[b].setTooltip("Select this Channel of the module for the shown Scene");
        channels_[b].onClick = [this, b] {
            if (state_.editToken && processor_.requestEditorChannel(selected_, static_cast<std::uint32_t>(b), *state_.editToken))
                refreshFromProcessor();
        };
        addChildComponent(channels_[b]);
    }
    analyser_.setAlwaysOnTop(true); // Module buttons added later stay beneath it.
    for (std::size_t b = 0; b < toneMatch_.size(); ++b) {
        static constexpr std::array<const char *, 3> ids{"capture_ref", "capture_local", "generate"};
        toneMatch_[b].setComponentID(juce::String("tonematch_") + ids[b]);
        toneMatch_[b].onClick = [this, b] {
            const std::string id = ids[b];
            if (b == 2) {
                assetNote_ = processor_.requestToneMatch(selected_) ? juce::String{} : juce::String(processor_.lastError());
                refreshFromProcessor();
            } else if (processor_.requestEditorParameter(selected_, id, 1))
                releases_.push_back({selected_, id, processor_.processedBlocks()});
        };
        addChildComponent(toneMatch_[b]);
    }
    spectrum_.setComponentID("spectrum");
    spectrum_.setTooltip("Show or hide this analyser's spectrum");
    spectrum_.onClick = [this] {
        analyser_.show(analyser_.shown() == selected_ ? std::string{} : selected_);
        resized();
    };
    addChildComponent(analyser_);
    modelButton_.setComponentID("moduleModelBrowse");
    modelButton_.setTooltip("Choose the model from all of them, a page at a time, with filters and search; "
                            "the new model starts from its own default settings.");
    modelButton_.onClick = [this] {
        if (const auto *node = shownNode(selected_))
        {
            if (shelfKind(*node) >= 0) openShelf(*node);
            else if (const auto *catalogue = modelCatalogueFor(node->typeId)) modelBrowser_.open(*catalogue, node->typeId, modelEditable_);
        }
    };
    addChildComponent(modelButton_);
    kindBox_.setComponentID("moduleKind");
    kindBox_.setTooltip("The kind of this block: another kind replaces the module, which starts from its own "
                        "default settings (Undo brings this one back).");
    kindBox_.onChange = [this] {
        const auto *node = shownNode(selected_);
        const auto place = node ? blockPlaceOf(node->typeId) : BlockPlace{};
        const auto chosen = kindBox_.getSelectedId() - 1;
        if (!place.group || chosen < 0 || chosen == place.kind || chosen >= static_cast<int>(place.group->kinds.size())) return;
        // A refusal says why and the box shows the module as it is (sendGraphEdit, refresh).
        if (const auto *type = kindDefault(place.group->kinds[static_cast<std::size_t>(chosen)]))
            replaceAndSelect(selected_, type->typeId, {});
    };
    addChildComponent(kindBox_);
    addChildComponent(modelBrowser_);
    cabStage_.onChange = [this](const std::string &id, float value) {
        if (!stageTarget_.empty() && stageTarget_ == knobsTarget_) processor_.requestEditorParameter(stageTarget_, id, value);
    };
    cabStage_.onGesture = [this](const std::string &id, bool begin) {
        if (begin) stageTarget_ = knobsTarget_;
        if (!stageTarget_.empty()) processor_.editorParameterGesture(stageTarget_, id, begin);
        if (!begin) stageTarget_.clear();
    };
    addChildComponent(cabStage_);
    peqView_.setComponentID("peqCurve");
    peqView_.bandDefault = [](int band) {
        return EqCurveView::Band{true, 0, 0, peqDefaultHz[static_cast<std::size_t>(band)], 0, 1};
    };
    peqView_.onEdit = [this](int band, const std::string &id, float value) {
        if (!peqTarget_.empty() && peqTarget_ == knobsTarget_)
            processor_.requestEditorParameter(peqTarget_, "b" + std::to_string(band + 1) + "_" + id, value);
    };
    peqView_.onGesture = [this](int band, const std::string &id, bool begin) {
        if (begin && peqGestures_++ == 0) peqTarget_ = knobsTarget_;
        if (!peqTarget_.empty()) processor_.editorParameterGesture(peqTarget_, "b" + std::to_string(band + 1) + "_" + id, begin);
        if (!begin && peqGestures_ > 0 && --peqGestures_ == 0) peqTarget_.clear();
    };
    peqView_.onSelect = [this](int band) {
        knobPage_ = static_cast<std::size_t>(band);
        learning_.reset(); // Learn was for a knob of another band.
        refreshFromProcessor();
    };
    // The spectrum of what the module passes on (its own tap, written by the audio thread).
    peqView_.spectrum = [this](std::vector<float> &left, std::vector<float> &right) {
        return !knobsTarget_.empty() && processor_.readAnalyser(knobsTarget_, left, right, 4096);
    };
    addChildComponent(peqView_);
    addChildComponent(globalEq_);
    addChildComponent(audition_);
    addChildComponent(globalEqCard_);
    for (std::size_t t = 0; t < outputTabs_.size(); ++t) {
        outputTabs_[t].setComponentID(t == 0 ? "outputPresetTab" : "outputGlobalEqTab");
        outputTabs_[t].setTooltip(t == 0 ? "This output's level, Stereo / Mono and Mute: saved with the preset"
                                         : "This machine's Global EQ on this output: not saved with presets or projects");
        outputTabs_[t].onClick = [this, t] { showOutputGlobalEq(t == 1); };
        addChildComponent(outputTabs_[t]);
    }
    port_.setComponentID("interfacePort");
    port_.setTooltip("Which interface this IN / OUT is: the one shown in its row now takes the other's row");
    port_.onChange = [this] {
        const auto marker = markerOf(state_, selected_);
        const auto pair = port_.getSelectedId() - 1;
        if (!marker || pair < 0 || pair == marker->pair) return;
        const auto row = (marker->input ? state_.inputRows : state_.outputRows)[static_cast<std::size_t>(marker->pair)];
        if (!assignPort(marker->input, row, pair)) {
            port_.setSelectedId(marker->pair + 1, juce::dontSendNotification);
            assetNote_ = "Processor busy or rig changed. Try again when ready.";
            repaint();
            return;
        }
        // The row now shows the chosen pair: its level is selected when it has one.
        const auto &chosen = (marker->input ? state_.inputs : state_.outputs)[static_cast<std::size_t>(pair)];
        if (!chosen.levelId.empty()) pendingSelect_ = chosen.levelId;
    };
    addChildComponent(port_);
    bypass_.setComponentID("moduleBypass");
    bypass_.onClick = [this] {
        processor_.requestEditorParameter(selected_, "bypass", bypass_.getToggleState() ? 1.f : 0.f);
        refreshFromProcessor();
    };
    convert_.setComponentID("convertRouting");
    convert_.setTooltip("Save this older routing as tracks: the same sound, one undo step");
    convert_.onClick = [this] { requestGraphEdit(EditorGraphEdit{EditorGraphEdit::Kind::convert, {}, {}, -1, {}, {}}); };
    addChildComponent(convert_);
    convertNote_.setComponentID("convertNote");
    convertNote_.setText("Older routing format: convert it to change the Split / Merge settings", juce::dontSendNotification);
    convertNote_.setJustificationType(juce::Justification::topLeft);
    convertNote_.setMinimumHorizontalScale(1.f);
    addChildComponent(convertNote_);
    removeModule_.setComponentID("removeModule");
    removeModule_.onClick = [this] {
        // A selected Split / Merge: its menu says what happens to the track below.
        if (!shownNode(selected_) && inspected(selected_)) { showJunctionMenu(selected_); return; }
        requestGraphEdit({EditorGraphEdit::Kind::remove, selected_, {}, -1, {}, {}});
    };
    for (std::size_t i = 0; i < knobCount; ++i) {
        auto &knob = knobs_[i];
        knob.setSliderStyle(juce::Slider::RotaryVerticalDrag);
        knob.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 78, 16);
        knob.setColour(juce::Slider::textBoxTextColourId, ink);
        knob.setColour(juce::Slider::textBoxBackgroundColourId, pal.field);
        knob.setColour(juce::Slider::textBoxOutlineColourId, line);
        knob.onValueChange = [this, i] {
            // Sent as a request; the shown value follows the processor readback.
            if (!knobIds_[i].empty())
                processor_.requestEditorParameter(knobsTarget_, knobIds_[i],
                                                  static_cast<float>(knobs_[i].getValue()));
        };
        // The gesture ends on what it began on, even if the knob was given another parameter
        // meanwhile (a program change, a Scene, undo): the host must not be left with it open.
        knob.onDragStart = [this, i] {
            knobGestures_[i] = {knobsTarget_, knobIds_[i]};
            if (!knobIds_[i].empty()) processor_.editorParameterGesture(knobsTarget_, knobIds_[i], true);
        };
        knob.onDragEnd = [this, i] {
            const auto [target, id] = std::exchange(knobGestures_[i], {});
            if (!id.empty()) processor_.editorParameterGesture(target, id, false);
        };
        addChildComponent(knob);
        auto &automate = automate_[i];
        automate.onClick = [this, i] {
            if (knobIds_[i].empty()) return;
            processor_.requestEditorAutomation(knobsTarget_, knobIds_[i], !automate_[i].getToggleState());
            refreshFromProcessor();
        };
        addChildComponent(automate);
        auto &learn = learn_[i];
        learn.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff7a5a2f));
        learn.setColour(juce::TextButton::textColourOnId, juce::Colour(0xffffffff));
        learn.onClick = [this, i] { learnClicked(i); };
        addChildComponent(learn);
    }
    addChildComponent(bypass_);
    addChildComponent(removeModule_);
    removeAmp_.onClick = [this] { removeModule(true); };
    removeCab_.onClick = [this] { removeModule(false); };
    ampFile_.setComponentID("ampFile");
    cabFile_.setComponentID("cabFile");
    assetState_.setComponentID("assetState");
    for (auto *component : std::initializer_list<juce::Component *>{
             &gain_, &tap_, &tunerMute_, &midi_, &save_, &saveAs_,
             &stateLabel_, &meterIn_, &meterOut_, &setupNote_,
             &selectAmp_, &selectCab_, &removeAmp_, &removeCab_, &micB_, &spectrum_, &ampFile_, &cabFile_, &assetState_,
             &library_, &preset_, &presetState_, &inspectorTitle_, &swapPrev_, &swapNext_,
             &undo_, &redo_})
        addAndMakeVisible(component);
    for (auto *label : {&stateLabel_, &meterIn_, &meterOut_, &setupNote_, &ampFile_, &cabFile_, &assetState_, &presetState_}) {
        label->setFont(juce::FontOptions(13.0f));
    }
    presetState_.setFont(juce::FontOptions(11.0f));
    meterIn_.setFont(juce::FontOptions(11.0f));
    meterOut_.setFont(juce::FontOptions(11.0f));
    inspectorTitle_.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    stateLabel_.setComponentID("gainState");
    meterIn_.setComponentID("inputMeter");
    meterOut_.setComponentID("outputMeter");
    setupNote_.setColour(juce::Label::backgroundColourId, pal.field);
    setupNote_.setVisible(false);
    setResizable(true, true);
    setResizeLimits(600, 600, 1800, 1300);
    setSize(1000 * displayScale_ / 100, 760 * displayScale_ / 100); // Global Setup > Display.
    // An existing snapshot has no timestamp. Only a block observed advancing
    // during this editor's lifetime can establish a fresh meter reading.
    lastSequence_ = processor_.readMeters().sequence;
    state_.contended = true; // Nothing read yet: show the first reading, busy or not.
    rememberedLibrary_ = AssetLibrary().presetLibrary();
    refreshFromProcessor();
    startTimerHz(30);
}
BesselEditor::~BesselEditor() {
    closing_ = true;
    stopTimer();
    // No host gesture outlives the window: drags in progress end, then whatever else is open.
    cabStage_.cancelDrag();
    peqView_.cancelDrag();
    globalEq_.cancelDrag();
    globalEqCard_.cancelDrag();
    processor_.editorParameterGesture({}, {}, false);
    sendReleases(true); // A button pressed just before closing is not left held.
    processor_.setTunerMuted(false); // A closed window never leaves the output muted.
    if (audition_.isVisible()) audition_.close(); // Stops the DI and puts the rig from before A/B back.
    chooser_.reset();
    savePanel_.close(false);
    saveForm_.reset();
    if (gesture_) processor_.getParameters()[0]->endChangeGesture();
    setLookAndFeel(nullptr);
}
void BesselEditor::setGlobalSetupCallback(std::function<void()> callback) {
    setupCallback_ = std::move(callback);
}
void BesselEditor::requestAssets(std::string amp, std::string cab) {
    const auto current = processor_.readEditorState();
    if (!current.assetEditingAvailable || chooserActive_ || presetDialogOpen_) {
        assetNote_ = "Processor busy or rig changed. Try again when ready.";
    } else {
        assetNote_ = processor_.requestEditorAssets(std::move(amp), std::move(cab))
            ? juce::String{} : juce::String("Asset request was not accepted. Current chain preserved.");
    }
    refreshFromProcessor();
}
void BesselEditor::chooseAsset(bool amp) {
    const auto current = processor_.readEditorState();
    if (chooserActive_ || presetDialogOpen_ || !current.assetEditingAvailable || (amp && !current.namAvailable)) return;
    // The selected NAM / Cab module gets the file and keeps its identity;
    // with none selected the top-bar button adds the rig's own one.
    const auto *selected = shownNode(selected_);
    const bool onModule = selected && (amp ? isAmp(selected->typeId) : isCab(selected->typeId));
    const auto id = onModule ? selected_ : std::string{};
    const auto path = onModule ? selected->assetPath : amp ? current.ampPath : current.cabPath;
    // The rig as shown when the menu opened: a restore or preset load while
    // it (or the file dialog) is open makes the pick go nowhere.
    const auto token = current.editToken;
    pickAsset(amp, amp ? selectAmp_ : selectCab_, path,
        [safe = juce::Component::SafePointer<BesselEditor>(this), amp, id, token](std::string file) {
            if (!safe) return;
            const auto now = safe->processor_.readEditorState();
            if (!id.empty()) {
                const bool accepted = token && safe->processor_.requestEditorModuleAsset(id, file, *token);
                safe->assetNote_ = accepted ? juce::String{} : juce::String("Processor busy or rig changed. Try again when ready.");
                safe->refreshFromProcessor();
            } else {
                safe->requestAssets(amp ? file : now.ampPath, amp ? now.cabPath : file);
            }
        });
}
// A pressed button's release, once the processor has run a block since the press (the press
// and its release must not reach the engine together, or the press is lost). One the
// processor cannot take now stays for the next refresh; closing the editor sends them all.
void BesselEditor::sendReleases(bool now) {
    std::erase_if(releases_, [&](const Release &r) {
        if (!now && processor_.processedBlocks() < r.pressedAt + 2) return false;
        // Sent, or its module is gone: done.
        return processor_.requestEditorParameter(r.module, r.button, 0) || now || !shownNode(r.module);
    });
}
AnalyserSettings BesselEditor::analyserSettings() const {
    AnalyserSettings settings;
    const auto *node = shownNode(analyser_.shown());
    if (!node) return settings;
    for (const auto &p : node->parameters) {
        if (p.id == "channel") settings.channel = static_cast<int>(p.value);
        else if (p.id == "axis") settings.linear = p.value != 0;
        else if (p.id == "floor") settings.floorDb = p.value;
        else if (p.id == "average") settings.averageMs = p.value;
        else if (p.id == "hold") settings.hold = static_cast<int>(p.value);
    }
    return settings;
}
void BesselEditor::chooseMicB() {
    const auto current = processor_.readEditorState();
    const auto *selected = shownNode(selected_);
    if (chooserActive_ || presetDialogOpen_ || !current.assetEditingAvailable || !selected || selected->typeId != "cab.ir") return;
    const auto id = selected_;
    const auto token = current.editToken;
    pickAsset(false, micB_, selected->assetPathB,
        [safe = juce::Component::SafePointer<BesselEditor>(this), id, token](std::string file) {
            if (!safe) return;
            const bool accepted = token && safe->processor_.requestEditorModuleAsset(id, file, *token, true);
            safe->assetNote_ = accepted ? juce::String{} : juce::String("Processor busy or rig changed. Try again when ready.");
            safe->refreshFromProcessor();
        }, true);
}
void BesselEditor::pickAsset(bool amp, juce::Component &near, const std::string &current,
                             std::function<void(std::string)> then, bool allowNone) {
    if (chooserActive_ || presetDialogOpen_) return;
    const auto kind = amp ? AssetLibrary::Kind::nam : AssetLibrary::Kind::ir;
    AssetLibrary library;
    const auto entries = library.entries(kind);
    const int addItem = AssetLibrary::capacity + 1, removeItem = AssetLibrary::capacity + 2,
              noneItem = AssetLibrary::capacity + 3;
    juce::PopupMenu menu;
    menu.addSectionHeader(amp ? "NAM library" : "IR library");
    if (entries.empty()) menu.addItem(-1, "Empty: add a file below", false);
    std::optional<int> currentNumber;
    for (const auto &entry : entries) {
        const bool here = juce::File(entry.path) == juce::File(juce::String(current)) && !current.empty();
        if (here) currentNumber = entry.number;
        menu.addItem(entry.number, juce::String(entry.number).paddedLeft('0', 3) + "  " + entry.name +
                                       (entry.exists() ? "" : "  (file missing)"),
                     entry.exists(), here);
    }
    menu.addSeparator();
    menu.addItem(addItem, amp ? "Add a NAM file to the library..." : "Add an IR file to the library...");
    if (currentNumber) menu.addItem(removeItem, "Remove " + juce::String(*currentNumber).paddedLeft('0', 3) + " from the library");
    if (allowNone && !current.empty()) menu.addItem(noneItem, "No microphone B");
    // The file dialog opens where the current file is.
    const auto start = current.empty() || !juce::File::isAbsolutePath(juce::String(current))
        ? juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
        : juce::File(juce::String(current)).getParentDirectory();
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&near),
        [safe = juce::Component::SafePointer<BesselEditor>(this), amp, kind, entries, currentNumber, start,
         then = std::move(then)](int result) mutable {
            if (!safe || safe->closing_ || result < 1) return;
            if (result == noneItem) { then(""); return; }
            if (result == removeItem) {
                // Only the list entry goes: the file and the rigs using it stay.
                AssetLibrary().remove(kind, *currentNumber);
                return;
            }
            if (result != addItem) {
                for (const auto &entry : entries)
                    if (entry.number == result) then(entry.path.toStdString());
                return;
            }
            safe->chooser_ = std::make_unique<juce::FileChooser>(amp ? "Add a NAM file to the library" : "Add an IR file to the library",
                start, amp ? "*.nam" : "*.wav");
            safe->chooserActive_ = true;
            safe->refreshFromProcessor();
            safe->chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                [safe, kind, then = std::move(then)](const juce::FileChooser &chooser) {
                    if (!safe || safe->closing_) return;
                    safe->chooserActive_ = false;
                    const auto file = chooser.getResult();
                    if (file.getFullPathName().isEmpty()) { safe->refreshFromProcessor(); return; }
                    const bool kept = AssetLibrary().store(kind, file).has_value();
                    then(file.getFullPathName().toStdString());
                    if (safe && !kept) {
                        safe->assetNote_ = "The file is used, but the library could not keep it (full, unreadable or not writable).";
                        safe->refreshFromProcessor();
                    }
                });
        });
}
void BesselEditor::chooseLibrary() {
    // What is shown decides (a busy moment must not turn the click into
    // nothing); the processor refuses a request it cannot take now.
    const auto &current = state_;
    if (chooserActive_ || presetDialogOpen_) return;
    const auto initial = current.bankRoot.empty()
        ? juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
        : juce::File(juce::String(current.bankRoot));
    chooser_ = std::make_unique<juce::FileChooser>("Choose a BESSEL preset library folder", initial);
    chooserActive_ = true;
    refreshFromProcessor();
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
        [safe = juce::Component::SafePointer<BesselEditor>(this)](const juce::FileChooser &chooser) {
            if (!safe || safe->closing_) return;
            const auto root = chooser.getResult().getFullPathName();
            safe->chooserActive_ = false;
            if (root.isNotEmpty()) safe->openLibrary(root);
            safe->refreshFromProcessor();
        });
}
bool BesselEditor::openLibrary(const juce::String &root) {
    libraryReopened_ = true; // A choice made here wins over the remembered one.
    const bool accepted = processor_.requestEditorBank(root.toStdString());
    if (accepted) chosenLibrary_ = root;
    presetNote_ = accepted ? juce::String{} : juce::String("Library request was not accepted. Try again when ready.");
    return accepted;
}
void BesselEditor::showPresets() {
    const auto &current = state_; // As shown; see chooseLibrary.
    if (chooserActive_ || presetDialogOpen_) return;
    if (!current.bank) { chooseLibrary(); return; }
    junctionDrag_.reset();
    favorites_ = AssetLibrary().favorites(juce::String(current.bankRoot));
    favoritesRoot_ = current.bankRoot;
    presetChosen_.reset();
    presetRowsFrom_ = {};
    fillPresetBrowser();
    presetBrowser_.setVisible(true);
    presetBrowser_.toFront(true);
}
TagMask BesselEditor::tagsOf(std::uint32_t slot) const {
    return state_.presetTags && slot < presetBankSlotCount ? state_.presetTags->slots[slot] : TagMask{};
}
void BesselEditor::fillPresetBrowser() {
    // Rebuilt only when what it shows changed (refresh runs ten times a second).
    if (favoritesRoot_ != state_.bankRoot) { // Another library: its favourites.
        favoritesRoot_ = state_.bankRoot;
        favorites_ = AssetLibrary().favorites(juce::String(state_.bankRoot));
    }
    decltype(presetRowsFrom_) from{state_.bank.get(), state_.presetTags.get(), state_.activePresetSlot, favorites_};
    if (from != presetRowsFrom_) {
        presetRowsFrom_ = from;
        std::vector<PresetRow> rows; // The factory library ships empty for now (12-08).
        for (std::uint32_t slot = 0; state_.bank && slot < presetBankSlotCount; ++slot) {
            const auto &entry = state_.bank->slots[slot];
            rows.push_back({false, slot, entry ? juce::String(entry->name) : juce::String(), entry ? tagsOf(slot) : TagMask{},
                            std::find(favorites_.begin(), favorites_.end(), slot) != favorites_.end()});
        }
        presetBrowser_.setRows(std::move(rows), state_.activePresetSlot);
    }
    const auto status = presetNote_.isNotEmpty() ? presetNote_ : juce::String(state_.presetStatus);
    presetBrowser_.setNote(state_.presetTagsError.empty() ? status : status + "  " + juce::String(state_.presetTagsError));
}
void BesselEditor::choosePreset(const PresetRow &row, bool close) {
    const auto &bank = state_.bank;
    // A question waiting for this click: the rest of a double click only marks it to close after.
    if (waitingChoice_) {
        if (close && waitingChoice_->slot == row.slot && !row.factory) waitingChoice_->close = true;
        return;
    }
    if (row.factory || !bank || row.slot >= presetBankSlotCount || !bank->slots[row.slot]) return;
    // The preset this click (or the one before, of a double click) loaded, or the one playing:
    // not loaded again (edits would go); a double click only closes.
    const bool playing = state_.activePresetSlot == row.slot && state_.activePresetToken == bank->slots[row.slot]->token;
    if (presetChosen_ == row.slot || playing) {
        if (close) presetBrowser_.setVisible(false);
        return;
    }
    const auto token = bank->slots[row.slot]->token;
    if (chooserActive_ || presetDialogOpen_) return;
    // Asked only of a settled sound that differs. Not settled (a load still applying, a busy
    // processor): the load itself is refused as busy; a rig that cannot be saved: nothing to save.
    if (processor_.editorSoundEdited() != true) { loadChosen(row.slot, token, close); return; }
    waitingChoice_ = WaitingChoice{row.slot, token, state_.bankRoot, close, false};
    presetDialogOpen_ = true;
    const auto current = state_.activePresetSlot
        ? juce::String(*state_.activePresetSlot + 1).paddedLeft('0', 3) + " " + juce::String(state_.activePresetName)
        : juce::String("The current sound");
    presetBrowser_.askUnsaved(current + " has unsaved changes. Save them before loading " +
                                  juce::String(row.slot + 1).paddedLeft('0', 3) + " " + row.name + "?",
        [safe = juce::Component::SafePointer<BesselEditor>(this)](PresetBrowser::Unsaved answer) {
            if (!safe || safe->closing_ || !safe->waitingChoice_) return;
            safe->presetDialogOpen_ = false;
            using Unsaved = PresetBrowser::Unsaved;
            if (answer == Unsaved::cancel) {
                safe->waitingChoice_.reset();
            } else if (answer == Unsaved::discard) {
                const auto chosen = *std::exchange(safe->waitingChoice_, std::nullopt);
                safe->loadChosen(chosen.slot, chosen.token, chosen.close);
                return;
            } else {
                safe->waitingChoice_->saving = true;
                safe->savePreset(); // Save, or Save As for a sound with no position yet.
            }
            safe->refreshFromProcessor();
        });
    refreshFromProcessor();
}
void BesselEditor::loadChosen(std::uint32_t slot, PresetSlotToken token, bool close) {
    std::string why;
    if (processor_.requestEditorLoadPreset(slot, std::move(token), &why)) {
        presetChosen_ = slot;
        presetNote_ = {};
        if (close) presetBrowser_.setVisible(false);
    } else {
        presetChosen_.reset();
        presetNote_ = "Preset not loaded: " + juce::String(why); // The current sound stays.
    }
    refreshFromProcessor();
}
void BesselEditor::settleWaitingChoice() {
    // Saving: once the save (or the Save As form) is done, load if the edits are saved now.
    if (!waitingChoice_ || !waitingChoice_->saving) return;
    if (!presetBrowser_.isVisible() || state_.bankRoot != waitingChoice_->root) { waitingChoice_.reset(); return; }
    if (presetDialogOpen_ || chooserActive_ || state_.editorBusy || state_.pending) return;
    const auto chosen = *std::exchange(waitingChoice_, std::nullopt);
    if (processor_.editorSoundEdited() != false) {
        presetNote_ = "Not loaded: the changes were not saved." + (presetNote_.isEmpty() ? juce::String{} : " " + presetNote_);
        return;
    }
    loadChosen(chosen.slot, chosen.token, chosen.close);
}
void BesselEditor::toggleFavorite(std::uint32_t slot) {
    const bool on = std::find(favorites_.begin(), favorites_.end(), slot) == favorites_.end();
    if (!AssetLibrary().setFavorite(juce::String(state_.bankRoot), slot, on)) presetNote_ = "Favourites could not be saved";
    favorites_ = AssetLibrary().favorites(juce::String(state_.bankRoot));
    refreshFromProcessor();
}
void BesselEditor::presetRowMenu(const PresetRow &row) {
    if (row.factory || chooserActive_ || presetDialogOpen_) return;
    const auto number = juce::String(row.slot + 1).paddedLeft('0', 3);
    juce::PopupMenu menu; // Flat: headings and ticks, no submenus.
    if (row.empty()) {
        menu.addItem(1, "New blank preset at " + number);
        menu.addItem(2, "Save the current sound to " + number + "...");
        menu.addItem(3, "Import preset to " + number + "...");
    } else {
        menu.addItem(10, "Favorite", true, row.favorite);
        int bit = 0;
        for (const auto &group : presetTagGroups()) {
            menu.addSectionHeader(juce::String(std::string(group.name)));
            for (std::size_t i = 0; i < group.tags.size(); ++i, ++bit)
                menu.addItem(100 + bit, juce::String(std::string(group.tags[i])), true, (row.tags >> bit) & 1u);
        }
        menu.addSeparator();
        menu.addItem(11, "Rename...");
        menu.addItem(12, "Export preset...");
    }
    menu.showMenuAsync(juce::PopupMenu::Options(),
        [safe = juce::Component::SafePointer<BesselEditor>(this), row, root = state_.bankRoot](int result) {
            if (!safe || safe->closing_ || result == 0) return;
            if (safe->state_.bankRoot != root) {
                safe->presetNote_ = "Library changed. Open the preset list again.";
                safe->refreshFromProcessor();
                return;
            }
            if (result == 1 || result == 2) {
                // As the empty position's own menu: a blank preset there, or the sound saved there.
                if (result == 2) { safe->showSaveAs(row.slot); return; }
                std::string why;
                if (safe->processor_.requestEditorBlankRig(&why)) {
                    safe->blankSlot_ = row.slot;
                    safe->blankRoot_ = root;
                    safe->presetNote_ = {};
                } else safe->presetNote_ = "Blank preset not opened: " + juce::String(why);
            } else if (result == 3) safe->importPresetFile(row.slot);
            else if (result == 10) safe->toggleFavorite(row.slot);
            else if (result == 11) safe->renamePreset(row.slot);
            else if (result == 12) safe->exportPresetFile(row.slot);
            else if (result >= 100 && result < 100 + presetTagCount()) {
                std::string why;
                const auto bit = TagMask{1} << (result - 100); // Only this one: another window's stay.
                const auto mask = (row.tags & bit) ? TagMask{} : bit;
                safe->presetNote_ = safe->processor_.requestEditorPresetTags(row.slot, mask, bit, &why)
                    ? juce::String{} : "Tags not saved: " + juce::String(why);
            }
            safe->refreshFromProcessor();
        });
}
void BesselEditor::presetFileMenu() {
    if (chooserActive_ || presetDialogOpen_) return;
    const auto chosen = presetBrowser_.selected();
    const bool emptyUser = chosen && !chosen->factory && chosen->empty();
    const bool savedUser = chosen && !chosen->factory && !chosen->empty();
    juce::PopupMenu menu;
    menu.addItem(1, "Import library...");
    menu.addItem(2, "Export library...", state_.bank != nullptr);
    menu.addSeparator();
    menu.addItem(3, "Import preset..." + (emptyUser ? juce::String{} : juce::String("  (select an empty position)")), emptyUser);
    menu.addItem(4, "Export preset...", savedUser);
    menu.addItem(5, "Rename...", savedUser);
    menu.showMenuAsync(juce::PopupMenu::Options(),
        [safe = juce::Component::SafePointer<BesselEditor>(this), slot = chosen ? chosen->slot : 0u](int result) {
            if (!safe || safe->closing_ || result == 0) return;
            switch (result) {
            case 1: safe->chooseLibrary(); break;
            case 2: safe->exportLibrary(); break;
            case 3: safe->importPresetFile(slot); break;
            case 4: safe->exportPresetFile(slot); break;
            case 5: safe->renamePreset(slot); break;
            default: break;
            }
        });
}
void BesselEditor::chooseFile(const juce::String &title, const juce::File &initial, int flags, const juce::String &patterns,
                              std::function<void(const juce::File &)> then) {
    if (chooserActive_ || presetDialogOpen_) return;
    chooser_ = std::make_unique<juce::FileChooser>(title, initial, patterns);
    chooserActive_ = true;
    refreshFromProcessor();
    chooser_->launchAsync(flags, [safe = juce::Component::SafePointer<BesselEditor>(this), then = std::move(then)](const juce::FileChooser &c) {
        if (!safe || safe->closing_) return;
        safe->chooserActive_ = false;
        const auto file = c.getResult();
        if (file != juce::File()) then(file);
        safe->refreshFromProcessor();
    });
}
void BesselEditor::exportLibrary() {
    if (!state_.bank) return;
    const auto root = state_.bankRoot;
    chooseFile("Export the preset library", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                                                .getChildFile("BESSEL Library.besselbackup"),
               juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles, "*.besselbackup",
               [this, root](const juce::File &chosen) {
                   // The same backup as the Live window's (presets, their tags, Songs and layouts,
                   // Global Setup).
                   const auto destination = chosen.withFileExtension(".besselbackup");
                   if (destination.exists()) {
                       presetNote_ = destination.getFileName() + " exists already: choose a new name";
                       return;
                   }
                   const auto report = writeBackup(root, GlobalSetup().file(), destination, BackupChoice{});
                   presetNote_ = "Exported " + juce::String(static_cast<int>(report.done.size())) + " items to " +
                                 destination.getFileName() +
                                 (report.failed.empty() ? juce::String{} : "; failed: " + juce::String(report.failed.front()));
               });
}
void BesselEditor::importPresetFile(std::uint32_t slot) {
    if (!state_.bank || slot >= presetBankSlotCount || state_.bank->slots[slot]) {
        presetNote_ = "Select an empty position to import a preset into";
        refreshFromProcessor();
        return;
    }
    const auto root = state_.bankRoot;
    chooseFile("Import a preset", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
               juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
               juce::String("*") + presetFileExtension, [this, slot, root](const juce::File &file) {
                   std::string why;
                   auto contents = readPresetFile(file, &why);
                   if (!contents) { presetNote_ = "Not imported: " + juce::String(why); return; }
                   if (state_.bankRoot != root || !state_.bank || state_.bank->slots[slot]) {
                       presetNote_ = "Not imported: the position is no longer empty";
                       return;
                   }
                   presetNote_ = processor_.requestEditorStorePreset(slot, contents->name, {}, std::move(contents->preset),
                                                                     contents->tags, &why)
                       ? juce::String{} : "Not imported: " + juce::String(why);
               });
}
void BesselEditor::exportPresetFile(std::uint32_t slot) {
    if (!state_.bank || slot >= presetBankSlotCount || !state_.bank->slots[slot]) return;
    const auto root = state_.bankRoot;
    const auto entry = *state_.bank->slots[slot];
    const auto tags = tagsOf(slot);
    const auto name = juce::File::createLegalFileName(juce::String(slot + 1).paddedLeft('0', 3) + " " + juce::String(entry.name));
    chooseFile("Export the preset", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(name + presetFileExtension),
               juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
               juce::String("*") + presetFileExtension, [this, slot, root, entry, tags](const juce::File &chosen) {
                   // The preset as the library holds it (not the sound now).
                   auto loaded = PresetBank(std::filesystem::path(root)).readSlot(slot, entry.token);
                   std::string why = loaded || loaded.diagnostics.empty() ? std::string{} : loaded.diagnostics.front().message;
                   const auto file = chosen.withFileExtension(presetFileExtension);
                   const bool ok = loaded && writePresetFile(file, {entry.name, tags, std::move(loaded.value->preset)}, &why);
                   presetNote_ = ok ? "Exported " + file.getFileName() : "Not exported: " + juce::String(why);
               });
}
void BesselEditor::renamePreset(std::uint32_t slot) {
    const auto current = processor_.readEditorState();
    if (chooserActive_ || presetDialogOpen_ || !current.bank || slot >= presetBankSlotCount || !current.bank->slots[slot]) return;
    const auto entry = *current.bank->slots[slot];
    savePanel_.close(false);
    saveForm_ = std::make_unique<PresetSaveForm>(current.bank, juce::String(entry.name), slot, tagsOf(slot), true);
    presetDialogOpen_ = true;
    savePanel_.show(*saveForm_, [safe = juce::Component::SafePointer<BesselEditor>(this), slot, entry,
                                 root = current.bankRoot, initialTags = tagsOf(slot)](bool save) {
        if (!safe || safe->closing_) return;
        safe->presetDialogOpen_ = false;
        if (save && safe->saveForm_) {
            std::string why;
            const auto now = safe->processor_.readEditorState();
            if (now.bankRoot != root || !now.bank || !now.bank->slots[slot] || now.bank->slots[slot]->token != entry.token)
                safe->presetNote_ = "The preset changed meanwhile. Rename it again.";
            else
                safe->presetNote_ = safe->processor_.requestEditorStorePreset(slot, safe->saveForm_->presetName().toStdString(),
                                                                              entry.token, std::nullopt, safe->saveForm_->tags(), &why,
                                                                              safe->saveForm_->tags() ^ initialTags)
                    ? juce::String{} : "Not renamed: " + juce::String(why);
        }
        safe->refreshFromProcessor();
    }, "Rename Preset " + juce::String(slot + 1).paddedLeft('0', 3));
    refreshFromProcessor();
}
void BesselEditor::savePreset() {
    const auto current = processor_.readEditorState();
    // A blank preset opened at an empty position is saved there.
    if (!current.activePresetSlot && blankSlot_) { showSaveAs(*blankSlot_); return; }
    if (!current.activePresetSlot) { showSaveAs(); return; }
    presetNote_ = processor_.requestEditorSavePreset(*current.activePresetSlot,
        current.activePresetName, current.activePresetToken, true)
        ? juce::String{} : juce::String("Save was not accepted. Wait until the current sound is ready.");
    refreshFromProcessor();
}
void BesselEditor::showSaveAs(std::optional<std::uint32_t> selected) {
    const auto current = processor_.readEditorState();
    if (chooserActive_ || presetDialogOpen_ || current.editorBusy || current.pending || !current.bank) return;
    auto snapshot = processor_.captureEditorPresetSaveSnapshot();
    if (!snapshot) {
        presetNote_ = snapshot.diagnostics.empty() ? "Current sound is not ready to save."
            : juce::String(snapshot.diagnostics.front().message);
        refreshFromProcessor();
        return;
    }
    if (!selected) {
        selected = current.activePresetSlot.value_or(0);
        for (std::uint32_t i = 0; i < 120; ++i)
            if (!current.bank->slots[i]) { selected = i; break; }
    }
    savePanel_.close(false);
    saveForm_ = std::make_unique<PresetSaveForm>(current.bank,
        current.activePresetName.empty() ? "New Preset" : juce::String(current.activePresetName), *selected,
        current.activePresetSlot ? tagsOf(*current.activePresetSlot) : TagMask{});
    presetDialogOpen_ = true;
    savePanel_.show(*saveForm_, [safe = juce::Component::SafePointer<BesselEditor>(this), bank = current.bank,
                                 root = current.bankRoot, sound = *snapshot.value](bool save) {
        if (!safe || safe->closing_) return;
        safe->presetDialogOpen_ = false;
        if (save && safe->saveForm_) {
            const auto slot = safe->saveForm_->selectedSlot();
            const auto name = safe->saveForm_->presetName();
            if (slot >= 120 || safe->processor_.readEditorState().bankRoot != root) {
                safe->presetNote_ = "Library changed. Open Save As again.";
            } else if (bank->slots[slot] && !safe->saveForm_->replaceApproved()) {
                safe->presetNote_ = "Existing position was preserved. Select Replace to overwrite it.";
            } else {
                const auto expected = bank->slots[slot] ? bank->slots[slot]->token : PresetSlotToken{};
                const bool accepted = safe->processor_.requestEditorSavePresetSnapshot(sound, slot,
                    name.toStdString(), expected, safe->saveForm_->replaceApproved(), safe->saveForm_->tags());
                safe->presetNote_ = accepted ? juce::String{}
                    : juce::String("Save was not accepted. Wait until the current sound is ready.");
                // Another sound over a position Songs play: those sections now play it.
                const auto shown = safe->processor_.readEditorState();
                if (accepted && bank->slots[slot] && shown.performance)
                    if (const auto used = sectionsUsing(*shown.performance, slot); !used.empty()) {
                        juce::StringArray names;
                        for (const auto &u : used) names.add(juce::String(u));
                        safe->presetNote_ = "Position " + juce::String(slot + 1).paddedLeft('0', 3) +
                            " is played by Song sections; check them: " + names.joinIntoString(", ");
                    }
            }
        }
        safe->refreshFromProcessor();
    });
    refreshFromProcessor();
}
void BesselEditor::learnClicked(std::size_t knob) {
    const auto parameter = knobIds_[knob];
    if (parameter.empty() || knobsTarget_.empty()) return;
    if (learning_ && learning_->instance == knobsTarget_ && learning_->parameter == parameter) {
        learning_.reset(); // Cancelled: the earlier map, if any, stays.
        assetNote_ = "MIDI Learn cancelled";
        refreshFromProcessor();
        return;
    }
    if (learn_[knob].getToggleState()) { // Mapped: remove it.
        const auto current = processor_.readEditorState();
        if (current.editToken && processor_.requestEditorMidiMap(knobsTarget_, parameter, 0, 0, *current.editToken))
            assetNote_ = "MIDI map removed";
        refreshFromProcessor();
        return;
    }
    learning_ = Learning{knobsTarget_, parameter, processor_.lastMidiCc() >> 32};
    assetNote_ = "Move a MIDI control for " + parameterCaption(parameter) +
                 " now. Click the button again or press Esc to cancel.";
    refreshFromProcessor();
}
void BesselEditor::checkLearn() {
    if (!learning_) return;
    const auto heard = processor_.lastMidiCc();
    if (heard == 0 || (heard >> 32) == learning_->since) return;
    const auto key = static_cast<std::uint32_t>(heard & 0xffffffffu);
    const auto channel = (key - 1) / 128 + 1, controller = (key - 1) % 128;
    if (controller >= 120 || controller == 0 || controller == 32) return; // Not a control: keep waiting.
    const auto current = processor_.readEditorState();
    // Busy (another edit in hand): try again on the next tick.
    if (!current.editToken || current.editorBusy) return;
    if (learning_->macro) {
        if (!processor_.requestEditorMacroMidi(learning_->parameter, channel, controller, *current.editToken)) {
            if (processor_.readEditorState().editorBusy) return;
            assetNote_ = "That macro cannot take a MIDI control now";
        } else
            assetNote_ = "The macro follows MIDI CC " + juce::String(controller) + " on channel " +
                         juce::String(channel) + ". It takes over once it reaches the macro's position.";
        learning_.reset();
        return;
    }
    if (!processor_.requestEditorMidiMap(learning_->instance, learning_->parameter, channel, controller,
                                         *current.editToken)) {
        if (processor_.readEditorState().editorBusy) return;
        assetNote_ = "That parameter cannot take a MIDI control now";
        learning_.reset();
        return;
    }
    assetNote_ = parameterCaption(learning_->parameter) + " follows MIDI CC " + juce::String(controller) +
                 " on channel " + juce::String(channel) + ". It takes over once it reaches the knob's value.";
    learning_.reset();
}
BesselEditor::MapPanel::MapPanel(BesselEditor &owner) : owner_(owner) {
    setComponentID("controlMap");
    setAlwaysOnTop(true);
    setWantsKeyboardFocus(true);
    close_.setComponentID("controlMapClose");
    close_.onClick = [this] { setVisible(false); };
    addAndMakeVisible(close_);
    note_.setJustificationType(juce::Justification::topLeft);
    addAndMakeVisible(note_);
    macrosTitle_.setText("Macros: one knob or MIDI control moving several parameters, each between its own Min and Max",
                         juce::dontSendNotification);
    macrosTitle_.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    content_.addAndMakeVisible(macrosTitle_);
    modifiersTitle_.setText("Modifiers: an LFO, envelope follower or step sequencer moving parameters (not stored; "
                            "a knob edit is heard once the Modifier goes)",
                            juce::dontSendNotification);
    modifiersTitle_.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    content_.addAndMakeVisible(modifiersTitle_);
    sceneMidiTitle_.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    content_.addAndMakeVisible(sceneMidiTitle_);
    addProgram_.setComponentID("sceneMidiAddPc");
    addControl_.setComponentID("sceneMidiAddCc");
    resend_.setComponentID("sceneMidiResend");
    addProgram_.onClick = [this] {
        sendSceneMidi([](auto &list) { list.push_back({SceneMidiKind::programChange, 1, 0, 0}); });
        owner_.refreshFromProcessor();
    };
    addControl_.onClick = [this] {
        sendSceneMidi([](auto &list) { list.push_back({SceneMidiKind::controlChange, 1, 0, 0}); });
        owner_.refreshFromProcessor();
    };
    resend_.onClick = [this] {
        const auto current = owner_.processor_.readEditorState();
        if (current.editToken)
            owner_.processor_.requestEditorSceneMidiResend(resend_.getToggleState(), *current.editToken);
        owner_.refreshFromProcessor();
    };
    revert_.setComponentID("sceneRevert");
    revert_.setTooltip("On: coming back to a Scene recalls it as it was entered (its values and Channel "
                       "choices). Off: edits made in a Scene stay in it.");
    revert_.onClick = [this] {
        const auto current = owner_.processor_.readEditorState();
        if (current.editToken)
            owner_.processor_.requestEditorSceneRevert(revert_.getToggleState(), *current.editToken);
        owner_.refreshFromProcessor();
    };
    for (auto *c : std::initializer_list<juce::Component *>{&addProgram_, &addControl_, &resend_, &revert_})
        content_.addAndMakeVisible(*c);
    viewport_.setViewedComponent(&content_, false);
    viewport_.setScrollBarsShown(true, false);
    addAndMakeVisible(viewport_);
}
std::unique_ptr<BesselEditor::MapPanel::Range>
BesselEditor::MapPanel::makeRange(const juce::String &idSuffix, std::function<void(std::array<float, 3>)> send) {
    auto range = std::make_unique<Range>();
    range->send = std::move(send);
    static constexpr const char *ids[]{"mapMin:", "mapMax:", "mapCurve:"};
    static constexpr const char *tips[]{"The value at the control's heel (above Max reverses the control)",
                                        "The value at the control's toe",
                                        "Curve: 1 is straight; above 1 moves slowly at first"};
    auto *r = range.get(); // Owns the fields: their callbacks never outlive it.
    for (std::size_t k = 0; k < r->fields.size(); ++k) {
        auto field = std::make_unique<juce::TextEditor>();
        field->setComponentID(juce::String(ids[k]) + idSuffix);
        field->setTooltip(tips[k]);
        field->setJustification(juce::Justification::centredRight);
        field->setSelectAllWhenFocused(true);
        field->onReturnKey = [this, r] { commitRange(*r); };
        // Moving to another of the three fields sends nothing yet (Min = Max can be on the way
        // to a reversed range); leaving them or Return sends all three.
        field->onFocusLost = [this, r] {
            for (auto &f : r->fields)
                if (f->hasKeyboardFocus(false)) return;
            commitRange(*r);
        };
        field->onEscapeKey = [this, r] {
            for (auto &f : r->fields) f->setText({}, juce::dontSendNotification);
            r->shown = {};
            sync();
        };
        content_.addAndMakeVisible(*field);
        r->fields[k] = std::move(field);
    }
    return range;
}
void BesselEditor::MapPanel::showRange(Range &range, std::array<float, 3> values, bool enabled) {
    for (std::size_t k = 0; k < range.fields.size(); ++k) {
        auto &field = *range.fields[k];
        // Being typed: kept, and enabled (disabling takes the focus and the typed text).
        if (field.hasKeyboardFocus(false) && field.getText() != range.shown[k]) continue;
        field.setEnabled(enabled);
        // Three decimals at most, without trailing zeros; an unchanged field sends the applied
        // value itself, not this rounding.
        auto text = juce::String(values[k], 3);
        if (text.containsChar('.')) text = text.trimCharactersAtEnd("0").trimCharactersAtEnd(".");
        if (text == "-0") text = "0";
        if (field.getText() != text) field.setText(text, juce::dontSendNotification);
        range.shown[k] = text;
        range.applied[k] = values[k];
    }
}
void BesselEditor::MapPanel::commitRange(Range &range) {
    bool typed = false;
    for (std::size_t k = 0; k < range.fields.size(); ++k) typed = typed || range.fields[k]->getText() != range.shown[k];
    if (!typed) return;
    std::array<float, 3> values{};
    bool numbers = true;
    for (std::size_t k = 0; k < range.fields.size(); ++k) {
        const auto typedText = range.fields[k]->getText();
        if (typedText == range.shown[k]) {
            values[k] = range.applied[k];
            continue;
        }
        range.shown[k] = typedText; // Sent: the applied range replaces it from now on.
        // The whole text must be one number ("--3", "." or "1.2.3" are not), with a point
        // whatever the locale (JUCE's parser ignores it).
        static const std::regex number{R"([-+]?(\d+\.?\d*|\.\d+)([eE][-+]?\d+)?)"};
        const auto text = typedText.trim();
        numbers = numbers && std::regex_match(text.toStdString(), number);
        values[k] = text.getFloatValue();
    }
    // Refused (not a number, outside the parameter, Min = Max, Curve outside 0-64, or another
    // edit in hand): the applied range shows again.
    if (numbers) range.send(values);
    owner_.refreshFromProcessor();
}
void BesselEditor::MapPanel::sync() {
    struct Entry {
        std::string instance, parameter;
        juce::String key, text;
        int channel, controller;
        TakeoverPolicy takeover;
        std::array<float, 3> range;
    };
    std::vector<Entry> entries;
    const auto &state = owner_.state_;
    const bool editable = state.editToken.has_value() && !state.editorBusy;
    const auto add = [&](const std::string &instance, const std::string &typeId,
                         const std::vector<EditorParameter> &parameters) {
        for (const auto &parameter : parameters)
            if (parameter.midiChannel >= 0) {
                const auto key = "CC " + juce::String(parameter.midiController) + "  ch " +
                                 juce::String(parameter.midiChannel) + "   " + editorModuleTitle(instance, typeId) +
                                 "  " + editorParameterCaption(parameter.id);
                // A footswitch of the library takes this CC: the map is not in force.
                const bool footswitch = state.performance &&
                    switchForController(*state.performance, static_cast<std::uint32_t>(parameter.midiChannel),
                                        static_cast<std::uint32_t>(parameter.midiController));
                entries.push_back({instance, parameter.id, key + (footswitch ? "  (a footswitch's CC: not in force)" : ""),
                                   key + (footswitch ? "  (a footswitch's CC: not in force)"
                                                     : parameter.midiOwns ? "  (moving it)" : ""),
                                   parameter.midiChannel, parameter.midiController, parameter.midiTakeover,
                                   {parameter.midiMinimum, parameter.midiMaximum, parameter.midiCurve}});
            }
    };
    for (const auto &node : state.nodes) add(node.instanceId, node.typeId, node.parameters);
    for (const auto &junction : state.junctions)
        add(junction.instanceId, junction.split ? "utility.split" : "utility.merge", junction.parameters);
    for (const auto &marker : state.inputs) add(marker.endpointId, "utility.input", marker.parameters);
    bool same = entries.size() == rows_.size();
    for (std::size_t i = 0; same && i < entries.size(); ++i)
        same = rows_[i].instance == entries[i].instance && rows_[i].parameter == entries[i].parameter &&
               rows_[i].key == entries[i].key;
    if (!same) {
        rows_.clear();
        for (auto &entry : entries) {
            const auto suffix = juce::String(entry.instance) + ":" + juce::String(entry.parameter);
            Row row{entry.instance, entry.parameter, entry.key, std::make_unique<juce::Label>(),
                    std::make_unique<juce::ComboBox>(), std::make_unique<juce::TextButton>("Remove"), nullptr};
            row.text->setText(entry.text, juce::dontSendNotification);
            row.text->setComponentID("mapRow:" + suffix);
            // Item IDs are TakeoverPolicy + 1 (immediate, pickup, hold).
            row.takeover->addItem("Immediate", static_cast<int>(TakeoverPolicy::immediate) + 1);
            row.takeover->addItem("Pickup", static_cast<int>(TakeoverPolicy::pickup) + 1);
            row.takeover->addItem("Hold", static_cast<int>(TakeoverPolicy::hold) + 1);
            row.takeover->setSelectedId(static_cast<int>(entry.takeover) + 1, juce::dontSendNotification);
            row.takeover->setComponentID("takeover:" + suffix);
            row.takeover->setTooltip("Pickup: takes over once the control reaches the knob's value. Immediate: "
                                     "the knob jumps to the control. Hold: takes over when the control moves.");
            row.takeover->onChange = [this, instance = entry.instance, parameter = entry.parameter,
                                      channel = entry.channel, controller = entry.controller,
                                      box = row.takeover.get()] {
                const auto current = owner_.processor_.readEditorState();
                if (current.editToken)
                    owner_.processor_.requestEditorMidiMap(instance, parameter, static_cast<std::uint32_t>(channel),
                                                           static_cast<std::uint32_t>(controller), *current.editToken,
                                                           static_cast<TakeoverPolicy>(box->getSelectedId() - 1));
                owner_.refreshFromProcessor();
            };
            content_.addAndMakeVisible(*row.takeover);
            row.range = makeRange(suffix, [this, instance = entry.instance, parameter = entry.parameter](auto v) {
                const auto current = owner_.processor_.readEditorState();
                if (current.editToken)
                    owner_.processor_.requestEditorMidiRange(instance, parameter, v[0], v[1], v[2], *current.editToken);
            });
            row.remove->setComponentID("unmap:" + suffix);
            row.remove->onClick = [this, instance = entry.instance, parameter = entry.parameter] {
                const auto current = owner_.processor_.readEditorState();
                if (current.editToken)
                    owner_.processor_.requestEditorMidiMap(instance, parameter, 0, 0, *current.editToken);
                owner_.refreshFromProcessor();
            };
            content_.addAndMakeVisible(*row.text);
            content_.addAndMakeVisible(*row.remove);
            rows_.push_back(std::move(row));
        }
        resized();
    }
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        auto &row = rows_[i];
        if (row.text->getText() != entries[i].text) row.text->setText(entries[i].text, juce::dontSendNotification);
        row.remove->setEnabled(editable);
        row.takeover->setEnabled(editable);
        // Kept in place (never rebuilt from inside its own change); shows the applied choice
        // once the edit is in.
        if (editable)
            row.takeover->setSelectedId(static_cast<int>(entries[i].takeover) + 1, juce::dontSendNotification);
        showRange(*row.range, entries[i].range, editable);
    }
    syncMacros();
    syncModifiers();
    syncSceneMidi();
    note_.setText(!owner_.processor_.acceptsMidi()
        ? "This plug-in receives no MIDI. MIDI control works in the VST3, the Standalone and the "
          "MIDI-controlled AU (BESSEL Development MIDI). Macro knobs work here too."
        : entries.empty() ? "No MIDI maps yet. Click M beside a knob, then move a control on your controller."
                          : "A map takes over once the control reaches the knob's value (pickup); it is in "
                            "force in every Scene and saved with the preset. Min and Max are its values at "
                            "the control's two ends; Curve 1 is straight.",
                  juce::dontSendNotification);
}
void BesselEditor::MapPanel::addTarget(const std::string &macro, const ParameterAddress &address) {
    const auto current = owner_.processor_.readEditorState();
    if (!current.editToken) return;
    std::vector<BindingTarget> targets;
    for (const auto &m : current.macros)
        if (m.id == macro) targets = m.targets;
    // The whole range, straight.
    for (const auto &node : current.nodes)
        if (node.instanceId == address.instanceId)
            for (const auto &parameter : node.parameters)
                if (parameter.id == address.parameterId)
                    targets.push_back({address, parameter.minimum, parameter.maximum, 1});
    owner_.processor_.requestEditorMacro(macro, std::move(targets), *current.editToken);
}
void BesselEditor::MapPanel::syncMacros() {
    const auto &state = owner_.state_;
    const bool editable = state.editToken.has_value() && !state.editorBusy;
    std::vector<std::pair<ParameterAddress, juce::String>> candidates;
    for (const auto &node : state.nodes)
        for (const auto &parameter : node.parameters) {
            const ParameterAddress address{node.instanceId, parameter.id};
            bool taken = parameter.unit == "button" || parameter.unit == "curve" || parameter.midiChannel >= 0 ||
                         parameter.hostSlot >= 0; // The host's: a macro could never move it.
            for (const auto &macro : state.macros)
                for (const auto &t : macro.targets) taken |= t.address == address;
            for (const auto &m : state.modifiers) // A Modifier's.
                for (const auto &t : m.targets) taken |= t.address == address;
            if (!taken)
                candidates.emplace_back(address, editorModuleTitle(node.instanceId, node.typeId) + "  " +
                                                     editorParameterCaption(parameter.id));
        }
    const auto title = [&](const ParameterAddress &a) {
        for (const auto &node : state.nodes)
            if (node.instanceId == a.instanceId)
                return editorModuleTitle(node.instanceId, node.typeId) + "  " + editorParameterCaption(a.parameterId);
        return juce::String(a.instanceId + " " + a.parameterId);
    };
    // Rebuilt when a macro, a target, a MIDI map or the parameters it can take change.
    juce::String key;
    for (const auto &macro : state.macros) {
        key << macro.id << "|" << macro.midiChannel << ":" << macro.midiController << ":"
            << static_cast<int>(macro.midiTakeover) << "|";
        for (const auto &t : macro.targets) key << t.address.instanceId << "." << t.address.parameterId << ",";
        key << ";";
    }
    for (const auto &[address, text] : candidates) key << address.instanceId << "." << address.parameterId << ",";
    if (key != macroKey_ || !newMacro_) {
        macroKey_ = key;
        candidates_ = std::move(candidates);
        // Knob positions kept by macro (not running, the processor has none to give back).
        std::map<std::string, double> knobs;
        for (const auto &row : macros_) knobs[row.id] = row.knob->getValue();
        macros_.clear();
        for (const auto &macro : state.macros) {
            const juce::String id(macro.id);
            MacroRow row{macro.id, std::make_unique<juce::Label>(), std::make_unique<juce::Slider>(),
                         std::make_unique<juce::TextButton>(macro.midiChannel >= 0 ? "M" + juce::String(macro.midiController)
                                                                                   : juce::String("M")),
                         std::make_unique<juce::TextButton>("Remove"), {}, std::make_unique<juce::ComboBox>()};
            const auto name = macro.id.rfind("macro", 0) == 0 ? "Macro " + id.substring(5) : id;
            row.name->setText(name + (macro.midiChannel >= 0 ? "   CC " + juce::String(macro.midiController) + "  ch " +
                                                                   juce::String(macro.midiChannel)
                                                             : juce::String()),
                              juce::dontSendNotification);
            row.name->setComponentID("macroName:" + id);
            row.knob->setComponentID("macroKnob:" + id);
            row.knob->setSliderStyle(juce::Slider::LinearHorizontal);
            row.knob->setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
            row.knob->setRange(0, 1);
            row.knob->setValue(macro.hasPosition ? macro.position : knobs.count(macro.id) ? knobs[macro.id] : 0,
                               juce::dontSendNotification);
            row.knob->setTooltip("Moves every target of the macro at once");
            row.knob->onValueChange = [this, id = macro.id, knob = row.knob.get()] {
                if (!owner_.processor_.requestEditorMacroPosition(id, static_cast<float>(knob->getValue())))
                    owner_.assetNote_ = "The macro cannot move now: one of its parameters is automated by the "
                                        "host or held by its MIDI control";
            };
            row.takeover = std::make_unique<juce::ComboBox>();
            row.takeover->setComponentID("macroTakeover:" + id);
            row.takeover->addItem("Immediate", static_cast<int>(TakeoverPolicy::immediate) + 1);
            row.takeover->addItem("Pickup", static_cast<int>(TakeoverPolicy::pickup) + 1);
            row.takeover->addItem("Hold", static_cast<int>(TakeoverPolicy::hold) + 1);
            row.takeover->setSelectedId(static_cast<int>(macro.midiTakeover) + 1, juce::dontSendNotification);
            row.takeover->setEnabled(macro.midiChannel >= 0);
            row.takeover->setTooltip("How the macro's MIDI control takes the macro over: Pickup once it reaches the "
                                     "macro's position, Immediate at once, Hold once it moves");
            row.takeover->onChange = [this, id = macro.id, channel = macro.midiChannel, controller = macro.midiController,
                                      box = row.takeover.get()] {
                const auto current = owner_.processor_.readEditorState();
                if (current.editToken && channel >= 0)
                    owner_.processor_.requestEditorMacroMidi(id, static_cast<std::uint32_t>(channel),
                                                             static_cast<std::uint32_t>(controller), *current.editToken,
                                                             static_cast<TakeoverPolicy>(box->getSelectedId() - 1));
                owner_.refreshFromProcessor();
            };
            content_.addAndMakeVisible(*row.takeover);
            row.learn->setComponentID("macroLearn:" + id);
            row.learn->setClickingTogglesState(false);
            row.learn->setToggleState(macro.midiChannel >= 0, juce::dontSendNotification);
            row.learn->setTooltip("MIDI Learn: click, then move a control (click again or Esc to cancel); "
                                  "when mapped, a click removes the map");
            row.learn->onClick = [this, id = macro.id, mapped = macro.midiChannel >= 0] {
                auto &o = owner_;
                if (o.learning_ && o.learning_->macro && o.learning_->parameter == id) {
                    o.learning_.reset();
                    o.assetNote_ = "MIDI Learn cancelled";
                } else if (mapped) {
                    const auto current = o.processor_.readEditorState();
                    if (current.editToken && o.processor_.requestEditorMacroMidi(id, 0, 0, *current.editToken))
                        o.assetNote_ = "MIDI map removed";
                } else {
                    o.learning_ = Learning{{}, id, o.processor_.lastMidiCc() >> 32, true};
                    o.assetNote_ = "Move a MIDI control for the macro now. Click M again or press Esc to cancel.";
                }
                o.refreshFromProcessor();
            };
            row.remove->setComponentID("macroRemove:" + id);
            row.remove->onClick = [this, id = macro.id] {
                const auto current = owner_.processor_.readEditorState();
                if (current.editToken) owner_.processor_.requestEditorMacro(id, {}, *current.editToken);
                owner_.refreshFromProcessor();
            };
            for (const auto &t : macro.targets) {
                const auto suffix = id + ":" + juce::String(t.address.instanceId) + ":" + juce::String(t.address.parameterId);
                MacroTarget target{t.address, std::make_unique<juce::Label>(), nullptr,
                                   std::make_unique<juce::TextButton>("Remove")};
                target.text->setText("      " + title(t.address), juce::dontSendNotification);
                target.range = makeRange(suffix, [this, id = macro.id, address = t.address](auto v) {
                    const auto current = owner_.processor_.readEditorState();
                    if (!current.editToken) return;
                    for (const auto &m : current.macros)
                        if (m.id == id) {
                            auto targets = m.targets;
                            for (auto &x : targets)
                                if (x.address == address) {
                                    x.minimum = v[0];
                                    x.maximum = v[1];
                                    x.curveExponent = v[2];
                                }
                            owner_.processor_.requestEditorMacro(id, std::move(targets), *current.editToken);
                        }
                });
                target.remove->setComponentID("macroTargetRemove:" + suffix);
                target.remove->onClick = [this, id = macro.id, address = t.address] {
                    const auto current = owner_.processor_.readEditorState();
                    if (!current.editToken) return;
                    for (const auto &m : current.macros)
                        if (m.id == id) {
                            auto targets = m.targets;
                            std::erase_if(targets, [&](const BindingTarget &x) { return x.address == address; });
                            owner_.processor_.requestEditorMacro(id, std::move(targets), *current.editToken);
                        }
                    owner_.refreshFromProcessor();
                };
                content_.addAndMakeVisible(*target.text);
                content_.addAndMakeVisible(*target.remove);
                row.targets.push_back(std::move(target));
            }
            row.add->setComponentID("macroAdd:" + id);
            row.add->setTextWhenNothingSelected("Add a parameter...");
            for (std::size_t i = 0; i < candidates_.size(); ++i)
                row.add->addItem(candidates_[i].second, static_cast<int>(i) + 1);
            row.add->onChange = [this, id = macro.id, box = row.add.get()] {
                const auto i = box->getSelectedId() - 1;
                if (i >= 0 && static_cast<std::size_t>(i) < candidates_.size()) addTarget(id, candidates_[static_cast<std::size_t>(i)].first);
                owner_.refreshFromProcessor();
            };
            for (auto *c : std::initializer_list<juce::Component *>{row.name.get(), row.knob.get(), row.learn.get(),
                                                                  row.remove.get(), row.add.get()})
                content_.addAndMakeVisible(*c);
            macros_.push_back(std::move(row));
        }
        newMacro_ = std::make_unique<juce::ComboBox>();
        newMacro_->setComponentID("macroNew");
        newMacro_->setTextWhenNothingSelected("New macro: pick its first parameter...");
        for (std::size_t i = 0; i < candidates_.size(); ++i)
            newMacro_->addItem(candidates_[i].second, static_cast<int>(i) + 1);
        newMacro_->onChange = [this] {
            const auto i = newMacro_->getSelectedId() - 1;
            if (i < 0 || static_cast<std::size_t>(i) >= candidates_.size()) return;
            // The first free "macroN".
            std::string id;
            for (int n = 1; id.empty(); ++n) {
                const auto candidate = "macro" + std::to_string(n);
                if (std::none_of(owner_.state_.macros.begin(), owner_.state_.macros.end(),
                                 [&](const EditorMacro &m) { return m.id == candidate; }))
                    id = candidate;
            }
            addTarget(id, candidates_[static_cast<std::size_t>(i)].first);
            owner_.refreshFromProcessor();
        };
        content_.addAndMakeVisible(*newMacro_);
        resized();
    }
    for (std::size_t m = 0; m < macros_.size() && m < state.macros.size(); ++m) {
        auto &row = macros_[m];
        const auto &macro = state.macros[m];
        if (macro.hasPosition && !row.knob->isMouseButtonDown())
            row.knob->setValue(macro.position, juce::dontSendNotification);
        row.learn->setButtonText(owner_.learning_ && owner_.learning_->macro && owner_.learning_->parameter == row.id
                                     ? juce::String("...")
                                     : macro.midiChannel >= 0 ? "M" + juce::String(macro.midiController) : juce::String("M"));
        row.learn->setVisible(owner_.processor_.acceptsMidi());
        row.learn->setEnabled(editable);
        row.remove->setEnabled(editable);
        row.add->setEnabled(editable && !candidates_.empty());
        for (std::size_t t = 0; t < row.targets.size() && t < macro.targets.size(); ++t) {
            const auto &target = macro.targets[t];
            row.targets[t].remove->setEnabled(editable);
            showRange(*row.targets[t].range, {target.minimum, target.maximum, target.curveExponent}, editable);
        }
    }
    newMacro_->setEnabled(editable && !candidates_.empty());
}
namespace {
// The Modifier settings typed as numbers, by Setting::which.
constexpr const char *modifierSettingNames[]{"Rate Hz", "Phase", "Attack ms", "Release ms", "Sens dB", "Damp ms", "Steps"};
constexpr const char *modifierSettingTips[]{
    "Cycles (LFO) or steps (sequencer) per second, 0-100; used when Division is Free",
    "The LFO's start phase in degrees, 0-359",
    "How fast the envelope rises, 0-5000 ms",
    "How fast the envelope falls, 0-5000 ms",
    "Raises (or lowers) the input level the envelope hears, -48 to +48 dB",
    "Smooths the Modifier's jumps, 0-5000 ms",
    "The sequencer's steps, 1-16 values 0-1 separated by commas"};
juce::String settingText(const ModifierDefinition &m, int which) {
    const auto number = [](float v) {
        auto text = juce::String(v, 3);
        if (text.containsChar('.')) text = text.trimCharactersAtEnd("0").trimCharactersAtEnd(".");
        return text == "-0" ? juce::String("0") : text;
    };
    switch (which) {
    case 0: return number(m.rateHz);
    case 1: return number(m.phaseDegrees);
    case 2: return number(m.attackMs);
    case 3: return number(m.releaseMs);
    case 4: return number(m.sensitivityDb);
    case 5: return number(m.dampingMs);
    default: {
        juce::StringArray steps;
        for (const float step : m.steps) steps.add(number(step));
        return steps.joinIntoString(", ");
    }
    }
}
bool settingShown(ModifierKind kind, int which) {
    switch (kind) {
    case ModifierKind::lfo: return which == 0 || which == 1 || which == 5;
    case ModifierKind::envelope: return which >= 2 && which <= 5;
    case ModifierKind::sequencer: return which == 0 || which == 5 || which == 6;
    }
    return false;
}
} // namespace
void BesselEditor::MapPanel::sendModifier(const std::string &id, const std::function<void(ModifierDefinition &)> &change) {
    const auto current = owner_.processor_.readEditorState();
    if (!current.editToken) return;
    for (auto m : current.modifiers)
        if (m.id == id) {
            change(m);
            owner_.processor_.requestEditorModifier(std::move(m), *current.editToken);
        }
}
void BesselEditor::MapPanel::commitSetting(ModifierRow &row, Setting &setting) {
    const auto typed = setting.field->getText();
    if (typed == setting.shown) return;
    setting.shown = typed; // Sent: the applied value replaces it from now on.
    static const std::regex number{R"([-+]?(\d+\.?\d*|\.\d+)([eE][-+]?\d+)?)"};
    std::vector<float> values;
    bool numbers = true;
    for (const auto &part : juce::StringArray::fromTokens(typed, ",", "")) {
        const auto text = part.trim();
        numbers = numbers && std::regex_match(text.toStdString(), number);
        values.push_back(text.getFloatValue());
    }
    if (numbers && !values.empty() && (setting.which == 6 || values.size() == 1))
        sendModifier(row.id, [&](ModifierDefinition &m) {
            switch (setting.which) {
            case 0: m.rateHz = values[0]; break;
            case 1: m.phaseDegrees = values[0]; break;
            case 2: m.attackMs = values[0]; break;
            case 3: m.releaseMs = values[0]; break;
            case 4: m.sensitivityDb = values[0]; break;
            case 5: m.dampingMs = values[0]; break;
            default: m.steps = values;
            }
        });
    // Refused (not a number, out of range, or another edit in hand): the applied value again.
    owner_.refreshFromProcessor();
}
void BesselEditor::MapPanel::syncModifiers() {
    const auto &state = owner_.state_;
    const bool editable = state.editToken.has_value() && !state.editorBusy;
    std::vector<std::pair<ParameterAddress, juce::String>> candidates;
    for (const auto &node : state.nodes)
        for (const auto &parameter : node.parameters) {
            const ParameterAddress address{node.instanceId, parameter.id};
            bool taken = !parameter.smoothed || parameter.unit == "button" || parameter.unit == "curve" ||
                         parameter.midiChannel >= 0 || parameter.hostSlot >= 0;
            for (const auto &macro : state.macros)
                for (const auto &t : macro.targets) taken |= t.address == address;
            for (const auto &m : state.modifiers)
                for (const auto &t : m.targets) taken |= t.address == address;
            if (!taken)
                candidates.emplace_back(address, editorModuleTitle(node.instanceId, node.typeId) + "  " +
                                                     editorParameterCaption(parameter.id));
        }
    const auto title = [&](const ParameterAddress &a) {
        for (const auto &node : state.nodes)
            if (node.instanceId == a.instanceId)
                return editorModuleTitle(node.instanceId, node.typeId) + "  " + editorParameterCaption(a.parameterId);
        return juce::String(a.instanceId + " " + a.parameterId);
    };
    juce::String key;
    for (const auto &m : state.modifiers) {
        key << m.id << "|" << static_cast<int>(m.kind) << "|";
        for (const auto &t : m.targets) key << t.address.instanceId << "." << t.address.parameterId << ",";
        key << ";";
    }
    for (const auto &[address, text] : candidates) key << address.instanceId << "." << address.parameterId << ",";
    if (key != modifierKey_ || !newModifier_) {
        modifierKey_ = key;
        modifierCandidates_ = std::move(candidates);
        modifiers_.clear();
        const auto divisions = effectParameterChoices("delay.digital", "division");
        for (const auto &m : state.modifiers) {
            const juce::String id(m.id);
            ModifierRow row{m.id, std::make_unique<juce::Label>(), std::make_unique<juce::ComboBox>(),
                            std::make_unique<juce::ComboBox>(), std::make_unique<juce::ComboBox>(), {},
                            std::make_unique<juce::TextButton>("Remove"), {}, std::make_unique<juce::ComboBox>()};
            const auto digits = id.retainCharacters("0123456789");
            row.name->setText((m.kind == ModifierKind::lfo ? "LFO " : m.kind == ModifierKind::envelope ? "Envelope "
                                                                                                         : "Sequencer ") +
                                  digits,
                              juce::dontSendNotification);
            row.kind->setComponentID("modifierKind:" + id);
            row.kind->addItemList({"LFO", "Envelope", "Sequencer"}, 1);
            row.kind->setSelectedId(static_cast<int>(m.kind) + 1, juce::dontSendNotification);
            row.kind->onChange = [this, id = m.id, box = row.kind.get()] {
                const auto kind = static_cast<ModifierKind>(box->getSelectedId() - 1);
                sendModifier(id, [kind](ModifierDefinition &d) {
                    d.kind = kind;
                    if (kind == ModifierKind::sequencer && d.steps.empty()) d.steps = {0, .5f, 1, .5f};
                });
                owner_.refreshFromProcessor();
            };
            row.shape->setComponentID("modifierShape:" + id);
            row.shape->addItemList({"Sine", "Triangle", "Square", "Saw up", "Sample and hold"}, 1);
            row.shape->onChange = [this, id = m.id, box = row.shape.get()] {
                const auto shape = static_cast<std::uint32_t>(box->getSelectedId() - 1);
                sendModifier(id, [shape](ModifierDefinition &d) { d.shape = shape; });
                owner_.refreshFromProcessor();
            };
            row.division->setComponentID("modifierDivision:" + id);
            row.division->setTooltip("Free: the rate in Hz; else one cycle or step lasts this note at the host's tempo");
            row.division->addItem("Free", 1);
            for (std::size_t i = 0; i < divisions.size(); ++i)
                row.division->addItem(juce::String(std::string(divisions[i])), static_cast<int>(i) + 2);
            row.division->onChange = [this, id = m.id, box = row.division.get()] {
                const auto division = static_cast<std::uint32_t>(box->getSelectedId() - 1);
                sendModifier(id, [division](ModifierDefinition &d) { d.division = division; });
                owner_.refreshFromProcessor();
            };
            for (int which = 0; which < 7; ++which) {
                if (!settingShown(m.kind, which)) continue;
                Setting setting{std::make_unique<juce::TextEditor>(), {}, which};
                setting.field->setComponentID(juce::String("modifierSetting") + juce::String(which) + ":" + id);
                setting.field->setTooltip(juce::String(modifierSettingNames[which]) + ": " + modifierSettingTips[which]);
                setting.field->setTextToShowWhenEmpty(modifierSettingNames[which], pal.muted);
                setting.field->setJustification(juce::Justification::centredRight);
                setting.field->setSelectAllWhenFocused(true);
                content_.addAndMakeVisible(*setting.field);
                row.settings.push_back(std::move(setting));
            }
            row.remove->setComponentID("modifierRemove:" + id);
            row.remove->onClick = [this, id = m.id] {
                sendModifier(id, [](ModifierDefinition &d) { d.targets.clear(); });
                owner_.refreshFromProcessor();
            };
            for (const auto &t : m.targets) {
                const auto suffix = id + ":" + juce::String(t.address.instanceId) + ":" + juce::String(t.address.parameterId);
                MacroTarget target{t.address, std::make_unique<juce::Label>(), nullptr,
                                   std::make_unique<juce::TextButton>("Remove")};
                target.text->setText("      " + title(t.address), juce::dontSendNotification);
                target.range = makeRange(suffix, [this, id = m.id, address = t.address](auto v) {
                    sendModifier(id, [&](ModifierDefinition &d) {
                        for (auto &x : d.targets)
                            if (x.address == address) {
                                x.minimum = v[0];
                                x.maximum = v[1];
                                x.curveExponent = v[2];
                            }
                    });
                });
                target.remove->setComponentID("modifierTargetRemove:" + suffix);
                target.remove->onClick = [this, id = m.id, address = t.address] {
                    sendModifier(id, [&](ModifierDefinition &d) {
                        std::erase_if(d.targets, [&](const BindingTarget &x) { return x.address == address; });
                    });
                    owner_.refreshFromProcessor();
                };
                content_.addAndMakeVisible(*target.text);
                content_.addAndMakeVisible(*target.remove);
                row.targets.push_back(std::move(target));
            }
            row.add->setComponentID("modifierAdd:" + id);
            row.add->setTextWhenNothingSelected("Add a parameter...");
            for (std::size_t i = 0; i < modifierCandidates_.size(); ++i)
                row.add->addItem(modifierCandidates_[i].second, static_cast<int>(i) + 1);
            row.add->onChange = [this, id = m.id, box = row.add.get()] {
                const auto i = box->getSelectedId() - 1;
                if (i >= 0 && static_cast<std::size_t>(i) < modifierCandidates_.size()) {
                    const auto address = modifierCandidates_[static_cast<std::size_t>(i)].first;
                    for (const auto &node : owner_.state_.nodes)
                        for (const auto &parameter : node.parameters)
                            if (ParameterAddress{node.instanceId, parameter.id} == address)
                                sendModifier(id, [&](ModifierDefinition &d) {
                                    d.targets.push_back({address, parameter.minimum, parameter.maximum, 1});
                                });
                }
                owner_.refreshFromProcessor();
            };
            for (auto *c : std::initializer_list<juce::Component *>{row.name.get(), row.kind.get(), row.shape.get(),
                                                                  row.division.get(), row.remove.get(), row.add.get()})
                content_.addAndMakeVisible(*c);
            row.shape->setVisible(m.kind == ModifierKind::lfo);
            row.division->setVisible(m.kind != ModifierKind::envelope);
            modifiers_.push_back(std::move(row));
        }
        // Each setting field sends on Return or on leaving it (rows are rebuilt only on a key change).
        for (auto &row : modifiers_)
            for (auto &setting : row.settings) {
                auto *r = &row;
                auto *s = &setting;
                setting.field->onReturnKey = [this, r, s] { commitSetting(*r, *s); };
                setting.field->onFocusLost = [this, r, s] { commitSetting(*r, *s); };
                setting.field->onEscapeKey = [this, s] {
                    s->shown = {};
                    s->field->setText({}, juce::dontSendNotification);
                    sync();
                };
            }
        newModifier_ = std::make_unique<juce::ComboBox>();
        newModifier_->setComponentID("modifierNew");
        newModifier_->setTextWhenNothingSelected("New Modifier (LFO): pick its first parameter...");
        for (std::size_t i = 0; i < modifierCandidates_.size(); ++i)
            newModifier_->addItem(modifierCandidates_[i].second, static_cast<int>(i) + 1);
        newModifier_->onChange = [this] {
            const auto i = newModifier_->getSelectedId() - 1;
            if (i < 0 || static_cast<std::size_t>(i) >= modifierCandidates_.size()) return;
            const auto address = modifierCandidates_[static_cast<std::size_t>(i)].first;
            const auto current = owner_.processor_.readEditorState();
            if (!current.editToken) return;
            ModifierDefinition m;
            for (int n = 1; m.id.empty(); ++n) {
                const auto candidate = "modifier" + std::to_string(n);
                if (std::none_of(current.modifiers.begin(), current.modifiers.end(),
                                 [&](const ModifierDefinition &d) { return d.id == candidate; }))
                    m.id = candidate;
            }
            for (const auto &node : current.nodes)
                for (const auto &parameter : node.parameters)
                    if (ParameterAddress{node.instanceId, parameter.id} == address)
                        m.targets.push_back({address, parameter.minimum, parameter.maximum, 1});
            owner_.processor_.requestEditorModifier(std::move(m), *current.editToken);
            owner_.refreshFromProcessor();
        };
        content_.addAndMakeVisible(*newModifier_);
        resized();
    }
    // Settings, shape and division shown as applied (a field being typed in is kept).
    for (std::size_t i = 0; i < modifiers_.size() && i < state.modifiers.size(); ++i) {
        auto &row = modifiers_[i];
        const auto &m = state.modifiers[i];
        row.kind->setEnabled(editable);
        row.shape->setEnabled(editable);
        row.division->setEnabled(editable);
        row.remove->setEnabled(editable);
        row.add->setEnabled(editable && !modifierCandidates_.empty());
        if (editable) {
            row.shape->setSelectedId(static_cast<int>(m.shape) + 1, juce::dontSendNotification);
            row.division->setSelectedId(static_cast<int>(m.division) + 1, juce::dontSendNotification);
        }
        for (auto &setting : row.settings) {
            auto &field = *setting.field;
            if (field.hasKeyboardFocus(false) && field.getText() != setting.shown) continue;
            field.setEnabled(editable);
            const auto text = settingText(m, setting.which);
            if (field.getText() != text) field.setText(text, juce::dontSendNotification);
            setting.shown = text;
        }
        for (std::size_t t = 0; t < row.targets.size() && t < m.targets.size(); ++t) {
            row.targets[t].remove->setEnabled(editable);
            showRange(*row.targets[t].range, {m.targets[t].minimum, m.targets[t].maximum, m.targets[t].curveExponent},
                      editable);
        }
    }
    newModifier_->setEnabled(editable && !modifierCandidates_.empty());
}
void BesselEditor::MapPanel::sendSceneMidi(const std::function<void(std::vector<SceneMidiMessage> &)> &change) {
    // The Scene the rows belong to, even if another one is in force by now.
    const auto current = owner_.processor_.readEditorState();
    const auto scene = sceneMidiScene_;
    if (!current.editToken || scene < 0 || static_cast<std::size_t>(scene) >= current.sceneMidi.size()) return;
    auto messages = current.sceneMidi[static_cast<std::size_t>(scene)];
    change(messages);
    owner_.processor_.requestEditorSceneMidi(static_cast<std::uint32_t>(scene), std::move(messages), *current.editToken);
}
void BesselEditor::MapPanel::syncSceneMidi() {
    const auto &state = owner_.state_;
    const bool editable = state.editToken.has_value() && !state.editorBusy;
    const bool scenes = state.scenesEnabled && state.scene >= 0 &&
                        static_cast<std::size_t>(state.scene) < state.sceneMidi.size();
    const auto &messages = scenes ? state.sceneMidi[static_cast<std::size_t>(state.scene)]
                                  : std::vector<SceneMidiMessage>{};
    sceneMidiTitle_.setText(!scenes ? "Scene MIDI: turn Scenes on to send MIDI messages when a Scene is entered"
                                    : "Scene MIDI: sent in this order when Scene " + juce::String(state.scene + 1) +
                                          " is entered (Program Changes counted from 0)",
                            juce::dontSendNotification);
    juce::String key;
    key << (scenes ? state.scene : -1) << ":";
    for (const auto &m : messages) key << static_cast<int>(m.kind) << ",";
    if (key != sceneMidiKey_) {
        sceneMidiKey_ = key;
        sceneMidiScene_ = scenes ? state.scene : -1;
        sceneMidi_.clear();
        for (std::size_t i = 0; i < messages.size(); ++i) {
            MidiRow row{std::make_unique<juce::ComboBox>(), {}, {}, std::make_unique<juce::TextButton>("Remove")};
            const auto index = juce::String(static_cast<int>(i));
            row.kind->setComponentID("sceneMidiKind:" + index);
            row.kind->addItemList({"Program Change", "Control Change"}, 1);
            row.kind->setSelectedId(static_cast<int>(messages[i].kind) + 1, juce::dontSendNotification);
            row.kind->onChange = [this, i, box = row.kind.get()] {
                const auto kind = static_cast<SceneMidiKind>(box->getSelectedId() - 1);
                sendSceneMidi([&](auto &list) { if (i < list.size()) list[i].kind = kind; });
                owner_.refreshFromProcessor();
            };
            static constexpr const char *names[]{"Channel", "Number", "Value"};
            static constexpr const char *tips[]{"MIDI channel, 1-16 (the receiving device's)",
                                                "Program 0-127, or the controller number 0-127",
                                                "The controller's value, 0-127"};
            for (std::size_t k = 0; k < row.fields.size(); ++k) {
                auto field = std::make_unique<juce::TextEditor>();
                field->setComponentID(juce::String("sceneMidi") + names[k] + ":" + index);
                field->setTooltip(tips[k]);
                field->setTextToShowWhenEmpty(names[k], pal.muted);
                field->setJustification(juce::Justification::centredRight);
                field->setSelectAllWhenFocused(true);
                content_.addAndMakeVisible(*field);
                row.fields[k] = std::move(field);
            }
            row.remove->setComponentID("sceneMidiRemove:" + index);
            row.remove->onClick = [this, i] {
                sendSceneMidi([&](auto &list) { if (i < list.size()) list.erase(list.begin() + static_cast<std::ptrdiff_t>(i)); });
                owner_.refreshFromProcessor();
            };
            content_.addAndMakeVisible(*row.kind);
            content_.addAndMakeVisible(*row.remove);
            sceneMidi_.push_back(std::move(row));
        }
        for (std::size_t i = 0; i < sceneMidi_.size(); ++i)
            for (std::size_t k = 0; k < 3; ++k) {
                auto *row = &sceneMidi_[i];
                const auto commit = [this, row, i, k] {
                    const auto typed = row->fields[k]->getText();
                    if (typed == row->shown[k]) return;
                    row->shown[k] = typed;
                    const auto text = typed.trim();
                    if (text.isNotEmpty() && text.containsOnly("0123456789") && text.length() <= 3) {
                        const auto v = static_cast<std::uint32_t>(text.getIntValue());
                        sendSceneMidi([&](auto &list) {
                            if (i >= list.size()) return;
                            (k == 0 ? list[i].channel : k == 1 ? list[i].number : list[i].value) = v;
                        });
                    }
                    owner_.refreshFromProcessor(); // Refused: the applied value again.
                };
                row->fields[k]->onReturnKey = commit;
                row->fields[k]->onFocusLost = commit;
            }
        resized();
    }
    for (std::size_t i = 0; i < sceneMidi_.size() && i < messages.size(); ++i) {
        auto &row = sceneMidi_[i];
        const auto &m = messages[i];
        row.kind->setEnabled(editable);
        row.remove->setEnabled(editable);
        if (editable) row.kind->setSelectedId(static_cast<int>(m.kind) + 1, juce::dontSendNotification);
        const std::array<std::uint32_t, 3> values{m.channel, m.number, m.value};
        for (std::size_t k = 0; k < 3; ++k) {
            auto &field = *row.fields[k];
            field.setVisible(k < 2 || m.kind == SceneMidiKind::controlChange);
            if (field.hasKeyboardFocus(false) && field.getText() != row.shown[k]) continue;
            field.setEnabled(editable);
            const auto text = juce::String(values[k]);
            if (field.getText() != text) field.setText(text, juce::dontSendNotification);
            row.shown[k] = text;
        }
    }
    const bool room = scenes && editable && messages.size() < maxSceneMidiMessages;
    addProgram_.setEnabled(room);
    addControl_.setEnabled(room);
    resend_.setEnabled(editable);
    resend_.setToggleState(state.sceneMidiResend, juce::dontSendNotification);
    revert_.setEnabled(editable && scenes);
    revert_.setToggleState(state.sceneRevert, juce::dontSendNotification);
}
juce::Rectangle<int> BesselEditor::MapPanel::panel() const {
    return getLocalBounds().withSizeKeepingCentre(juce::jmin(getWidth() - 20, 780), juce::jmin(getHeight() - 20, 560));
}
void BesselEditor::MapPanel::paint(juce::Graphics &g) {
    g.fillAll(juce::Colours::black.withAlpha(.45f));
    const auto area = panel().toFloat();
    g.setColour(pal.panel);
    g.fillRoundedRectangle(area, 8);
    g.setColour(line);
    g.drawRoundedRectangle(area, 8, 1);
    g.setColour(ink);
    g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
    g.drawText("Control Map", area.reduced(20, 14).removeFromTop(26), juce::Justification::centredLeft);
}
void BesselEditor::MapPanel::resized() {
    auto area = panel().reduced(20, 14);
    area.removeFromTop(34);
    close_.setBounds(area.removeFromBottom(32).removeFromRight(100));
    note_.setBounds(area.removeFromTop(44));
    viewport_.setBounds(area);
    const int width = area.getWidth() - viewport_.getScrollBarThickness();
    juce::Rectangle<int> lines{0, 0, width, 100000};
    const auto ranged = [&](juce::Rectangle<int> &line, Range &range) {
        for (auto k = range.fields.size(); k-- > 0;) range.fields[k]->setBounds(line.removeFromRight(64).reduced(3, 2));
    };
    for (auto &row : rows_) {
        auto line = lines.removeFromTop(28);
        row.remove->setBounds(line.removeFromRight(90).reduced(0, 2));
        row.takeover->setBounds(line.removeFromRight(110).reduced(4, 2));
        ranged(line, *row.range);
        row.text->setBounds(line);
    }
    lines.removeFromTop(10);
    macrosTitle_.setBounds(lines.removeFromTop(24));
    for (auto &row : macros_) {
        auto line = lines.removeFromTop(30);
        row.remove->setBounds(line.removeFromRight(90).reduced(0, 3));
        row.learn->setBounds(line.removeFromRight(56).reduced(4, 3));
        row.takeover->setBounds(line.removeFromRight(110).reduced(4, 3));
        row.knob->setBounds(line.removeFromRight(juce::jmax(120, width / 3)).reduced(4, 3));
        row.name->setBounds(line);
        for (auto &target : row.targets) {
            auto t = lines.removeFromTop(28);
            target.remove->setBounds(t.removeFromRight(90).reduced(0, 2));
            t.removeFromRight(110);
            ranged(t, *target.range);
            target.text->setBounds(t);
        }
        row.add->setBounds(lines.removeFromTop(28).withTrimmedLeft(30).withWidth(juce::jmin(width - 30, 320)).reduced(0, 2));
        lines.removeFromTop(6);
    }
    if (newMacro_) newMacro_->setBounds(lines.removeFromTop(30).withWidth(juce::jmin(width, 360)).reduced(0, 3));
    lines.removeFromTop(10);
    modifiersTitle_.setBounds(lines.removeFromTop(24));
    for (auto &row : modifiers_) {
        auto line = lines.removeFromTop(30);
        row.remove->setBounds(line.removeFromRight(90).reduced(0, 3));
        row.name->setBounds(line.removeFromLeft(110));
        row.kind->setBounds(line.removeFromLeft(110).reduced(2, 3));
        if (row.shape->isVisible()) row.shape->setBounds(line.removeFromLeft(130).reduced(2, 3));
        if (row.division->isVisible()) row.division->setBounds(line.removeFromLeft(110).reduced(2, 3));
        auto settings = lines.removeFromTop(28).withTrimmedLeft(30);
        for (auto &setting : row.settings)
            setting.field->setBounds(settings.removeFromLeft(setting.which == 6 ? 200 : 90).reduced(2, 2));
        for (auto &target : row.targets) {
            auto t = lines.removeFromTop(28);
            target.remove->setBounds(t.removeFromRight(90).reduced(0, 2));
            t.removeFromRight(110);
            ranged(t, *target.range);
            target.text->setBounds(t);
        }
        row.add->setBounds(lines.removeFromTop(28).withTrimmedLeft(30).withWidth(juce::jmin(width - 30, 320)).reduced(0, 2));
        lines.removeFromTop(6);
    }
    if (newModifier_) newModifier_->setBounds(lines.removeFromTop(30).withWidth(juce::jmin(width, 380)).reduced(0, 3));
    lines.removeFromTop(10);
    sceneMidiTitle_.setBounds(lines.removeFromTop(24));
    for (auto &row : sceneMidi_) {
        auto line = lines.removeFromTop(28);
        row.remove->setBounds(line.removeFromRight(90).reduced(0, 2));
        row.kind->setBounds(line.removeFromLeft(160).reduced(2, 2));
        for (auto &field : row.fields) field->setBounds(line.removeFromLeft(80).reduced(2, 2));
    }
    {
        auto line = lines.removeFromTop(30);
        addProgram_.setBounds(line.removeFromLeft(90).reduced(2, 3));
        addControl_.setBounds(line.removeFromLeft(90).reduced(2, 3));
        resend_.setBounds(line.reduced(6, 3));
    }
    revert_.setBounds(lines.removeFromTop(30).reduced(2, 3));
    content_.setSize(width, lines.getY() + 4);
}
bool BesselEditor::MapPanel::keyPressed(const juce::KeyPress &key) {
    if (key != juce::KeyPress::escapeKey) return false;
    setVisible(false);
    return true;
}
BesselEditor::SavePanel::SavePanel() {
    setComponentID("presetDialog");
    setAlwaysOnTop(true);
    setWantsKeyboardFocus(true);
    save_.setComponentID("presetConfirm");
    cancel_.setComponentID("presetCancel");
    save_.onClick = [this] { close(true); };
    cancel_.onClick = [this] { close(false); };
    addAndMakeVisible(save_);
    addAndMakeVisible(cancel_);
}
void BesselEditor::SavePanel::show(PresetSaveForm &form, std::function<void(bool)> done, juce::String title) {
    form_ = &form;
    title_ = std::move(title);
    formSize_ = form.getLocalBounds();
    done_ = std::move(done);
    addAndMakeVisible(form);
    setVisible(true);
    toFront(false);
    resized();
    form.focusName();
    form.onSubmit = [this] { close(true); };
    form.onCancel = [this] { close(false); };
}
void BesselEditor::SavePanel::close(bool save) {
    if (!isVisible() && !done_) return;
    setVisible(false);
    if (form_) {
        form_->onSubmit = form_->onCancel = nullptr;
        removeChildComponent(form_);
        form_ = nullptr;
    }
    // The form stays alive (the editor owns it) until done has read it.
    if (auto done = std::exchange(done_, nullptr)) done(save);
}
juce::Rectangle<int> BesselEditor::SavePanel::panel() const {
    return getLocalBounds().withSizeKeepingCentre(juce::jmin(getWidth() - 20, formSize_.getWidth() + 40),
                                                 juce::jmin(getHeight() - 20, formSize_.getHeight() + 28 + 34 + 32 + 8));
}
void BesselEditor::SavePanel::paint(juce::Graphics &g) {
    g.fillAll(juce::Colours::black.withAlpha(.45f));
    const auto area = panel().toFloat();
    g.setColour(pal.panel);
    g.fillRoundedRectangle(area, 8);
    g.setColour(line);
    g.drawRoundedRectangle(area, 8, 1);
    g.setColour(ink);
    g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
    g.drawText(title_, area.reduced(20, 14).removeFromTop(26), juce::Justification::centredLeft);
}
void BesselEditor::SavePanel::resized() {
    auto area = panel().reduced(20, 14);
    area.removeFromTop(34);
    auto buttons = area.removeFromBottom(32);
    area.removeFromBottom(8);
    cancel_.setBounds(buttons.removeFromRight(100));
    buttons.removeFromRight(10);
    save_.setBounds(buttons.removeFromRight(100));
    if (form_) form_->setBounds(area);
}
bool BesselEditor::SavePanel::keyPressed(const juce::KeyPress &key) {
    if (key == juce::KeyPress::escapeKey) { close(false); return true; }
    if (key == juce::KeyPress::returnKey) { close(true); return true; }
    return true; // The editor's own shortcuts wait while the panel is open.
}
void BesselEditor::sendGain() {
    // A queued UI notification may arrive after the rig has changed.
    const auto current = processor_.readEditorState();
    if (!gain_.isEnabled() || !current.supportedGain) {
        refreshFromProcessor();
        return;
    }
    const auto linear = toLinear(gain_.getValue());
    if (isLevel(selected_) && selected_ != inputLevelId) {
        processor_.requestEditorParameter(selected_, "gain", linear);
        refreshFromProcessor();
        return;
    }
    auto *parameter = processor_.getParameters()[0];
    if (!gesture_) parameter->beginChangeGesture();
    parameter->setValueNotifyingHost((linear + 16) / 32);
    if (!gesture_) parameter->endChangeGesture();
    refreshFromProcessor();
}
const EditorNode *BesselEditor::shownNode(std::string_view id) const {
    for (const auto &node : state_.nodes)
        if (node.instanceId == id) return &node;
    return nullptr;
}
const EditorNode *BesselEditor::inspected(std::string_view id) const {
    if (const auto *node = shownNode(id)) return node;
    // A Merge is inspected like a module (its two levels) without being one.
    for (const auto &node : junctionNodes_)
        if (node.instanceId == id) return &node;
    return nullptr;
}
BesselEditor::ModuleButton &BesselEditor::moduleButton(const std::string &id) {
    for (auto &button : modules_)
        if (button->instanceId == id) return *button;
    auto &button = *modules_.emplace_back(std::make_unique<ModuleButton>(*this, id));
    button.onClick = [this, id] { selectModule(id); };
    addChildComponent(button);
    return button;
}
void BesselEditor::syncModuleButtons() {
    // Gain / NAM / Cab buttons always exist (hidden while absent); every other
    // module of the shown rig gets a button for exactly as long as it exists.
    std::erase_if(modules_, [this](const std::unique_ptr<ModuleButton> &button) {
        const auto &id = button->instanceId;
        return id != "g" && id != "amp" && id != "cab" && !shownNode(id) && id != dragId_;
    });
    for (const auto *id : {"g", "amp", "cab"}) moduleButton(id);
    for (const auto &node : state_.nodes) moduleButton(node.instanceId);
}
void BesselEditor::selectOutputLevel() {
    // The output level is added to the rig the first time it is asked for.
    const auto current = processor_.readEditorState();
    if (std::none_of(current.nodes.begin(), current.nodes.end(),
                     [](const EditorNode &node) { return node.instanceId == outputLevelId; })) {
        if (!current.editToken || !processor_.requestEditorOutputLevel(*current.editToken)) return;
        pendingSelect_ = outputLevelId;
        refreshFromProcessor();
        return;
    }
    selectModule(outputLevelId);
}
void BesselEditor::selectModule(const std::string &id) {
    const auto current = processor_.readEditorState();
    const bool exists = std::any_of(current.nodes.begin(), current.nodes.end(),
        [&](const EditorNode &node) { return node.instanceId == id; }) ||
        std::any_of(current.junctions.begin(), current.junctions.end(),
        [&](const EditorJunction &junction) { return junction.instanceId == id && !junction.parameters.empty(); });
    if (!current.supportedGain || current.editorBusy || current.pending || chooserActive_ ||
        presetDialogOpen_ || !exists) return;
    selected_ = id;
    selectedCell_ = -1;
    refreshFromProcessor();
}
bool BesselEditor::sendGraphEdit(EditorGraphEdit edit, std::optional<NativeEditToken> token) {
    bool accepted = false;
    if (chooserActive_ || presetDialogOpen_ || !token)
        assetNote_ = "Processor busy or rig changed. Try again when ready.";
    else {
        accepted = processor_.requestEditorGraphEdit(std::move(edit), *token);
        assetNote_ = accepted ? juce::String{}
                              : juce::String("Edit was not accepted. Current rig preserved.");
    }
    refreshFromProcessor();
    return accepted;
}
bool BesselEditor::requestGraphEdit(EditorGraphEdit edit) {
    return sendGraphEdit(std::move(edit), processor_.readEditorState().editToken);
}
void BesselEditor::removeModule(bool amp) {
    // Acts on the selected module of that kind, else on the picker-managed
    // "amp" / "cab". Those two keep their file-based contract; any other
    // module is removed through the generic graph command.
    if (!shownNode(selected_) && inspected(selected_)) { // A selected Split / Merge: its menu.
        showJunctionMenu(selected_);
        return;
    }
    const auto *selected = shownNode(selected_);
    const bool own = selected && (amp ? isAmp(selected->typeId) : isCab(selected->typeId));
    const std::string target = own ? selected_ : amp ? "amp" : "cab";
    if (target == "amp") requestAssets({}, state_.cabPath);
    else if (target == "cab") requestAssets(state_.ampPath, {});
    else requestGraphEdit({EditorGraphEdit::Kind::remove, target, {}, -1, {}, {}});
}
void BesselEditor::swapSelected(int direction) {
    const auto current = processor_.readEditorState();
    // Among the grid modules: the level trims in the markers stay put.
    std::vector<std::string> ids;
    for (const auto &node : current.nodes)
        if (!isLevel(node.instanceId)) ids.push_back(node.instanceId);
    for (std::size_t i = 0; i < ids.size(); ++i) {
        if (ids[i] != selected_) continue;
        const auto other = static_cast<std::ptrdiff_t>(i) + direction;
        if (other < 0 || other >= static_cast<std::ptrdiff_t>(ids.size())) return;
        sendGraphEdit({EditorGraphEdit::Kind::swap, selected_, ids[static_cast<std::size_t>(other)], -1, {}, {}},
                      current.editToken);
        return;
    }
}
void BesselEditor::configureKnobs(const EditorNode *selected, bool show, int shift) {
    // The knobs address the module they show (an IN marker selects its level
    // trim, and shows its input endpoint's knobs beside the level).
    knobsTarget_ = selected && show ? selected->instanceId : std::string{};
    if (shift != knobShift_) {
        knobShift_ = shift;
        resized();
    }
    std::vector<const EditorParameter *> all;
    const EditorParameter *bypass = nullptr;
    if (selected && show)
        for (const auto &parameter : selected->parameters) {
            if (parameter.id == "bypass") bypass = &parameter;
            // A choice is a stepped knob that names its positions; a count (Chorus voices) is a
            // stepped knob of numbers. On/off switches other than bypass get no knob, nor does a
            // stored curve (a tone match's: it is made, not turned).
            else if (parameter.unit != "curve" &&
                     (!parameter.discrete || !parameter.choices.empty() || parameter.maximum - parameter.minimum > 1))
                all.push_back(&parameter);
        }
    // Every knob on one page of two rows of eight when they fit; otherwise tabs by function
    // (a newly selected module starts at its first tab).
    const bool cabStage = selected && show && isCatalogueCab(selected->typeId);
    const bool peq = selected && show && isParametricEq(selected->typeId);
    // A drag in progress ends when its module is no longer the one shown.
    if (!stageTarget_.empty() && (!cabStage || knobsTarget_ != stageTarget_)) cabStage_.cancelDrag();
    if (peqGestures_ > 0 && (!peq || knobsTarget_ != peqTarget_)) peqView_.cancelDrag();
    const auto pages = cabStage ? cabKnobPages(all, knobCount, knobColumns)
                       : peq    ? peqKnobPages(all, knobCount, knobColumns)
                                : knobPages(all, knobCount, knobColumns);
    peqView_.setVisible(peq);
    cabStage_.setVisible(cabStage);
    if (cabStage) {
        CabStageView::State placement;
        for (const auto &p : selected->parameters) {
            if (p.id == "mic_a_axis") placement.axisA = p.value;
            else if (p.id == "mic_a_distance") placement.distanceA = p.value;
            else if (p.id == "mic_b_axis") placement.axisB = p.value;
            else if (p.id == "mic_b_distance") placement.distanceB = p.value;
            else if (p.id == "mode") placement.dual = p.value >= .5f;
        }
        placement.enabled = state_.supportedGain && !state_.editorBusy && !chooserActive_ && !presetDialogOpen_;
        cabStage_.show(placement);
    }
    if (knobsTarget_ != knobPageFor_) {
        knobPageFor_ = knobsTarget_;
        knobPage_ = 0;
    }
    knobPage_ = std::min(knobPage_, pages.size() - 1);
    const auto &continuous = pages[knobPage_].slots; // By slot: empty slots are gaps.
    for (std::size_t t = 0; t < knobTabs_.size(); ++t) {
        const bool used = pages.size() > 1 && t < pages.size();
        knobTabs_[t].setVisible(used);
        if (!used) continue;
        knobTabs_[t].setButtonText(pages[t].name);
        knobTabs_[t].setToggleState(t == knobPage_, juce::dontSendNotification);
        knobTabs_[t].setColour(juce::TextButton::buttonColourId, t == knobPage_ ? currentPalette().accent : currentPalette().raised);
        knobTabs_[t].setColour(juce::TextButton::textColourOffId, t == knobPage_ ? currentPalette().onAccent : currentPalette().text);
    }
    std::string signature = selected && show ? selected->instanceId + "/" + selected->typeId + "#" +
                                                   std::to_string(knobPage_) : std::string{};
    const bool reconfigure = signature != knobsFor_;
    knobsFor_ = std::move(signature);
    const bool ready = state_.supportedGain && !state_.editorBusy && !chooserActive_ && !presetDialogOpen_;
    // A Split / Merge only shown (an older rig, not converted): its knobs would change nothing.
    const bool unsaved = show && std::any_of(state_.junctions.begin(), state_.junctions.end(), [&](const EditorJunction &j) {
        return j.instanceId == knobsTarget_ && !j.stored;
    });
    const bool enabled = ready && !unsaved;
    if (peq) { // The curve shows every band; the knobs, the band selected on it.
        EqCurveView::Bands bands;
        for (const auto &p : selected->parameters) {
            if (p.id.size() < 4 || p.id[0] != 'b' || p.id[2] != '_') continue;
            const auto band = static_cast<std::size_t>(p.id[1] - '1');
            if (band >= peqBands) continue;
            const auto name = p.id.substr(3);
            auto &b = bands[band];
            if (name == "on") b.on = p.value >= .5f;
            else if (name == "type") b.type = static_cast<int>(std::lround(p.value));
            else if (name == "slope") b.slope = static_cast<int>(std::lround(p.value));
            else if (name == "freq") b.freq = p.value;
            else if (name == "q") b.q = p.value;
            else if (name == "gain") b.gain = p.value;
        }
        peqView_.sampleRate = processor_.getSampleRate() > 0 ? processor_.getSampleRate() : 48000;
        peqView_.select(static_cast<int>(knobPage_));
        peqView_.show(bands, enabled);
    }
    convert_.setVisible(unsaved);
    convert_.setEnabled(ready && state_.editToken.has_value() && !state_.pending);
    convertNote_.setVisible(unsaved);
    for (std::size_t i = 0; i < knobCount; ++i) {
        auto &knob = knobs_[i];
        if (i >= continuous.size() || continuous[i] == nullptr) {
            knobIds_[i].clear();
            knob.setComponentID({}); // An unused knob must not answer to a parameter.
            knob.setVisible(false);
            automate_[i].setComponentID({});
            automate_[i].setVisible(false);
            learn_[i].setComponentID({});
            learn_[i].setVisible(false);
            continue;
        }
        const auto &parameter = *continuous[i];
        if (reconfigure || knobIds_[i] != parameter.id) {
            knobIds_[i].clear(); // No request while the control is being rebuilt.
            const auto span = parameter.maximum - parameter.minimum;
            const int decimals = span >= 1000 ? 0 : span >= 20 ? 1 : 2;
            juce::StringArray choices;
            for (const auto &choice : parameter.choices) choices.add(choice);
            knob.textFromValueFunction = [unit = juce::String(parameter.unit == "ratio" ? "" : parameter.unit),
                                          decimals, choices, minimum = parameter.minimum](double value) {
                const auto choice = static_cast<int>(std::lround(value - minimum));
                if (choice >= 0 && choice < choices.size()) return choices[choice];
                // (juce::String with 0 places prints every digit, so whole numbers are rounded.)
                const auto number = decimals == 0 ? juce::String(juce::roundToInt(value)) : juce::String(value, decimals);
                return number + (unit.isEmpty() ? juce::String{} : " " + unit);
            };
            knob.valueFromTextFunction = [choices, minimum = parameter.minimum](const juce::String &text) {
                const auto choice = choices.indexOf(text.trim(), true);
                return choice >= 0 ? static_cast<double>(minimum) + choice : text.getDoubleValue();
            };
            knob.setRange(parameter.minimum, parameter.maximum, parameter.discrete ? 1 : 0);
            // A log parameter: the knob's middle is the geometric mean of its ends.
            // (setRange keeps the earlier skew, so a linear one is set back to 1.)
            if (parameter.logarithmic && parameter.minimum > 0)
                knob.setSkewFactorFromMidPoint(std::sqrt(static_cast<double>(parameter.minimum) * parameter.maximum));
            else
                knob.setSkewFactor(1);
            knob.setDoubleClickReturnValue(true, parameter.defaultValue);
            knob.setValue(parameter.value, juce::dontSendNotification);
            knob.updateText();
            knob.setComponentID("param:" + juce::String(parameter.id));
            knob.setName(parameterCaption(parameter.id));
            knob.setTooltip(parameterCaption(parameter.id) + ": " + juce::String(parameter.minimum) +
                            " to " + juce::String(parameter.maximum) + " " + juce::String(parameter.unit));
            knobIds_[i] = parameter.id;
        } else if (!knob.isMouseButtonDown())
            knob.setValue(parameter.value, juce::dontSendNotification);
        knob.setVisible(true);
        knob.setEnabled(enabled);
        auto &automate = automate_[i];
        const bool automated = parameter.hostSlot >= 0;
        automate.setComponentID("auto:" + juce::String(parameter.id));
        automate.setButtonText(automated ? "A" + juce::String(parameter.hostSlot + 1) : "A");
        automate.setToggleState(automated, juce::dontSendNotification);
        automate.setTooltip(automated
            ? "Host automation slot " + juce::String(parameter.hostSlot + 1).paddedLeft('0', 3) + ". Click to release"
            : "Assign a host automation slot");
        automate.setVisible(true);
        automate.setEnabled(enabled);
        auto &learn = learn_[i];
        const bool mapped = parameter.midiChannel >= 0;
        const bool waiting = learning_ && learning_->instance == knobsTarget_ && learning_->parameter == parameter.id;
        learn.setComponentID("learn:" + juce::String(parameter.id));
        learn.setButtonText(waiting ? "..." : mapped ? "M" + juce::String(parameter.midiController) : "M");
        learn.setToggleState(mapped || waiting, juce::dontSendNotification);
        learn.setTooltip(waiting ? "Waiting for a MIDI control: move it now. Click again or press Esc to cancel"
            : mapped ? "MIDI CC " + juce::String(parameter.midiController) + " on channel " +
                           juce::String(parameter.midiChannel) + (parameter.midiOwns ? " (moving it now)" : "") +
                           ". It takes over once it reaches the knob's value. Click to remove"
                     : "MIDI Learn: click, then move a control on your MIDI controller");
        learn.setVisible(processor_.acceptsMidi());
        learn.setEnabled(enabled && parameter.hostSlot < 0);
    }
    bypass_.setVisible(bypass != nullptr);
    bypass_.setEnabled(enabled);
    if (bypass) bypass_.setToggleState(bypass->value != 0, juce::dontSendNotification);
}
std::optional<juce::Point<float>> BesselEditor::pointOf(const std::string &id, bool source, int depth) const {
    (void)depth;
    // Endpoints, adaptors and level trims sit inside the IN and OUT markers.
    if (const auto marker = markerOf(state_, id); marker && (shownNode(id) || !isLevel(id)))
        return markerPoint(state_, marker->input, marker->pair);
    if (const auto *node = shownNode(id))
        return node->slot >= 0 ? std::optional(cellCentre(node->slot)) : std::nullopt;
    if (id == state_.inputId) return markerPoint(state_, true, 0);
    if (const auto point = junctionPoint(id)) return point;
    // The output endpoint and its bus adaptor share the output marker.
    return source && id != state_.outputId ? std::optional<juce::Point<float>>{} : markerPoint(state_, false, 0);
}
std::optional<juce::Point<float>> BesselEditor::junctionPoint(const std::string &id) const {
    for (const auto &junction : state_.junctions) {
        if (junction.instanceId != id) continue;
        if (junction.row < 0 || junction.gap < 0) return std::nullopt; // An older rig's: not on a track.
        auto point = gapPoint(junction.row, junction.gap);
        // A Split and its Merge in one gap: side by side.
        for (const auto &other : state_.junctions)
            if (other.instanceId == junction.partner && other.gap == junction.gap && other.row == junction.row)
                point.x += junction.split ? -7.f : 7.f;
        return point;
    }
    return std::nullopt;
}
std::vector<juce::Point<float>> BesselEditor::wirePoints(const Connection &wire) const {
    if (wire.kind != PortKind::audio) return {};
    // An aux input is chosen in its module's card and shown as a badge there, not drawn.
    if (std::any_of(state_.aux.begin(), state_.aux.end(), [&](const AuxInput &a) {
            return a.node == wire.destinationId && a.port == wire.destinationPort && a.source == wire.sourceId;
        }))
        return {};
    const auto from = pointOf(wire.sourceId, true), to = pointOf(wire.destinationId, false);
    if (!from || !to || *from == *to) return {};
    if (from->y == to->y) return {*from, *to}; // Along one track.
    const auto junction = [&](const std::string &id) -> const EditorJunction * {
        for (const auto &j : state_.junctions) if (j.instanceId == id) return &j;
        return nullptr;
    };
    // A Split's B: down in its gap, along the track below. Into a Merge's B: along, up in its gap.
    if (const auto *j = junction(wire.sourceId); j && j->split && wire.sourcePort == "b") return {*from, {from->x, to->y}, *to};
    if (const auto *j = junction(wire.destinationId); j && !j->split && wire.destinationPort == "b")
        return {*from, {to->x, from->y}, *to};
    if (!state_.routingLocked.empty()) { // An older free-cable rig, shown as it is: in the gap beside.
        const auto gap = from->x + gridStepX / 2;
        return {*from, {gap, from->y}, {gap, to->y}, *to};
    }
    // A track running on into the one below: past its last cell, down between the tracks, back
    // to the start of the next one, along it.
    const auto right = gridLeft + (static_cast<float>(gridColumns) - .5f) * gridStepX, left = gridLeft - gridStepX / 2;
    const auto lane = from->y + gridStepY / 2;
    return {*from, {right, from->y}, {right, lane}, {left, lane}, {left, to->y}, *to};
}
bool BesselEditor::requestAddModule(std::int32_t slot, const std::string &typeId,
                                    const std::string &assetPath) {
    refreshFromProcessor();
    if (slot < 0 || slot >= gridSlots) return false;
    for (const auto &node : state_.nodes)
        if (node.slot == slot) return false;
    // The cell's column sets its place on its track; empty cells pass the signal on.
    return sendGraphEdit({EditorGraphEdit::Kind::insert, {}, {}, slot, typeId, assetPath}, state_.editToken);
}
void BesselEditor::withModuleFile(const EditorModuleType &type, std::function<void(std::string)> then) {
    if (type.file.empty()) { then({}); return; }
    if (type.file == "nam" || type.file == "wav") { pickAsset(type.file == "nam", *this, {}, std::move(then)); return; }
    if (chooserActive_ || presetDialogOpen_) return;
    chooser_ = std::make_unique<juce::FileChooser>("Choose a file for " + juce::String(type.title),
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*." + juce::String(type.file));
    chooserActive_ = true;
    refreshFromProcessor();
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe = juce::Component::SafePointer<BesselEditor>(this), then = std::move(then)](const juce::FileChooser &chooser) {
            if (!safe || safe->closing_) return;
            safe->chooserActive_ = false;
            const auto file = chooser.getResult().getFullPathName();
            if (file.isNotEmpty()) then(file.toStdString());
            else safe->refreshFromProcessor();
        });
}
namespace {
void addModuleTypes(juce::PopupMenu &menu, const std::vector<EditorModuleType> &types, bool nam,
                    const std::string &except = {}) {
    // One entry per block (blockGroups), adding its first kind's first type; the kind and the
    // model are chosen in the card (Type, the model browser). The block of `except` is left out.
    const auto exceptGroup = except.empty() ? nullptr : blockPlaceOf(except).group;
    bool first = true, section = false; // A section's separator, even when its first block is left out.
    for (const auto &group : blockGroups()) {
        section |= group.sectionStart;
        if (&group == exceptGroup) continue;
        const auto at = std::find_if(types.begin(), types.end(), [&](const EditorModuleType &t) {
            return blockKindHas(group.kinds.front(), t.typeId);
        });
        if (at == types.end()) continue;
        if (section && !first) menu.addSeparator();
        first = section = false;
        menu.addItem(static_cast<int>(at - types.begin()) + 1,
                     juce::String(std::string(group.name)) + (at->file.empty() ? "" : "..."), at->typeId != "amp" || nam);
    }
}
}
// The first module type of a kind, as the add menu adds it.
const EditorModuleType *BesselEditor::kindDefault(const BlockKind &kind) {
    for (const auto &type : BesselProcessor::editorModuleTypes())
        if (blockKindHas(kind, type.typeId)) return &type;
    return nullptr;
}
void BesselEditor::showAddMenu(std::int32_t slot) {
    const auto &types = BesselProcessor::editorModuleTypes();
    juce::PopupMenu menu;
    menu.addSectionHeader("Add module");
    addModuleTypes(menu, types, state_.namAvailable);
    const auto centre = cellCentre(slot);
    const auto area = viewOf(static_cast<float>(getWidth()), static_cast<float>(getHeight()))
                          .toScreen(juce::Rectangle<float>(centre.x - 14, centre.y - 14, 28, 28));
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(
                           localAreaToGlobal(area)),
        [safe = juce::Component::SafePointer<BesselEditor>(this), slot, types](int result) {
            if (!safe || safe->closing_ || result < 1 || result > static_cast<int>(types.size())) return;
            const auto &type = types[static_cast<std::size_t>(result - 1)];
            safe->withModuleFile(type, [safe, slot, typeId = type.typeId](std::string file) {
                if (safe) safe->requestAddModule(slot, typeId, file);
            });
        });
}
bool BesselEditor::toggleBypass(const std::string &id) {
    refreshFromProcessor();
    const auto *node = shownNode(id);
    if (!node || !state_.supportedGain || state_.editorBusy || chooserActive_ || presetDialogOpen_) return false;
    for (const auto &parameter : node->parameters)
        if (parameter.id == "bypass") {
            const bool accepted = processor_.requestEditorParameter(id, "bypass", parameter.value != 0 ? 0.f : 1.f);
            refreshFromProcessor();
            return accepted;
        }
    return false;
}
bool BesselEditor::requestReplaceModule(const std::string &id, const std::string &typeId,
                                        const std::string &assetPath) {
    return requestGraphEdit({EditorGraphEdit::Kind::replace, id, {}, -1, typeId, assetPath});
}
bool BesselEditor::requestScene(std::uint32_t index) {
    const auto current = processor_.readEditorState();
    const bool accepted = current.editToken && processor_.requestEditorScene(index, *current.editToken);
    refreshFromProcessor();
    return accepted;
}
bool BesselEditor::requestUndo(bool redo) {
    bool accepted = false;
    const auto token = processor_.readEditorState().editToken;
    if (chooserActive_ || presetDialogOpen_ || !token)
        assetNote_ = "Processor busy or rig changed. Try again when ready.";
    else {
        accepted = processor_.requestEditorUndo(redo, *token);
        assetNote_ = accepted ? juce::String{}
                              : juce::String(redo ? "Nothing to redo." : "Nothing to undo.");
    }
    refreshFromProcessor();
    return accepted;
}
bool BesselEditor::keyPressed(const juce::KeyPress &key) {
    if (junctionDrag_ && key.isKeyCode(juce::KeyPress::escapeKey)) { junctionDrag_.reset(); repaint(); return true; }
    if (learning_ && key.isKeyCode(juce::KeyPress::escapeKey)) {
        learning_.reset(); // The earlier map, if any, stays.
        assetNote_ = "MIDI Learn cancelled";
        refreshFromProcessor();
        return true;
    }
    // Only when the editor itself has the key: a host that takes Cmd+Z for
    // its own undo never delivers it here.
    const auto mods = key.getModifiers();
    if (mods.isCommandDown() && !mods.isAltDown() && (key.getKeyCode() == 'z' || key.getKeyCode() == 'Z')) {
        requestUndo(mods.isShiftDown());
        return true;
    }
    return false;
}
namespace {
juce::PopupMenu popupOf(const std::vector<BesselEditor::MenuEntry> &entries) {
    using Kind = BesselEditor::MenuEntry::Kind;
    juce::PopupMenu menu;
    for (const auto &entry : entries) {
        if (entry.kind == Kind::header) menu.addSectionHeader(entry.label);
        else if (entry.kind == Kind::separator) menu.addSeparator();
        else {
            juce::PopupMenu::Item item(entry.label);
            item.itemID = entry.id;
            item.isEnabled = entry.enabled;
            item.isTicked = entry.ticked;
            item.shortcutKeyDescription = entry.shortcut;
            menu.addItem(std::move(item));
        }
    }
    return menu;
}
BesselEditor::MenuEntry header(juce::String label) { return {BesselEditor::MenuEntry::Kind::header, 0, std::move(label), {}, false, false}; }
BesselEditor::MenuEntry separator() { return {BesselEditor::MenuEntry::Kind::separator, 0, {}, {}, false, false}; }
BesselEditor::MenuEntry item(int id, juce::String label, bool enabled = true, bool ticked = false, juce::String shortcut = {}) {
    return {BesselEditor::MenuEntry::Kind::item, id, std::move(label), std::move(shortcut), enabled, ticked};
}
} // namespace
std::vector<BesselEditor::MenuEntry> BesselEditor::moduleMenuEntries(const std::string &id) const {
    const auto *node = shownNode(id);
    if (!node) return {};
    // The rig takes no edits now: every item is shown disabled.
    const bool ready = state_.editToken && !chooserActive_ && !presetDialogOpen_;
    const EditorParameter *bypass = nullptr;
    for (const auto &parameter : node->parameters)
        if (parameter.id == "bypass") bypass = &parameter;
    // Channels and Scene Ignore: effect modules (not Gain, the levels or the junctions).
    const bool performance = id != "g" && !isLevel(id) && node->typeId.rfind("utility.", 0) != 0;
    std::vector<MenuEntry> entries{header(moduleTitle(*node)),
        // Modules without a bypass of their own show the item disabled.
        item(1000, "Bypass", ready && bypass != nullptr, bypass && bypass->value != 0),
        // Opens a second, flat menu: a nested submenu did not deliver its choice
        // in Logic (reported by the user; the flat add menu does work there).
        item(1004, "Replace with...", ready && id != "g"), separator()};
    entries.push_back(item(1005, "Channels A-D", ready && performance, node->channels != 0));
    entries.push_back(item(1006, "Ignore Scenes", ready && performance, node->sceneIgnore));
    entries.push_back(separator());
    entries.push_back(item(1001, "Remove", ready && id != "g"));
    return entries;
}
void BesselEditor::showModuleMenu(const std::string &id) {
    junctionDrag_.reset();
    selectModule(id);
    if (!shownNode(id) || !state_.editToken || chooserActive_ || presetDialogOpen_) return;
    popupOf(moduleMenuEntries(id)).showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&moduleButton(id)),
        [safe = juce::Component::SafePointer<BesselEditor>(this), id](int result) {
            if (safe && !safe->closing_ && result > 0) safe->runModuleCommand(id, result);
        });
}
void BesselEditor::runModuleCommand(const std::string &id, int result) {
    // Checked again: the rig may have changed while the menu was open.
    const auto entries = moduleMenuEntries(id);
    if (std::none_of(entries.begin(), entries.end(), [&](const MenuEntry &e) {
            return e.kind == MenuEntry::Kind::item && e.id == result && e.enabled;
        })) {
        assetNote_ = "Processor busy or rig changed. Try again when ready."; // A refusal is never silent.
        refreshFromProcessor();
        return;
    }
    if (result == 1000) { toggleBypass(id); return; }
    if (result == 1004) { showReplaceMenu(id); return; }
    if (result == 1005 || result == 1006) {
        const auto *shown = shownNode(id);
        const bool accepted = result == 1005
            ? processor_.requestEditorChannels(id, shown->channels == 0, *state_.editToken)
            : processor_.requestEditorSceneIgnore(id, !shown->sceneIgnore, *state_.editToken);
        assetNote_ = accepted ? juce::String{} : juce::String("Edit was not accepted. Current rig preserved.");
        refreshFromProcessor();
        return;
    }
    if (result == 1001) {
        // "amp" / "cab" keep their file-picker contract.
        if (id == "amp") requestAssets({}, state_.cabPath);
        else if (id == "cab") requestAssets(state_.ampPath, {});
        else requestGraphEdit({EditorGraphEdit::Kind::remove, id, {}, -1, {}, {}});
    }
}
std::vector<BesselEditor::MenuEntry> BesselEditor::menuEntries(std::size_t menu, const std::string &blockId) const {
    const bool panelsFree = !chooserActive_ && !presetDialogOpen_;
    if (menu == presetMenu)
        return {item(menuPresets, "Presets...", preset_.isEnabled()),
                item(menuSave, "Save", save_.isEnabled()),
                item(menuSaveAs, "Save As...", saveAs_.isEnabled()), separator(),
                item(menuChooseLibrary, "Import library...", library_.isEnabled())};
    if (menu == blockMenu) {
        std::vector<MenuEntry> entries{item(menuUndo, "Undo", undo_.isEnabled(), false, "Cmd+Z"),
                                       item(menuRedo, "Redo", redo_.isEnabled(), false, "Shift+Cmd+Z"), separator()};
        auto module = moduleMenuEntries(blockId);
        if (module.empty()) entries.push_back(header("No module selected"));
        entries.insert(entries.end(), module.begin(), module.end());
        // Moving acts on the selected module, as the inspector's Move buttons.
        const bool selected = !module.empty() && blockId == selected_;
        entries.push_back(separator());
        entries.push_back(item(menuMoveLeft, "Move left", selected && swapPrev_.isVisible() && swapPrev_.isEnabled()));
        entries.push_back(item(menuMoveRight, "Move right", selected && swapNext_.isVisible() && swapNext_.isEnabled()));
        return entries;
    }
    if (menu == toolsMenu)
        return {item(menuTuner, "Tuner", true, tunerOpen_), separator(),
                item(menuControlMap, "Control Map: MIDI, macros, Modifiers, Scene MIDI...", midi_.isEnabled(), mapPanel_.isVisible()),
                item(menuLive, "Live: footswitches, Setlists, Songs, backup...", live_.isEnabled(), livePanel_.isVisible()),
                separator(), item(menuGlobalEq, "Global EQ (this machine)...", true, globalEq_.isVisible()),
                item(menuAudition, "DI Audition", true, audition_.isVisible())};
    if (menu == settingsMenu) {
        const auto global = GlobalSetup().read();
        return {item(menuGlobalSetup, "Global Setup...", panelsFree), separator(), header("Appearance"),
                item(menuNight, "Night", true, global.appearance == Appearance::night),
                item(menuDay, "Day", true, global.appearance == Appearance::day),
                item(menuSystem, "Follow system", true, global.appearance == Appearance::system),
                item(menuCustom, "Custom...", panelsFree, global.appearance == Appearance::custom), separator(),
                header("Window size"),
                item(menuSize100, "100%", true, global.displayScale == 100),
                item(menuSize125, "125%", true, global.displayScale == 125),
                item(menuSize150, "150%", true, global.displayScale == 150)};
    }
    return {};
}
void BesselEditor::showMenu(std::size_t menu) {
    junctionDrag_.reset();
    const auto blockId = selected_;
    popupOf(menuEntries(menu, blockId)).showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&menus_[menu]),
        [safe = juce::Component::SafePointer<BesselEditor>(this), blockId](int result) {
            if (safe && !safe->closing_ && result > 0) safe->runMenuCommand(result, blockId);
        });
}
bool BesselEditor::runMenuCommand(int id, const std::string &blockId) {
    // Checked again when run: the rig may have changed while the menu was open.
    bool found = false;
    for (std::size_t m = 0; m < menuNames.size() && !found; ++m)
        for (const auto &entry : menuEntries(m, blockId))
            if (entry.kind == MenuEntry::Kind::item && entry.id == id && entry.enabled) found = true;
    if (!found) {
        assetNote_ = "Processor busy or rig changed. Try again when ready."; // A refusal is never silent.
        refreshFromProcessor();
        return false;
    }
    if (id >= 1000) { runModuleCommand(blockId, id); return true; }
    switch (id) {
    case menuPresets: showPresets(); break;
    case menuSave: savePreset(); break;
    case menuSaveAs: showSaveAs(); break;
    case menuChooseLibrary: chooseLibrary(); break;
    case menuUndo: requestUndo(false); break;
    case menuRedo: requestUndo(true); break;
    case menuMoveLeft: swapSelected(-1); break;
    case menuMoveRight: swapSelected(1); break;
    case menuTuner: showTuner(!tunerOpen_); break;
    case menuControlMap: toggleMapPanel(); break;
    case menuLive: toggleLivePanel(); break;
    case menuGlobalEq: showGlobalEqPanel(); break;
    case menuAudition: if (audition_.isVisible()) audition_.close(); else audition_.open(); break;
    case menuGlobalSetup: openGlobalSetup(); break;
    case menuNight: storeGlobal([](GlobalSettings &g) { g.appearance = Appearance::night; }); break;
    case menuDay: storeGlobal([](GlobalSettings &g) { g.appearance = Appearance::day; }); break;
    case menuSystem: storeGlobal([](GlobalSettings &g) { g.appearance = Appearance::system; }); break;
    case menuCustom: // Its colours are chosen in Global Setup.
        storeGlobal([](GlobalSettings &g) { g.appearance = Appearance::custom; });
        // Global Setup, where the Custom colours are chosen.
        if (!globalPanel_.isVisible()) showGlobalPanel();
        break;
    case menuSize100: case menuSize125: case menuSize150:
        storeGlobal([id](GlobalSettings &g) { g.displayScale = id == menuSize100 ? 100 : id == menuSize125 ? 125 : 150; });
        break;
    default: return false;
    }
    return true;
}
void BesselEditor::toggleMapPanel() {
    junctionDrag_.reset();
    mapPanel_.setVisible(!mapPanel_.isVisible());
    if (mapPanel_.isVisible()) {
        mapPanel_.sync();
        mapPanel_.toFront(true);
    }
}
void BesselEditor::toggleLivePanel() {
    junctionDrag_.reset();
    livePanel_.setVisible(!livePanel_.isVisible());
    if (livePanel_.isVisible()) {
        livePanel_.sync(state_);
        livePanel_.toFront(true);
    }
}
void BesselEditor::openGlobalSetup() {
    if (setupCallback_) setupCallback_(); // The Standalone reads its device lists now.
    if (!globalPanel_.isVisible()) showGlobalPanel();
}
void BesselEditor::storeGlobal(const std::function<void(GlobalSettings &)> &change) {
    // The same path as Global Setup's own controls.
    GlobalSetup setup;
    auto global = setup.read();
    change(global);
    setup.write(global);
    applyDisplay(global);
    if (globalPanel_.isVisible()) globalPanel_.sync();
}
void BesselEditor::showReplaceMenu(const std::string &id) {
    const auto *node = shownNode(id);
    if (!node || !state_.editToken || chooserActive_ || presetDialogOpen_) return;
    const auto &types = BesselProcessor::editorModuleTypes();
    juce::PopupMenu menu;
    menu.addSectionHeader("Replace " + moduleTitle(*node) + " with");
    addModuleTypes(menu, types, state_.namAvailable, node->typeId);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&moduleButton(id)),
        [safe = juce::Component::SafePointer<BesselEditor>(this), id, types](int result) {
            if (!safe || safe->closing_ || result < 1 || result > static_cast<int>(types.size())) return;
            const auto &type = types[static_cast<std::size_t>(result - 1)];
            safe->withModuleFile(type, [safe, id, typeId = type.typeId](std::string file) {
                if (safe) safe->replaceAndSelect(id, typeId, file);
            });
        });
}
bool BesselEditor::replaceAndSelect(const std::string &id, const std::string &typeId, const std::string &file) {
    // The replacement is a new module with a new identity in the same cell:
    // keep that cell selected.
    const auto *node = shownNode(id);
    const auto slot = node ? node->slot : -1;
    const bool accepted = requestReplaceModule(id, typeId, file);
    if (accepted) { pendingSlot_ = slot; refreshFromProcessor(); }
    return accepted;
}
// The Cab and NAM Amp browsers ----------------------------------------------
int BesselEditor::shelfKind(const EditorNode &node) {
    if (isAmp(node.typeId)) return 0;
    return node.typeId == "cab.ir" || findCabModel(node.typeId) ? 1 : -1;
}
std::string BesselEditor::shelfCurrent(const EditorNode &node) {
    return (shelfKind(node) == 0 || node.typeId == "cab.ir") && !node.assetPath.empty() ? "file:" + node.assetPath : node.typeId;
}
void BesselEditor::fillShelf(int kind) {
    auto &c = shelves_[static_cast<std::size_t>(kind)];
    auto &text = shelfText_[static_cast<std::size_t>(kind)];
    c = ModelCatalogue{kind == 0 ? "NAM capture" : "Cab model", kind == 0 ? "NAM Amp" : "Cab", {"User"}, {}, {}, 0};
    text.clear();
    for (const auto &entry : AssetLibrary().entries(kind == 0 ? AssetLibrary::Kind::nam : AssetLibrary::Kind::ir)) {
        const auto &type = text.emplace_back("file:" + entry.path.toStdString());
        const auto &title = text.emplace_back((juce::String(entry.number).paddedLeft('0', 3) + " " + entry.name +
                                               (entry.exists() ? "" : " (file missing)")).toStdString());
        c.entries.push_back({type, title, entry.number, 0, 0});
        c.lastNumber = std::max(c.lastNumber, entry.number);
    }
}
void BesselEditor::openShelf(const EditorNode &node) {
    const int kind = shelfKind(node);
    fillShelf(kind);
    shownShelf_ = kind;
    const auto noun = juce::String(kind == 0 ? "NAM" : "IR");
    modelBrowser_.openShelf({kind == 0 ? nullptr : modelCatalogueFor(node.typeId), &shelves_[static_cast<std::size_t>(kind)],
                             "Import " + noun + "...", "Export " + noun + "...",
                             [this, kind] { importToShelf(kind); }, [this, kind] { exportFromShelf(kind); }},
                            shelfCurrent(node), modelEditable_);
}
// The selected NAM Amp / Cab IR takes the file; a catalogue cab becomes a Cab IR with it.
void BesselEditor::useFile(const std::string &path) {
    const auto *node = shownNode(selected_);
    if (!node) return;
    if (isAmp(node->typeId) || node->typeId == "cab.ir") {
        const bool accepted = state_.editToken && processor_.requestEditorModuleAsset(selected_, path, *state_.editToken);
        assetNote_ = accepted ? juce::String{} : juce::String("Processor busy or rig changed. Try again when ready.");
        refreshFromProcessor();
    } else {
        replaceAndSelect(selected_, "cab", path);
    }
}
void BesselEditor::importToShelf(int kind) {
    if (chooserActive_ || presetDialogOpen_ || !modelEditable_) return;
    // The module and rig as shown now: a restore or preset load while the dialog is open makes
    // the file go to the library only.
    const auto id = selected_;
    const auto token = state_.editToken;
    chooser_ = std::make_unique<juce::FileChooser>(kind == 0 ? "Import a NAM capture" : "Import an IR (WAV)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), kind == 0 ? "*.nam" : "*.wav");
    chooserActive_ = true;
    refreshFromProcessor();
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe = juce::Component::SafePointer<BesselEditor>(this), kind, id, token](const juce::FileChooser &chooser) {
            if (!safe || safe->closing_) return;
            safe->chooserActive_ = false;
            safe->refreshFromProcessor(); // What may be edited now, with the dialog gone.
            const auto file = chooser.getResult();
            if (file.getFullPathName().isEmpty()) return;
            const auto stored = AssetLibrary().store(kind == 0 ? AssetLibrary::Kind::nam : AssetLibrary::Kind::ir, file);
            // The new file goes to the module it was imported for, if the rig is still the same.
            const bool same = token && safe->state_.editToken == token && safe->selected_ == id && safe->shownNode(id);
            if (same && safe->modelEditable_) safe->useFile((stored ? stored->path : file.getFullPathName()).toStdString());
            else safe->assetNote_ = "Imported to the library; the rig changed meanwhile, so no module took it.";
            if (!stored) safe->assetNote_ = "The library could not keep the file (full, unreadable or not writable).";
            if (const auto *node = safe->shownNode(safe->selected_); node && safe->modelBrowser_.isVisible() && shelfKind(*node) >= 0)
                safe->openShelf(*node);
            safe->refreshFromProcessor();
        });
}
void BesselEditor::exportFromShelf(int kind) {
    const auto *node = shownNode(selected_);
    if (!node || chooserActive_ || presetDialogOpen_ || shelfCurrent(*node).rfind("file:", 0) != 0) return;
    const juce::File source(juce::String(node->assetPath)); // Only a user file: factory cabs are not exported.
    chooser_ = std::make_unique<juce::FileChooser>(kind == 0 ? "Export the NAM capture" : "Export the IR",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(source.getFileName()),
        kind == 0 ? "*.nam" : "*.wav");
    chooserActive_ = true;
    refreshFromProcessor();
    chooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                              juce::FileBrowserComponent::warnAboutOverwriting,
        [safe = juce::Component::SafePointer<BesselEditor>(this), source](const juce::FileChooser &chooser) {
            if (!safe || safe->closing_) return;
            safe->chooserActive_ = false;
            const auto target = chooser.getResult();
            if (target.getFullPathName().isNotEmpty() && target != source)
                safe->assetNote_ = source.copyFileTo(target) ? "Exported to " + target.getFullPathName()
                                                             : juce::String("Export failed: ") + target.getFullPathName();
            safe->refreshFromProcessor();
        });
}
bool BesselEditor::isShunt(std::string_view id) const {
    const auto *node = shownNode(id);
    return node && node->typeId == "utility.shunt";
}
juce::Point<float> BesselEditor::gapPoint(std::int32_t row, std::int32_t gap) {
    return {gridLeft + (static_cast<float>(gap) - .5f) * gridStepX, gridTop + static_cast<float>(row) * gridStepY};
}
std::optional<std::pair<std::int32_t, std::int32_t>> BesselEditor::gapAt(juce::Point<int> position) const {
    const auto design = viewOf(static_cast<float>(getWidth()), static_cast<float>(getHeight())).toDesign(position.toFloat());
    std::optional<std::pair<std::int32_t, std::int32_t>> best;
    float nearest = 11;
    for (std::int32_t row = 0; row < gridRows; ++row) {
        if (state_.tracks[static_cast<std::size_t>(row)].source == TrackSource::none) continue; // Off.
        for (std::int32_t gap = 0; gap <= gridColumns; ++gap)
            if (const auto distance = gapPoint(row, gap).getDistanceFrom(design); distance < nearest) {
                nearest = distance;
                best = std::pair{row, gap};
            }
    }
    return best;
}
namespace {
juce::String trackName(std::int32_t row) { return juce::String::charToString(static_cast<juce::juce_wchar>('A' + row)); }
}
void BesselEditor::showGapMenu(std::int32_t row, std::int32_t gap) {
    if (row < 0 || row >= gridRows || chooserActive_ || presetDialogOpen_) return;
    const bool ready = state_.editToken.has_value() && !state_.editorBusy && !state_.pending && state_.routingLocked.empty();
    const bool splits = std::any_of(state_.junctions.begin(), state_.junctions.end(),
                                    [&](const EditorJunction &j) { return j.split && j.row == row; });
    const bool below = row + 1 < gridRows && state_.tracks[static_cast<std::size_t>(row + 1)].source == TrackSource::none;
    const bool runsOn = state_.tracks[static_cast<std::size_t>(row)].sink == TrackSink::row;
    juce::PopupMenu menu;
    menu.addSectionHeader("Track " + trackName(row) + ", gap " + juce::String(gap));
    menu.addItem(1, row + 1 < gridRows ? "Split to track " + trackName(row + 1) + " below" : juce::String("Split (no track below)"),
                 ready && below && !splits && !runsOn && state_.tracks[static_cast<std::size_t>(row)].source != TrackSource::split);
    const auto at = viewOf(static_cast<float>(getWidth()), static_cast<float>(getHeight())).toScreen(gapPoint(row, gap));
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(
                           localAreaToGlobal(juce::Rectangle<int>(juce::roundToInt(at.x) - 8, juce::roundToInt(at.y) - 8, 16, 16))),
        [safe = juce::Component::SafePointer<BesselEditor>(this), row, gap](int result) {
            if (!safe || safe->closing_ || result != 1) return;
            EditorGraphEdit edit{EditorGraphEdit::Kind::split, {}, {}, -1, {}, {}};
            edit.row = row;
            edit.gap = gap;
            safe->requestGraphEdit(std::move(edit));
        });
}
void BesselEditor::showJunctionMenu(const std::string &id) {
    const auto it = std::find_if(state_.junctions.begin(), state_.junctions.end(),
                                 [&](const EditorJunction &j) { return j.instanceId == id; });
    if (it == state_.junctions.end() || chooserActive_ || presetDialogOpen_) return;
    auto ready = state_.editToken.has_value() && !state_.editorBusy && !state_.pending && state_.routingLocked.empty();
    // What the track below leads on to is chosen first (as the processor refuses otherwise).
    juce::String first;
    if (std::any_of(state_.junctions.begin(), state_.junctions.end(), [&](const EditorJunction &j) { return j.row == it->row + 1; }))
        first = "Remove the Split on track " + trackName(it->row + 1) + " first";
    else if (it->row + 1 < gridRows && state_.tracks[static_cast<std::size_t>(it->row + 1)].sink == TrackSink::row)
        first = "Track " + trackName(it->row + 1) + " runs on below: choose its OUT first";
    ready = ready && first.isEmpty();
    // The modules on the track below: never removed without asking.
    std::size_t below = 0;
    for (const auto &node : state_.nodes)
        if (node.slot >= 0 && gridRow(node.slot) == it->row + 1) ++below;
    juce::PopupMenu menu;
    menu.addSectionHeader(juce::String(it->split ? "Split" : "Merge") + " on track " + trackName(it->row));
    if (first.isNotEmpty()) menu.addItem(99, first, false);
    if (below == 0) menu.addItem(1, "Remove Split", ready);
    else {
        menu.addItem(1, "Remove Split, keep the " + juce::String(below) + " module" + (below == 1 ? "" : "s") + " below (moved into track " +
                            trackName(it->row) + ")", ready);
        menu.addItem(2, "Remove Split and the " + juce::String(below) + " module" + (below == 1 ? "" : "s") + " below", ready);
    }
    const auto point = junctionPoint(id).value_or(gapPoint(it->row, it->gap));
    const auto at = viewOf(static_cast<float>(getWidth()), static_cast<float>(getHeight())).toScreen(point);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(
                           localAreaToGlobal(juce::Rectangle<int>(juce::roundToInt(at.x) - 8, juce::roundToInt(at.y) - 8, 16, 16))),
        [safe = juce::Component::SafePointer<BesselEditor>(this), id](int result) {
            if (!safe || safe->closing_ || result < 1 || result > 2) return;
            EditorGraphEdit edit{EditorGraphEdit::Kind::unsplit, id, {}, -1, {}, {}};
            edit.keep = result == 1;
            safe->requestGraphEdit(std::move(edit));
        });
}
bool BesselEditor::dropJunction(const std::string &id, juce::Point<int> position) {
    const auto token = junctionDrag_ && junctionDrag_->token ? junctionDrag_->token : state_.editToken;
    junctionDrag_.reset();
    repaint();
    const auto it = std::find_if(state_.junctions.begin(), state_.junctions.end(),
                                 [&](const EditorJunction &j) { return j.instanceId == id; });
    if (it == state_.junctions.end() || !token) return false;
    const auto design = viewOf(static_cast<float>(getWidth()), static_cast<float>(getHeight())).toDesign(position.toFloat());
    // The nearest gap of its own track, within half a cell.
    std::int32_t target = -1;
    float nearest = gridStepX / 2;
    for (std::int32_t gap = 0; gap <= gridColumns; ++gap)
        if (const auto d = std::abs(gapPoint(it->row, gap).x - design.x); d < nearest && std::abs(design.y - gapPoint(it->row, gap).y) < gridStepY / 2) {
            nearest = d;
            target = gap;
        }
    if (target < 0 || target == it->gap) return false;
    EditorGraphEdit edit{EditorGraphEdit::Kind::junction, id, {}, -1, {}, {}};
    edit.gap = target;
    presetNote_ = {};
    return sendGraphEdit(std::move(edit), token);
}
bool BesselEditor::requestAuxInput(const std::string &id, const std::string &port, const std::string &source,
                                   const std::string &sourcePort) {
    EditorGraphEdit edit{EditorGraphEdit::Kind::aux, id, source, -1, {}, {}};
    edit.firstPort = port;
    edit.secondPort = sourcePort;
    return requestGraphEdit(std::move(edit));
}
void BesselEditor::syncAux(const EditorNode *selected, bool editable) {
    const auto ports = selected ? auxPorts(selected->typeId) : std::vector<std::string>{};
    for (std::size_t i = 0; i < auxCount; ++i) {
        auto &box = aux_[i];
        const bool shown = i < ports.size();
        box.setVisible(shown);
        if (!shown) { auxPorts_[i].clear(); continue; }
        auxPorts_[i] = ports[i];
        // None, the inputs this format carries, then every module output (the processor refuses a loop).
        std::vector<std::pair<std::string, std::string>> sources{{std::string{}, std::string{}}};
        juce::StringArray names{"None"};
        for (std::int32_t pair = 0; pair < interfacePairs; ++pair) {
            const auto &marker = state_.inputs[static_cast<std::size_t>(pair)];
            if (!marker.available && marker.endpointId.empty()) continue;
            sources.push_back({interfaceEndpointId(true, pair), {}});
            names.add("IN " + juce::String(pair + 1));
        }
        for (const auto &node : state_.nodes) {
            if (node.slot < 0 || node.instanceId == selected->instanceId || node.typeId == "utility.shunt") continue;
            const auto outs = effectPorts(node.typeId).outputs;
            for (const auto out : outs) {
                sources.push_back({node.instanceId, std::string(out)});
                names.add("Track " + trackName(gridRow(node.slot)) + ": " + moduleTitle(node) +
                          (outs.size() > 1 ? " (" + juce::String(std::string(out)) + ")" : juce::String{}));
            }
        }
        std::size_t chosen = 0;
        for (const auto &a : state_.aux)
            if (a.node == selected->instanceId && a.port == ports[i])
                for (std::size_t k = 0; k < sources.size(); ++k) {
                    const bool input = markerOf(state_, a.source).has_value();
                    if (input ? sources[k].first == interfaceEndpointId(true, markerOf(state_, a.source)->pair)
                              : sources[k].first == a.source && sources[k].second == a.sourcePort)
                        chosen = k;
                }
        bool same = box.getNumItems() == names.size();
        for (int k = 0; same && k < names.size(); ++k) same = box.getItemText(k) == names[k];
        if (!same) { // Refilled only when the list changes.
            box.clear(juce::dontSendNotification);
            for (int k = 0; k < names.size(); ++k) box.addItem(names[k], k + 1);
        }
        auxSources_[i] = std::move(sources);
        if (box.getSelectedId() != static_cast<int>(chosen) + 1) box.setSelectedId(static_cast<int>(chosen) + 1, juce::dontSendNotification);
        box.setEnabled(editable);
        box.setTooltip("Aux / Sidechain input (" + juce::String(ports[i]) + "): where it takes its signal from");
    }
}
bool BesselEditor::assignPort(bool input, std::int32_t row, std::int32_t pair) {
    EditorGraphEdit edit{input ? EditorGraphEdit::Kind::input : EditorGraphEdit::Kind::output, {}, {}, -1, {}, {}};
    edit.row = row;
    edit.pair = pair;
    return requestGraphEdit(std::move(edit));
}
void BesselEditor::showPortMenu(bool input, std::int32_t row) {
    if (row < 0 || row >= gridRows || chooserActive_ || presetDialogOpen_) return;
    const auto rows = input ? state_.inputRows : state_.outputRows;
    std::int32_t shownPair = row;
    for (std::int32_t pair = 0; pair < interfacePairs; ++pair)
        if (rows[static_cast<std::size_t>(pair)] == row) shownPair = pair;
    const juce::String side = input ? "IN " : "OUT ";
    const bool ready = state_.editToken.has_value() && !state_.editorBusy && !state_.pending && state_.routingLocked.empty();
    const auto &track = state_.tracks[static_cast<std::size_t>(row)];
    // Flat (a nested submenu did not deliver its choice in Logic): the track's input or its end.
    juce::PopupMenu menu;
    menu.addSectionHeader("Track " + trackName(row) + (input ? ": input" : ": output"));
    if (input && track.source == TrackSource::split) {
        menu.addItem(1, "From the Split on track " + trackName(row - 1) + " (remove the Split to change)", false, true);
    } else if (input) {
        menu.addItem(1, "None (off)", ready, track.source == TrackSource::none);
        for (std::int32_t pair = 0; pair < interfacePairs; ++pair) {
            const auto &shown = state_.inputs[static_cast<std::size_t>(pair)];
            menu.addItem(10 + pair, side + juce::String(pair + 1) + (shown.available ? juce::String{} : " (not carried here)"),
                         ready && shown.available, track.source == TrackSource::input && track.inputPair == pair);
        }
        if (row > 0) menu.addItem(2, "From track " + trackName(row - 1) + " above (in series)", ready, track.source == TrackSource::row);
    } else {
        menu.addItem(1, "None", ready && track.source != TrackSource::none, track.sink == TrackSink::none);
        for (std::int32_t pair = 0; pair < interfacePairs; ++pair) {
            const auto &shown = state_.outputs[static_cast<std::size_t>(pair)];
            menu.addItem(10 + pair, side + juce::String(pair + 1) + (shown.available ? juce::String{} : " (not carried here)"),
                         ready && shown.available && track.source != TrackSource::none,
                         track.sink == TrackSink::output && track.outputPair == pair);
        }
        if (row + 1 < gridRows)
            menu.addItem(2, "To track " + trackName(row + 1) + " below (in series)", ready && track.source != TrackSource::none,
                         track.sink == TrackSink::row);
        if (track.source == TrackSource::split)
            menu.addItem(3, "Merge into track " + trackName(row - 1) + " above", ready, track.sink == TrackSink::merge);
    }
    juce::StringArray channels;
    std::int32_t current = -1;
    if (deviceChannels_.choices && deviceChannels_.start && deviceChannels_.set) {
        channels = deviceChannels_.choices(input, shownPair);
        current = deviceChannels_.start(input, shownPair);
        menu.addSeparator();
        menu.addSectionHeader(side + juce::String(shownPair + 1) + ": sound card channels");
        for (int k = 0; k < channels.size(); ++k) menu.addItem(100 + k, channels[k], true, k == current + 1);
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(localAreaToGlobal(
                           viewOf(static_cast<float>(getWidth()), static_cast<float>(getHeight())).toScreen(juce::Rectangle<float>(
                               (input ? inputX : outputX) - 20, gridTop + static_cast<float>(row) * gridStepY - 20, 40, 40)))),
        [safe = juce::Component::SafePointer<BesselEditor>(this), input, row, shownPair](int result) {
            if (!safe || safe->closing_ || result < 1) return;
            if (result < 100) {
                const auto choice = result >= 10 ? result - 10 : result == 1 ? trackOff : result == 2 ? trackNeighbour : trackMerge;
                if (!safe->assignPort(input, row, choice)) safe->repaint(); // The reason is on the status line.
                return;
            }
            if (safe->deviceChannels_.set) {
                const auto why = safe->deviceChannels_.set(input, shownPair, result - 101);
                safe->assetNote_ = why;
                safe->repaint();
            }
        });
}
void BesselEditor::mouseDown(const juce::MouseEvent &event) {
    if (event.eventComponent != this || !state_.editToken || !state_.routingLocked.empty() || event.mods.isPopupMenu()) return;
    const auto design = viewOf(static_cast<float>(getWidth()), static_cast<float>(getHeight())).toDesign(event.getPosition().toFloat());
    // A Split / Merge under the press may be dragged along its track.
    for (const auto &junction : state_.junctions)
        if (const auto point = junctionPoint(junction.instanceId); point && point->getDistanceFrom(design) <= 9) {
            junctionDrag_ = JunctionDrag{junction.instanceId, design, state_.editToken, false};
            return;
        }
}
void BesselEditor::mouseDrag(const juce::MouseEvent &event) {
    if (!junctionDrag_ || event.eventComponent != this) return;
    junctionDrag_->pointer = viewOf(static_cast<float>(getWidth()), static_cast<float>(getHeight())).toDesign(event.getPosition().toFloat());
    junctionDrag_->moved = junctionDrag_->moved || event.getDistanceFromDragStart() > 4;
    repaint();
}
void BesselEditor::mouseUp(const juce::MouseEvent &event) {
    if (event.eventComponent != this) return;
    // A Split / Merge dragged along its track: dropped on a gap.
    if (junctionDrag_ && junctionDrag_->moved) { dropJunction(junctionDrag_->id, event.getPosition()); return; }
    junctionDrag_.reset();
    if (!event.mouseWasClicked() || !state_.editToken || chooserActive_ || presetDialogOpen_) return;
    const auto design = viewOf(static_cast<float>(getWidth()), static_cast<float>(getHeight())).toDesign(event.getPosition().toFloat());
    // The IN and OUT markers: a track's input and end. A marker with a level selects it (its
    // card holds the level); the menu is on the right-click, or a click on a marker with none.
    for (std::int32_t pair = 0; pair < interfacePairs; ++pair)
        for (const bool input : {true, false}) {
            if (markerPoint(state_, input, pair).getDistanceFrom(design) > 22) continue;
            const Marker marker{input, pair, (input ? state_.inputs : state_.outputs)[static_cast<std::size_t>(pair)]};
            const auto row = static_cast<std::int32_t>((input ? state_.inputRows : state_.outputRows)[static_cast<std::size_t>(pair)]);
            const auto &track = state_.tracks[static_cast<std::size_t>(row)];
            const bool ownsMarker = input ? track.source == TrackSource::input && track.inputPair == pair
                                          : track.sink == TrackSink::output && track.outputPair == pair;
            if (event.mods.isPopupMenu() || !ownsMarker) { showPortMenu(input, row); return; }
            if (pair == 0) {
                if (input) selectModule(inputLevelId);
                else selectOutputLevel();
            } else if (!marker.shown.levelId.empty()) {
                selectModule(marker.shown.levelId);
            } else {
                showPortMenu(input, row);
            }
            return;
        }
    // A Split / Merge: a click selects it (its settings below); its menu is on the right-click.
    for (const auto &junction : state_.junctions)
        if (const auto point = junctionPoint(junction.instanceId); point && point->getDistanceFrom(design) <= 9) {
            if (event.mods.isPopupMenu()) showJunctionMenu(junction.instanceId);
            else selectModule(junction.instanceId);
            return;
        }
    // A gap of a track that is on: offers a Split to the track below.
    if (const auto gap = gapAt(event.getPosition()); gap && state_.routingLocked.empty()) {
        showGapMenu(gap->first, gap->second);
        return;
    }
    const auto slot = cellAt(event.getPosition());
    if (slot < 0) return;
    for (const auto &node : state_.nodes)
        if (node.slot == slot) return;
    // A click selects the empty cell; the menu is on the right-click (or a double-click, or
    // Add module... in the block editor).
    if (event.mods.isPopupMenu()) { showAddMenu(slot); return; }
    selectedCell_ = slot;
    selected_.clear();
    refreshFromProcessor();
    repaint();
}
void BesselEditor::mouseDoubleClick(const juce::MouseEvent &event) {
    if (event.eventComponent != this || !state_.editToken || chooserActive_ || presetDialogOpen_) return;
    const auto slot = cellAt(event.getPosition());
    if (slot < 0 || std::any_of(state_.nodes.begin(), state_.nodes.end(), [&](const EditorNode &n) { return n.slot == slot; }))
        return;
    showAddMenu(slot);
}
double BesselEditor::tapTempoAt(double milliseconds) {
    if (!tapTimes_.empty() && (milliseconds - tapTimes_.back() > 3000 || milliseconds < tapTimes_.back())) tapTimes_.clear();
    tapTimes_.push_back(milliseconds);
    if (tapTimes_.size() > 5) tapTimes_.erase(tapTimes_.begin());
    if (tapTimes_.size() < 2) return 0;
    const auto interval = (tapTimes_.back() - tapTimes_.front()) / static_cast<double>(tapTimes_.size() - 1);
    if (!(interval > 0)) return 0;
    const auto bpm = juce::jlimit(20.0, 300.0, std::round(60000.0 / interval));
    processor_.setTapTempo(bpm);
    shownTempo_ = processor_.tempoInForce();
    repaint();
    return bpm;
}
juce::Point<float> BesselEditor::cellCentre(std::int32_t slot) {
    return {gridLeft + static_cast<float>(gridColumn(slot)) * gridStepX,
            gridTop + static_cast<float>(gridRow(slot)) * gridStepY};
}
std::int32_t BesselEditor::cellAt(juce::Point<int> position) const {
    const auto design = viewOf(static_cast<float>(getWidth()), static_cast<float>(getHeight())).toDesign(position.toFloat());
    const auto x = design.x, y = design.y;
    for (std::int32_t slot = 0; slot < gridSlots; ++slot) {
        const auto centre = cellCentre(slot);
        if (std::abs(x - centre.x) <= gridStepX / 2 && std::abs(y - centre.y) <= gridStepY / 2)
            return slot;
    }
    return -1;
}
BesselEditor::ModuleButton *BesselEditor::moduleAt(juce::Point<int> position,
                                                    const ModuleButton *except) {
    for (auto &button : modules_)
        if (button.get() != except && button->isVisible() && button->getBounds().contains(position))
            return button.get();
    return nullptr;
}
void BesselEditor::beginDrag(ModuleButton &button) {
    // A press alone may be a click that ends a cable here (selectModule); only a
    // drag that starts (dragTo) ends the cable instead.
    dragId_ = button.instanceId;
    dragToken_ = state_.editToken;
    dragging_ = false;
}
void BesselEditor::dragTo(ModuleButton &button, juce::Point<int> position) {
    if (dragId_ != button.instanceId || !dragToken_) return;
    dragging_ = true;
    dragAt_ = position;
    repaint();
}
void BesselEditor::endDrag(ModuleButton &button, juce::Point<int> position) {
    const bool dropped = dragging_ && dragId_ == button.instanceId;
    const auto id = dragId_;
    const auto token = dragToken_;
    dragging_ = false;
    dragId_.clear();
    dragToken_.reset();
    if (!dropped) return;
    repaint();
    if (button.getBounds().contains(position)) return; // Released on itself: no edit.
    // The target decides the meaning: another module swaps signal roles and
    // cells; an empty cell only moves the layout. Nothing else shifts.
    // A drop anywhere in a module's cell, not only on its circle, is a drop
    // on that module; in the dragged module's own cell it is no edit.
    auto *target = moduleAt(position, &button);
    const auto slot = cellAt(position);
    if (!target && slot >= 0)
        for (const auto &node : state_.nodes)
            if (node.slot == slot) {
                if (node.instanceId == id) return;
                target = &moduleButton(node.instanceId);
            }
    if (target)
        sendGraphEdit({EditorGraphEdit::Kind::swap, id, target->instanceId, -1, {}, {}}, token);
    else if (slot >= 0) // An empty cell, on its track or another: the module moves there.
        sendGraphEdit({EditorGraphEdit::Kind::place, id, {}, slot, {}, {}}, token);
}
void BesselEditor::refreshFromProcessor() {
    {
        const auto tempo = processor_.tempoInForce();
        const bool host = processor_.tempoFromHost();
        if (tempo != shownTempo_) shownTempo_ = tempo;
        if (!tempo_.isBeingEdited()) tempo_.setText(juce::String(shownTempo_, 1), juce::dontSendNotification);
        if (host != tempoLocked_ || tempo_.getTooltip().isEmpty()) { // Only on a change (setEditable resets accessibility).
            tempoLocked_ = host;
            tempo_.setEditable(!host, !host, false);
            tempo_.setTooltip(host ? "The host's tempo" : "Click to type the tempo (20-300 BPM)");
            tap_.setEnabled(!host);
            tap_.setTooltip(host ? "Following the host's clock" : "Tap the tempo (used while the host sends none)");
        }
    }
    sendReleases(false);
    checkLearn();
    auto read = processor_.readEditorState();
    // A busy moment keeps what is shown (a stale token is refused by the
    // processor); a processor busy for longer than the limit is shown as such.
    const auto readAt = juce::Time::getMillisecondCounterHiRes();
    if (!read.contended) lastFullReadMs_ = readAt;
    const bool held = holdsBusyRead(read.contended, state_.contended, readAt, lastFullReadMs_);
    if (!held) state_ = std::move(read);
    // A Split / Merge being dragged ends when its rig changed or it is gone.
    if (junctionDrag_ && !held && (!state_.editToken || junctionDrag_->token != state_.editToken ||
                                   !junctionPoint(junctionDrag_->id))) {
        junctionDrag_.reset();
        repaint();
    }
    // The preset library folder chosen last: remembered once it opens,
    // reopened once in a window whose processor has none.
    if (!held && !state_.contended) {
        if (state_.bank) libraryReopened_ = true;
        // Remembered once a folder chosen in this window has opened.
        if (state_.bank && chosenLibrary_.isNotEmpty() &&
            juce::File(juce::String(state_.bankRoot)) == juce::File(chosenLibrary_)) {
            if (chosenLibrary_ != rememberedLibrary_ && AssetLibrary().setPresetLibrary(chosenLibrary_))
                rememberedLibrary_ = chosenLibrary_;
            chosenLibrary_.clear();
        } else if (!state_.bank && !libraryReopened_ && !state_.editorBusy && !state_.pending &&
                   !chooserActive_ && !presetDialogOpen_) {
            // Refused while the processor is busy: tried again next time.
            libraryReopened_ = rememberedLibrary_.isEmpty() || !juce::File(rememberedLibrary_).isDirectory() ||
                processor_.requestEditorBank(rememberedLibrary_.toStdString());
        }
    }
    const bool canUsePresets = !state_.editorBusy && !state_.pending && !chooserActive_ && !presetDialogOpen_;
    library_.setEnabled(canUsePresets);
    preset_.setEnabled(canUsePresets);
    const bool saveReady = canUsePresets && state_.bank && state_.supportedGain &&
        (!state_.prepared || (state_.appliedGain && std::abs(state_.requestedGain - *state_.appliedGain) <= .0001f));
    save_.setEnabled(saveReady);
    saveAs_.setEnabled(saveReady);
    save_.setTooltip(state_.bank ? "Save to the current position, or choose Save As" : "Choose a library folder first");
    saveAs_.setTooltip(state_.bank ? "Save a named preset to one of 120 positions" : "Choose a library folder first");
    // Saved, or another library.
    if (state_.activePresetSlot || !state_.bank || state_.bankRoot != blankRoot_) blankSlot_.reset();
    preset_.setButtonText(state_.activePresetSlot
        ? juce::String(*state_.activePresetSlot + 1).paddedLeft('0', 3) + " / " + juce::String(state_.activePresetName)
        : blankSlot_ ? juce::String(*blankSlot_ + 1).paddedLeft('0', 3) + " / New preset (unsaved)"
        : juce::String("Preset"));
    preset_.setTooltip("Library: " + juce::String(state_.bankRoot) + "\nPreset: " +
                      juce::String(state_.activePresetName) + "\nRig: " + juce::String(state_.rigName));
    settleWaitingChoice(); // Before the note below shows: it may leave one.
    presetState_.setText(presetNote_.isNotEmpty() ? presetNote_ : juce::String(state_.presetStatus), juce::dontSendNotification);
    presetState_.setTooltip(presetState_.getText());
    // The browser's last load done and something else playing since (a footswitch, another
    // load): a click on that preset loads it again.
    if (presetChosen_ && !state_.editorBusy && !state_.pending && state_.activePresetSlot != presetChosen_) presetChosen_.reset();
    if (presetBrowser_.isVisible()) {
        if (!state_.bank) presetBrowser_.setVisible(false); // No library any more.
        else fillPresetBrowser();
    }
    const auto canChoose = state_.assetEditingAvailable && !chooserActive_ && !presetDialogOpen_;
    selectAmp_.setEnabled(canChoose && state_.namAvailable);
    selectCab_.setEnabled(canChoose);
    selectAmp_.setTooltip(state_.namAvailable ? "Pick a NAM capture from the library, or add a file to it" : "NAM backend is not enabled in this build");
    selectCab_.setTooltip("Pick a Cab IR from the library, or add a WAV file to it (mono or stereo, at the processing sample rate)");
    const auto fileLabel = [](juce::Label &label, const std::string &path) {
        label.setText(path.empty() ? "None" : juce::File(juce::String(path)).getFileName(), juce::dontSendNotification);
        label.setTooltip(juce::String(path));
    };
    fileLabel(ampFile_, state_.ampPath);
    fileLabel(cabFile_, state_.cabPath);
    const bool changing = state_.pending || state_.assetLoading;
    const bool showChain = state_.supportedGain || changing;
    syncModuleButtons();
    junctionNodes_.clear();
    for (const auto &junction : state_.junctions)
        if (!junction.parameters.empty())
            junctionNodes_.push_back({junction.instanceId, junction.split ? "utility.split" : "utility.merge", {}, -1,
                                      junction.parameters});
    // A held state predates the edit being waited for: wait for a full reading.
    if (pendingSlot_ >= 0 && state_.editToken && !held) {
        for (const auto &node : state_.nodes)
            if (node.slot == pendingSlot_) selected_ = node.instanceId;
        pendingSlot_ = -1;
    }
    if (!pendingSelect_.empty() && shownNode(pendingSelect_) && state_.editToken && !held) {
        selected_ = std::exchange(pendingSelect_, {});
    }
    // A selected empty cell stays selected while it is empty; otherwise the input level.
    const bool cellStillEmpty = selectedCell_ >= 0 && std::none_of(state_.nodes.begin(), state_.nodes.end(),
        [&](const EditorNode &n) { return n.slot == selectedCell_; });
    if (!cellStillEmpty && selectedCell_ >= 0) { // Filled (Add module...): the new module is selected.
        for (const auto &node : state_.nodes)
            if (node.slot == selectedCell_ && selected_.empty()) selected_ = node.instanceId;
        selectedCell_ = -1;
    }
    if (!changing && (!inspected(selected_) || !showChain)) selected_ = cellStillEmpty && showChain ? std::string{} : std::string("g");
    const auto *selected = inspected(selected_);
    const bool canSelect = state_.supportedGain && !state_.editorBusy && !chooserActive_ && !presetDialogOpen_;
    for (auto &button : modules_) {
        const auto *node = shownNode(button->instanceId);
        const bool level = isLevel(button->instanceId);
        button->setVisible(showChain && node && (node->slot >= 0 || level));
        button->setEnabled(canSelect);
        button->setToggleState(button->instanceId == selected_, juce::dontSendNotification);
        bool bypassed = false;
        if (node)
            for (const auto &parameter : node->parameters)
                bypassed = bypassed || (parameter.id == "bypass" && parameter.value != 0);
        if (button->bypassed != bypassed) { button->bypassed = bypassed; button->repaint(); }
        if (node && level) {
            const auto marker = markerOf(state_, button->instanceId);
            button->setButtonText(marker ? marker->title() : juce::String("IN"));
            button->setName(moduleTitle(*node));
            button->setTooltip(moduleTitle(*node) + ". Click to set it.");
        } else if (node) {
            button->setButtonText(moduleCaption(node->typeId));
            button->setName(moduleTitle(*node) + " module");
            button->setTooltip(moduleTitle(*node) + (bypassed ? " (bypassed)" : "") +
                               ". Click to edit, double-click to bypass, right-click for more. "
                               "Drag to an empty cell to move it there in the chain, or onto another module to swap.");
        }
    }
    const bool selectedAmp = showChain && selected && isAmp(selected->typeId);
    const bool selectedCab = showChain && selected && isCab(selected->typeId);
    const bool levelSelected = isLevel(selected_);
    gain_.setVisible(showChain && levelSelected);
    {
        const auto marker = levelSelected ? markerOf(state_, selected_) : std::nullopt;
        port_.setVisible(showChain && marker.has_value());
        port_.setEnabled(state_.editToken.has_value() && !state_.editorBusy && !state_.pending);
        if (marker) {
            juce::StringArray items;
            for (std::int32_t pair = 0; pair < interfacePairs; ++pair) {
                const auto &shown = (marker->input ? state_.inputs : state_.outputs)[static_cast<std::size_t>(pair)];
                items.add(juce::String(marker->input ? "IN" : "OUT") + juce::String(pair + 1) +
                          (shown.available ? juce::String{} : juce::String(" (not carried here)")));
            }
            bool same = port_.getNumItems() == items.size();
            for (int i = 0; same && i < items.size(); ++i) same = port_.getItemText(i) == items[i];
            if (!same) { // Refilled only when the list changes.
                port_.clear(juce::dontSendNotification);
                for (int i = 0; i < items.size(); ++i) {
                    port_.addItem(items[i], i + 1);
                    port_.setItemEnabled(i + 1, !items[i].endsWith("(not carried here)"));
                }
            }
            if (port_.getSelectedId() != marker->pair + 1) port_.setSelectedId(marker->pair + 1, juce::dontSendNotification);
        }
    }
    ampFile_.setVisible(selectedAmp);
    cabFile_.setVisible(selectedCab);
    if (selectedAmp) fileLabel(ampFile_, selected->assetPath);
    if (selectedCab) fileLabel(cabFile_, selected->assetPath);
    // Choose replaces the file of the picker-managed "amp" / "cab" modules.
    selectAmp_.setVisible(state_.ampPath.empty() || selectedAmp);
    selectCab_.setVisible(state_.cabPath.empty() || selectedCab);
    removeAmp_.setVisible(selectedAmp);
    removeCab_.setVisible(selectedCab);
    // An analyser module: its spectrum on demand; the view goes when its module does.
    const bool matcher = showChain && selected && selected->typeId == "eq.tonematch";
    for (auto &button : toneMatch_) button.setVisible(matcher);
    const bool looper = showChain && selected && selected->typeId == "tool.looper";
    for (auto &button : looper_) button.setVisible(looper);
    for (std::size_t b = 0; b < channels_.size(); ++b) {
        const bool shown = showChain && selected && b < selected->channels;
        channels_[b].setVisible(shown);
        channels_[b].setToggleState(shown && selected->channel == static_cast<std::int32_t>(b), juce::dontSendNotification);
        channels_[b].setEnabled(state_.editToken.has_value() && !chooserActive_ && !presetDialogOpen_);
    }
    const bool analyser = showChain && selected && selected->typeId == "analysis.rta";
    spectrum_.setVisible(analyser);
    if (!analyser_.shown().empty() && !shownNode(analyser_.shown())) analyser_.show({});
    // A Cab's second microphone: its file (Dual pickup on the knobs' second page uses it).
    const bool cabWithMics = selectedCab && selected->typeId == "cab.ir";
    micB_.setVisible(cabWithMics);
    micB_.setEnabled(state_.editToken.has_value() && state_.assetEditingAvailable && !chooserActive_ && !presetDialogOpen_);
    if (cabWithMics) {
        micB_.setButtonText(selected->assetPathB.empty() ? "Mic B..." : "Mic B: " + juce::File(juce::String(selected->assetPathB)).getFileNameWithoutExtension());
        micB_.setTooltip(selected->assetPathB.empty() ? "Choose the second microphone's IR (set Mode to Dual on the knobs' second page to hear it)"
                                                      : "Mic B: " + juce::String(selected->assetPathB));
    }
    removeAmp_.setEnabled(canChoose && (selectedAmp || !state_.ampPath.empty()));
    removeCab_.setEnabled(canChoose && (selectedCab || !state_.cabPath.empty()));
    // Position among the grid modules (the level trims are not swap partners).
    std::ptrdiff_t index = -1, gridModules = 0;
    for (const auto &node : state_.nodes) {
        if (isLevel(node.instanceId)) continue;
        if (node.instanceId == selected_) index = gridModules;
        ++gridModules;
    }
    const bool junctionSelected = selected && !shownNode(selected_);
    const bool canEdit = canSelect && state_.editToken && (index >= 0 || junctionSelected);
    const bool canStep = canSelect && state_.editToken.has_value();
    for (std::size_t i = 0; i < scenes_.size(); ++i) {
        scenes_[i].setEnabled(canStep);
        scenes_[i].setToggleState(state_.scene == static_cast<std::int32_t>(i), juce::dontSendNotification);
    }
    undo_.setEnabled(canStep && state_.canUndo);
    redo_.setEnabled(canStep && state_.canRedo);
    swapPrev_.setVisible(showChain && gridModules > 1);
    swapNext_.setVisible(showChain && gridModules > 1);
    swapPrev_.setEnabled(canEdit && index > 0);
    swapNext_.setEnabled(canEdit && index >= 0 && index + 1 < gridModules);
    inspectorTitle_.setText(showChain && selected_.empty() && selectedCell_ >= 0 ? juce::String("Empty cell")
                            : !showChain || !selected ? "Rig controls unavailable"
                                                    : moduleTitle(*selected) +
                                                          (selected->channels && selected->channel >= 0
                                                               ? juce::String("  |  Channel ") + juce::String::charToString(static_cast<juce::juce_wchar>('A' + selected->channel))
                                                               : juce::String{}) +
                                                          (selected->sceneIgnore ? "  |  Ignores Scenes" : ""),
                            juce::dontSendNotification);
    // A tone match: how much of each side it has captured, and which it is capturing.
    if (showChain && selected && selected->typeId == "eq.tonematch")
        if (const auto reading = processor_.readToneMatch(selected->instanceId))
            inspectorTitle_.setText(inspectorTitle_.getText() + "  |  Ref " + juce::String(reading->referenceSeconds, 1) + " s" +
                                        (reading->capturingReference ? " (capturing)" : "") + ", Local " +
                                        juce::String(reading->localSeconds, 1) + " s" + (reading->capturingLocal ? " (capturing)" : ""),
                                    juce::dontSendNotification);
    // A looper: its transport and loop length beside the title.
    if (showChain && selected && selected->typeId == "tool.looper")
        if (const auto reading = processor_.readLooper(selected->instanceId)) {
            static constexpr std::array<const char *, 5> states{"Empty", "Recording", "Playing", "Overdub", "Stopped"};
            const double rate = processor_.getSampleRate() > 0 ? processor_.getSampleRate() : 48000;
            inspectorTitle_.setText(inspectorTitle_.getText() + "  |  " + states[std::clamp(reading->state, 0, 4)] +
                                        (reading->length ? "  " + juce::String(reading->length / rate, 1) + " s" : juce::String{}),
                                    juce::dontSendNotification);
        }
    // An IN / OUT marker: its level, and beside it the endpoint's settings (IN: jacks and
    // threshold; OUT: Stereo / Mono and Mute).
    const EditorNode *knobNode = levelSelected ? nullptr : selected;
    int knobShift = 0;
    // An OUT marker: its preset settings, or this machine's Global EQ of that output.
    const auto outputMarker = showChain && levelSelected ? markerOf(state_, selected_) : std::nullopt;
    const bool output = outputMarker && !outputMarker->input;
    const bool globalCard = output && outputGlobal_;
    for (std::size_t t = 0; t < outputTabs_.size(); ++t) {
        const bool on = (t == 1) == outputGlobal_;
        outputTabs_[t].setVisible(output);
        outputTabs_[t].setColour(juce::TextButton::buttonColourId, on ? currentPalette().accent : currentPalette().raised);
        outputTabs_[t].setColour(juce::TextButton::textColourOffId, on ? currentPalette().onAccent : currentPalette().text);
    }
    if (globalCard) globalEqCard_.showOutput(static_cast<std::size_t>(std::max(0, outputMarker->pair)));
    if (globalCard != globalEqCard_.isVisible()) globalEqCard_.setVisible(globalCard);
    if (globalCard) gain_.setVisible(false);
    if (levelSelected && !globalCard)
        if (const auto marker = markerOf(state_, selected_))
            if (!marker->shown.parameters.empty()) {
                markerKnobs_ = {marker->shown.endpointId, marker->input ? "utility.input" : "utility.output", {}, -1,
                                marker->shown.parameters};
                knobNode = &markerKnobs_;
                knobShift = 2;
            }
    configureKnobs(knobNode, showChain, knobShift);
    const bool generic = showChain && selected && !levelSelected && !selectedAmp && !selectedCab;
    // A module with models (a head, a drive, a reverb): its card has a button that opens the
    // model browser (too many for a list box).
    // A Cab IR's card can go back to a catalogue cab (its browser's Factory side).
    // A Cab IR and a NAM Amp: their files, in the browser's User side (openShelf).
    const bool customIr = showChain && selected && selectedCab && selected->typeId == "cab.ir";
    const bool namCard = showChain && selected && selectedAmp;
    const bool head = ((generic || customIr) && modelCatalogueFor(selected->typeId) != nullptr) || namCard;
    modelEditable_ = canEdit && (!namCard || state_.namAvailable);
    modelButton_.setVisible(head);
    modelButton_.setEnabled(true); // The browser shows the list even when no choice can be made now.
    if (head)
        for (const auto &type : BesselProcessor::editorModuleTypes())
            if (type.typeId == selected->typeId) modelButton_.setButtonText(juce::String(type.title) + "  ...");
    if (customIr || namCard)
        modelButton_.setButtonText(selected->assetPath.empty() ? juce::String(namCard ? "Choose a capture  ..." : "Choose an IR  ...")
                                   : juce::File(juce::String(selected->assetPath)).getFileNameWithoutExtension() + "  ...");
    {
        const auto place = generic ? blockPlaceOf(selected->typeId) : BlockPlace{};
        const bool kinds = place.group && place.group->kinds.size() > 1;
        kindBox_.setVisible(kinds);
        kindBox_.setEnabled(canEdit);
        if (kinds) {
            bool same = kindBox_.getNumItems() == static_cast<int>(place.group->kinds.size());
            for (int i = 0; same && i < kindBox_.getNumItems(); ++i)
                same = kindBox_.getItemText(i) == juce::String(std::string(place.group->kinds[static_cast<std::size_t>(i)].label));
            if (!same) {
                kindBox_.clear(juce::dontSendNotification);
                for (std::size_t k = 0; k < place.group->kinds.size(); ++k)
                    kindBox_.addItem(juce::String(std::string(place.group->kinds[k].label)), static_cast<int>(k) + 1);
            }
            if (kindBox_.getSelectedId() != place.kind + 1) kindBox_.setSelectedId(place.kind + 1, juce::dontSendNotification);
        }
    }
    if (modelBrowser_.isVisible()) {
        const bool shelf = head && shelfKind(*selected) >= 0;
        if (shelf && modelBrowser_.showsShelf() && shelfKind(*selected) == shownShelf_)
            modelBrowser_.sync(shelfCurrent(*selected), modelEditable_);
        else if (head && !shelf && !modelBrowser_.showsShelf() && modelCatalogueFor(selected->typeId) == modelBrowser_.catalogue())
            modelBrowser_.sync(selected->typeId, canEdit);
        else modelBrowser_.setVisible(false); // Its module is gone or no longer selected.
    }
    removeModule_.setVisible(generic);
    addHere_.setVisible(showChain && selected_.empty() && selectedCell_ >= 0);
    addHere_.setEnabled(state_.editToken.has_value() && !state_.editorBusy && !state_.pending);
    removeModule_.setEnabled(canEdit);
    syncAux(generic ? selected : nullptr, canEdit && state_.routingLocked.empty());
    // The Gain readout line belongs to the host-mapped Gain knob (not to a module with knobs).
    stateLabel_.setVisible(!generic && !selectedAmp && !selectedCab && !selected_.empty());
    juce::String assetStatus;
    if (state_.assetLoading) assetStatus = "Preparing assets... Current chain preserved.";
    else if (state_.editorBusy) assetStatus = juce::String(state_.presetStatus);
    else if (state_.pending) assetStatus = "Waiting for audio from the host to apply this chain (start playback or select the track).";
    else if (!state_.error.empty()) assetStatus = "Error: " + juce::String(state_.error);
    else if (assetNote_.isNotEmpty()) assetStatus = assetNote_;
    else if (!state_.assetEditingAvailable) assetStatus = "This rig cannot be edited here yet.";
    else assetStatus = state_.prepared ? "Assets applied" : "Ready for 48 kHz / audio off";
    // A failed request must not pass unnoticed.
    const bool failed = !state_.assetLoading && !state_.editorBusy && !state_.pending &&
        (!state_.error.empty() || assetNote_.isNotEmpty());
    assetState_.setColour(juce::Label::textColourId, failed ? pal.danger : ink);
    assetState_.setFont(juce::FontOptions(failed ? 15.f : 13.f, failed ? juce::Font::bold : juce::Font::plain));
    assetState_.setText(assetStatus, juce::dontSendNotification);
    assetState_.setTooltip(state_.assetLoading || state_.pending
        ? "Requested NAM: " + juce::String(state_.requestedAmpPath) + "\nRequested IR: " + juce::String(state_.requestedCabPath)
        : assetStatus);
    gain_.setEnabled(state_.supportedGain);
    float shownLevel = state_.requestedGain;
    if (isLevel(selected_) && selected_ != inputLevelId)
        if (const auto *node = shownNode(selected_))
            for (const auto &parameter : node->parameters)
                if (parameter.id == "gain") shownLevel = parameter.value;
    if (!gesture_ && !gain_.isMouseButtonDown()) gain_.setValue(toDb(shownLevel), juce::dontSendNotification);
    juce::String status = "Requested " + number(state_.requestedGain);
    if (!state_.error.empty()) status += "  |  Error: " + juce::String(state_.error);
    else if (state_.assetLoading) status = "Preparing assets - Gain editing paused";
    else if (state_.pending) status = "Applying rig - Gain editing paused";
    else if (!state_.supportedGain) status = "This rig is not supported by the first editor. Gain editing unavailable.";
    else if (!state_.prepared || !state_.appliedGain) status += "  |  Waiting for audio";
    else {
        status += "  |  Applied " + number(*state_.appliedGain);
        if (std::abs(state_.requestedGain - *state_.appliedGain) > .0001f) status += "  |  Pending";
    }
    stateLabel_.setText(status, juce::dontSendNotification);
    // Mutes only while it can be seen: a hidden window never leaves the track silent.
    // (An editor in no window at all, as in tests, counts as seen.)
    processor_.setTunerMuted(tunerMuted_ && isVisible() && (getPeer() == nullptr || isShowing()));
    tunerOverlay_.setVisible(tunerOpen_);
    tunerMute_.setToggleState(tunerMuted_, juce::dontSendNotification);
    tunerMute_.setColour(juce::TextButton::buttonOnColourId, pal.danger);
    if (mapPanel_.isVisible()) mapPanel_.sync();
    if (livePanel_.isVisible()) livePanel_.sync(state_);
    // A footswitch asked for the tuner: the full tuner and Mute, or neither (for the stage).
    const bool toggled = tunerToggles_ && *tunerToggles_ != state_.tunerToggles;
    tunerToggles_ = state_.tunerToggles;
    if (toggled) {
        const bool open = !tunerOpen_;
        tunerMuted_ = open;
        showTuner(open); // Refreshes again, with the count seen.
        return;
    }
    // Always on while the window shows: read at every refresh while the full tuner is open, else ten
    // times a second, less often at high sample rates (the analysis grows with the rate; about
    // 2 ms a read at 48 kHz, 29 ms at 192 kHz in a release build).
    const double every = 100 * juce::jmax(1.0, processor_.getSampleRate() / 48000);
    const bool seen = isVisible() && (getPeer() == nullptr || isShowing());
    if (const auto now = juce::Time::getMillisecondCounterHiRes(); seen && (tunerOpen_ || now - tunerAt_ >= every)) {
        tunerAt_ = now;
        tunerReading_ = processor_.readTuner();
        tuner_.show(tunerReading_);
    }
    auto next = processor_.readMeters();
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (next.sequence == 0) { lastSequence_ = 0; observedCallback_ = false; }
    if (next.sequence != lastSequence_ && next.sequence != 0) {
        lastSequence_ = next.sequence;
        lastCallbackMs_ = now;
        observedCallback_ = true;
    }
    callbackFresh_ = state_.prepared && observedCallback_ && next.sequence != 0 && now - lastCallbackMs_ <= 300;
    meters_ = callbackFresh_ ? next : MeterFrame{};
    meterIn_.setText(callbackFresh_ ? "Peak " + db(meters_.inputPeak) + "\nRMS " + db(meters_.inputRms)
                                  : "No audio callback", juce::dontSendNotification);
    meterOut_.setText(callbackFresh_ ? "Peak " + db(meters_.outputPeak) + "\nRMS " + db(meters_.outputRms)
                                   : "No audio callback", juce::dontSendNotification);
    resized();
    repaint();
}
void BesselEditor::resized() {
    const auto view = viewOf(static_cast<float>(getWidth()), static_cast<float>(getHeight()));
    const auto bounds = [=](juce::Component &c, int x, int y, int w, int h) {
        c.setBounds(view.toScreen(juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                                         static_cast<float>(w), static_cast<float>(h))));
    };
    tunerOverlay_.setBounds(getLocalBounds());
    savePanel_.setBounds(getLocalBounds());
    presetBrowser_.setBounds(getLocalBounds());
    mapPanel_.setBounds(getLocalBounds());
    livePanel_.setBounds(getLocalBounds());
    globalPanel_.setBounds(getLocalBounds());
    // Top row (0-40): brand, menus, Undo / Redo, Tap and its tempo, Library / MIDI / Live, and
    // the tuner at the far right. Preset row (40-92), right above the grid: preset, Save /
    // Save As, Scenes, the NAM / IR libraries, IN / OUT meters. Grid (92-525). Block editor
    // (525-738): identity card, knobs, level and actions. Status line (738-760).
    for (std::size_t m = 0; m < menus_.size(); ++m)
        bounds(menus_[m], 130 + static_cast<int>(m) * 58 + (m > 0 ? 8 : 0), 7, m == settingsMenu ? 62 : 54, 26);
    bounds(undo_, 380, 7, 50, 26);
    bounds(redo_, 434, 7, 50, 26);
    bounds(tap_, 498, 7, 44, 26);
    bounds(library_, 614, 7, 72, 26);
    bounds(midi_, 690, 7, 50, 26);
    bounds(live_, 744, 7, 46, 26);
    bounds(tempo_, 545, 7, 40, 26);
    bounds(tuner_, 798, 7, 130, 26);
    bounds(tunerMute_, 934, 7, 50, 26);
    bounds(preset_, 16, 56, 240, 30);
    bounds(save_, 262, 56, 58, 30);
    bounds(saveAs_, 324, 56, 70, 30);
    for (std::size_t i = 0; i < scenes_.size(); ++i)
        bounds(scenes_[i], 410 + static_cast<int>(i) * 34, 56, 30, 30);
    bounds(meterIn_, 772, 66, 100, 22);
    bounds(meterOut_, 880, 66, 104, 22);
    bounds(presetState_, 16, 740, 360, 18);
    // Block editor. Identity card (12-182): the module, its model or port, its file.
    // The knob card's header (name, Channel, status) is laid out with the knob tabs below.
    bounds(modelButton_, 16, 630, 162, 24);
    bounds(kindBox_, 76, 556, 102, 22); // Right of the badge, under its caption.
    modelBrowser_.setBounds(getLocalBounds());
    bounds(port_, 16, 630, 162, 24);
    bounds(ampFile_, 16, 660, 162, 22);
    bounds(cabFile_, 16, 660, 162, 22);
    const auto *shownSelected = shownNode(selected_);
    // On the selected NAM / Cab module in its card; otherwise in the preset row, to add one.
    if (shownSelected && isAmp(shownSelected->typeId)) bounds(selectAmp_, 16, 688, 80, 26);
    else bounds(selectAmp_, 560, 58, 96, 26);
    if (shownSelected && isCab(shownSelected->typeId)) bounds(selectCab_, 16, 688, 80, 26);
    else bounds(selectCab_, 662, 58, 96, 26);
    bounds(removeAmp_, 100, 688, 78, 26);
    bounds(removeCab_, 100, 688, 78, 26);
    // Knobs (186-856): name above, value below; a cable point's actions, an empty cell's Add.
    for (std::size_t i = 0; i < knobCount; ++i) {
        const auto slot = knobSlot(i);
        // The value box scales with the window, as the rest of the card does.
        knobs_[i].setTextBoxStyle(juce::Slider::TextBoxBelow, false, juce::roundToInt(78 * view.scale),
                                  juce::jmax(10, juce::roundToInt(16 * view.scale)));
        bounds(knobs_[i], slot.getX(), slot.getY(), slot.getWidth(), slot.getHeight());
        bounds(automate_[i], slot.getRight() - 18, slot.getY() - 2, 20, 13);
        bounds(learn_[i], slot.getRight() - 18, slot.getY() + 12, 20, 13);
    }
    bounds(cabStage_, 196, 558, 240, 138); // A catalogue cab's placement: the first three knob columns.
    bounds(peqView_, 196, 558, 404, 138);  // A Parametric EQ's curve: the first five knob columns.
    bounds(globalEqCard_, 196, 556, 660, 140); // An OUT marker's Global EQ: the whole card.
    bounds(outputTabs_[0], 600, 535, 104, 18);
    bounds(outputTabs_[1], 708, 535, 146, 18);
    globalEq_.setBounds(getLocalBounds());
    bounds(audition_, 16, 478, 968, 44); // Under track D's modules, over the grid's foot.
    // The tabs, right of the card's header.
    {
        int right = 850, count = 0;
        for (const auto &tab : knobTabs_) count += tab.isVisible() ? 1 : 0;
        const int each = count > 0 ? juce::jmin(110, 420 / count) : 0;
        for (int t = count; t-- > 0;) {
            bounds(knobTabs_[static_cast<std::size_t>(t)], right - each, 535, each - 4, 18);
            right -= each;
        }
        bounds(inspectorTitle_, 196, 536, count > 0 ? right - 200 : 650, 16);
    }
    for (std::size_t i = 0; i < auxCount; ++i) bounds(aux_[i], 16, 630 + 26 * static_cast<int>(i), 162, 22);
    bounds(addHere_, 196, 586, 190, 30);
    for (std::size_t b = 0; b < looper_.size(); ++b) bounds(looper_[b], 196 + static_cast<int>(b) * 64, 704, 60, 24);
    for (std::size_t b = 0; b < toneMatch_.size(); ++b) bounds(toneMatch_[b], 196 + static_cast<int>(b) * 104, 704, 100, 24);
    bounds(assetState_, 196, 698, 650, 16); // Under the second knob row, above the status.
    bounds(stateLabel_, 196, 714, 650, 16);
    // Level and actions (860-988): an IN / OUT's level, else Channels, pages, extras,
    // bypass, move and remove.
    bounds(gain_, 866, 548, 116, 122);
    for (std::size_t b = 0; b < channels_.size(); ++b) bounds(channels_[b], 864 + static_cast<int>(b) * 30, 548, 28, 24);
    bounds(micB_, 864, 608, 120, 24);
    bounds(spectrum_, 864, 608, 120, 24);
    bounds(bypass_, 864, 638, 120, 24);
    bounds(swapPrev_, 864, 670, 58, 24);
    bounds(swapNext_, 926, 670, 58, 24);
    bounds(removeModule_, 864, 702, 120, 24);
    bounds(convert_, 864, 638, 120, 24); // Where bypass is: a Split / Merge has none.
    bounds(convertNote_, 16, 630, 162, 64); // Where aux inputs are: a Split / Merge has none.
    bounds(analyser_, 16, 98, 968, 422); // Over the grid.
    const int side = juce::jmax(34, juce::roundToInt(48 * view.scale));
    for (auto &button : modules_) {
        const auto *node = shownNode(button->instanceId);
        const auto marker = isLevel(button->instanceId) ? markerOf(state_, button->instanceId) : std::nullopt;
        const auto centre = marker ? markerPoint(state_, marker->input, marker->pair)
                          : cellCentre(node && node->slot >= 0 ? node->slot : 0);
        const auto at = view.toScreen(centre);
        button->setBounds(juce::roundToInt(at.x) - side / 2, juce::roundToInt(at.y) - side / 2, side, side);
    }
    // A replaced head gets a new grid button: keep the open model browser above it (every
    // refresh ends here).
    if (modelBrowser_.isVisible()) modelBrowser_.toFront(false);
}
void BesselEditor::paint(juce::Graphics &g) {
    g.fillAll(paper);
    const auto view = viewOf(static_cast<float>(getWidth()), static_cast<float>(getHeight()));
    g.addTransform(juce::AffineTransform::scale(view.scale).translated(view.x, view.y));
    auto text = [&](juce::String s, float x, float y, float w, float h, float size, bool bold = false) {
        g.setColour(ink);
        g.setFont(juce::FontOptions(juce::jmax(size, 10.0f / viewOf(static_cast<float>(getWidth()), static_cast<float>(getHeight())).scale), bold ? juce::Font::bold : juce::Font::plain));
        g.drawText(s, juce::Rectangle<float>(x, y, w, h), juce::Justification::centredLeft, true);
    };
    const auto caption = [&](juce::String s, float x, float y, float w) {
        g.setColour(pal.muted);
        g.setFont(juce::FontOptions(juce::jmax(10.0f, 10.0f / viewOf(static_cast<float>(getWidth()), static_cast<float>(getHeight())).scale), juce::Font::bold));
        g.drawText(s, juce::Rectangle<float>(x, y, w, 16), juce::Justification::centredLeft, true);
    };
    // Bands across the whole window (the design is centred in it): top row, preset row, block
    // editor and status line; the grid lies on the window colour.
    {
        juce::Graphics::ScopedSaveState screen(g);
        g.addTransform(juce::AffineTransform::translation(-view.x, -view.y).scaled(1.0f / view.scale));
        const auto y = [&](float design) { return view.y + design * view.scale; };
        const auto w = static_cast<float>(getWidth()), h = static_cast<float>(getHeight());
        g.setColour(pal.panel);
        g.fillRect(juce::Rectangle<float>(0, 0, w, y(40)));
        g.fillRect(juce::Rectangle<float>(0, y(40), w, y(92) - y(40)));
        g.fillRect(juce::Rectangle<float>(0, y(525), w, h - y(525)));
        g.setColour(line.withAlpha(.7f));
        for (float at : {40.f, 92.f, 525.f, 738.f}) g.fillRect(juce::Rectangle<float>(0, y(at), w, 1));
    }
    for (float x : {372.f, 490.f, 606.f}) { g.setColour(line); g.drawVerticalLine(juce::roundToInt(x), 12, 28); }
    text("BESSEL", 16, 3, 90, 22, 17, true);
    g.setColour(accent);
    g.fillEllipse(71, 16, 5, 5);
    caption("HANKEL DSP", 16, 22, 110);
    caption("BPM", 586, 12, 20); // Beside the tempo field.
    caption("PRESET", 16, 41, 100);
    caption("SCENE", 410, 41, 100);
    const auto meter = [&](float x, juce::String name, float value) {
        caption(name, x, 44, 40);
        g.setColour(line); g.fillRoundedRectangle(x + 30, 50, 70, 5, 2.5f);
        g.setColour(accent); g.fillRoundedRectangle(x + 30, 50, 70 * juce::jlimit(0.0f, 1.0f, value), 5, 2.5f);
    };
    meter(772, "IN", meters_.inputPeak); meter(880, "OUT", meters_.outputPeak);
    // A rig waiting for the host's next audio block is drawn too, dimmed.
    const bool waiting = !state_.supportedGain && (state_.pending || state_.assetLoading) &&
                         !state_.connections.empty();
    // The hint sits on the status line.
    g.setColour(pal.muted);
    g.setFont(juce::FontOptions(juce::jmax(9.0f, 9.0f / view.scale)));
    g.drawText(state_.supportedGain ? !state_.routingLocked.empty() ? juce::String("Older free-cable routing: plays as it is, routing not editable")
                                    : juce::String("Click: select  |  click a gap: Split  |  drag a module: move / swap  |  IN / OUT: input and end")
               : waiting ? "Waiting for audio from the host to finish loading"
                         : "Rig controls unavailable while loading or unsupported",
               juce::Rectangle<float>(380, 740, 370, 18), juce::Justification::centred, true);
    // Four rows are spatial cells, never simulated physical input/output buses.
    // A cell's position never implies a connection: wires come from the rig.
    if (selectedCell_ >= 0) { // The selected empty cell: an accent ring.
        const auto c = cellCentre(selectedCell_);
        g.setColour(accent);
        g.drawEllipse(c.x - 17, c.y - 17, 34, 34, 2);
    }
    for (std::int32_t slot = 0; slot < gridSlots; ++slot) {
        const auto c = cellCentre(slot);
        g.setColour(line.withAlpha(.6f));
        g.drawEllipse(c.x - 14, c.y - 14, 28, 28, 1);
        g.drawLine(c.x - 4, c.y, c.x + 4, c.y, 1);
        g.drawLine(c.x, c.y - 4, c.x, c.y + 4, 1);
    }
    if (state_.supportedGain || waiting) {
        if (waiting) g.setOpacity(.55f);
        g.setColour(waiting ? accent.withAlpha(.55f) : accent);
        for (const auto &wire : state_.connections) {
            const auto points = wirePoints(wire);
            if (points.empty()) continue;
            juce::Path path;
            path.startNewSubPath(points.front());
            for (std::size_t i = 1; i < points.size(); ++i) path.lineTo(points[i]);
            path = path.createPathWithRoundedCorners(9);
            g.setColour(waiting ? accent.withAlpha(.55f) : accent);
            g.strokePath(path, juce::PathStrokeType(2, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            // Arrowhead where the wire meets a module or OUT: direction is explicit. A cable
            // point (shunt) only carries the cable on, so it takes none.
            const auto end = points.back(), before = points[points.size() - 2];
            const auto length = end.getDistanceFrom(before);
            const bool intoJunction = std::any_of(state_.junctions.begin(), state_.junctions.end(),
                [&](const EditorJunction &j) { return j.instanceId == wire.destinationId; });
            if (length > 1 && !intoJunction && !isShunt(wire.destinationId)) {
                const auto unit = (end - before) / length;
                const auto tip = end - unit * (atOutputMarker(end) ? 21.f : 25.f);
                const juce::Point<float> normal{-unit.y, unit.x};
                juce::Path head;
                head.addTriangle(tip, tip - unit * 8.f + normal * 4.5f, tip - unit * 8.f - normal * 4.5f);
                g.fillPath(head);
            }
        }
        // Tracks that are off: a faint dashed line where their signal would run.
        for (std::int32_t row = 0; row < gridRows; ++row) {
            if (state_.tracks[static_cast<std::size_t>(row)].source != TrackSource::none || !state_.routingLocked.empty()) continue;
            juce::Path rail, dashed;
            const auto y = gridTop + static_cast<float>(row) * gridStepY;
            rail.startNewSubPath(inputX + 22, y);
            rail.lineTo(outputX - 22, y);
            const float dashes[] = {4, 6};
            juce::PathStrokeType(1).createDashedStroke(dashed, rail, dashes, 2);
            g.setColour(line.withAlpha(.8f));
            g.fillPath(dashed);
        }
        // Splits and Merges: a diamond in their gap (S / M), the selected one ringed; one being
        // dragged shows where it would go.
        for (const auto &junction : state_.junctions) {
            const auto point = junctionPoint(junction.instanceId);
            if (!point) continue;
            juce::Path diamond;
            diamond.addQuadrilateral(point->x, point->y - 9, point->x + 9, point->y, point->x, point->y + 9, point->x - 9, point->y);
            g.setColour(waiting ? accent.withAlpha(.55f) : accent);
            g.fillPath(diamond);
            g.setColour(pal.onAccent);
            g.setFont(juce::FontOptions(9.f, juce::Font::bold));
            g.drawText(junction.split ? "S" : "M", juce::Rectangle<float>(point->x - 9, point->y - 9, 18, 18), juce::Justification::centred);
            if (junction.instanceId == selected_) {
                g.setColour(ink);
                g.drawEllipse(juce::Rectangle<float>(26, 26).withCentre(*point), 1.5f);
            }
        }
        if (junctionDrag_ && junctionDrag_->moved)
            if (const auto from = junctionPoint(junctionDrag_->id)) {
                g.setColour(accent);
                g.drawEllipse(juce::Rectangle<float>(18, 18).withCentre({junctionDrag_->pointer.x, from->y}), 1.5f);
            }
        // Tracks fed (ended) in series or by a Split (Merge): a short label at their end instead
        // of an interface marker.
        for (std::int32_t row = 0; row < gridRows; ++row) {
            const auto &track = state_.tracks[static_cast<std::size_t>(row)];
            const auto y = gridTop + static_cast<float>(row) * gridStepY;
            g.setColour(pal.muted);
            g.setFont(juce::FontOptions(10.f, juce::Font::bold));
            if (track.source == TrackSource::row)
                g.drawText("from " + trackName(row - 1), juce::Rectangle<float>(inputX - 30, y - 8, 60, 16), juce::Justification::centred);
            if (track.sink == TrackSink::row)
                g.drawText("to " + trackName(row + 1), juce::Rectangle<float>(outputX - 30, y - 8, 60, 16), juce::Justification::centred);
        }
        // IN1-4 and OUT1-4: filled while in use (IN1 / OUT1 always), an
        // outline while free, faint where this plug-in carries no audio.
        for (std::int32_t pair = 0; pair < interfacePairs; ++pair)
            for (const bool input : {true, false}) {
                const Marker marker{input, pair, (input ? state_.inputs : state_.outputs)[static_cast<std::size_t>(pair)]};
                const auto point = markerPoint(state_, input, pair);
                const bool used = pair == 0 || !marker.shown.endpointId.empty();
                const auto markerRowAt = static_cast<std::size_t>((input ? state_.inputRows : state_.outputRows)[static_cast<std::size_t>(pair)]);
                const auto &track = state_.tracks[markerRowAt];
                if (state_.routingLocked.empty() &&
                    (input ? track.source == TrackSource::row || track.source == TrackSource::split
                           : track.sink == TrackSink::row || track.sink == TrackSink::merge))
                    continue; // Its track takes or sends its signal along the grid: labelled above.

                float level = 1;
                const auto levelId = interfaceLevelId(input, pair);
                if (pair == 0 && input) level = state_.requestedGain;
                else if (const auto *node = shownNode(levelId))
                    for (const auto &parameter : node->parameters)
                        if (parameter.id == "gain") level = parameter.value;
                bool muted = false;
                for (const auto &parameter : marker.shown.parameters)
                    muted |= !input && parameter.id == "mute" && parameter.value != 0;
                const auto colour = muted ? pal.danger : marker.shown.available ? accent : accent.withAlpha(.35f);
                if (used) {
                    g.setColour(muted ? pal.danger : ink); g.setFont(juce::FontOptions(10));
                    g.drawText(muted ? juce::String("MUTED") : levelText(toDb(level)),
                               juce::Rectangle<float>(point.x - 40, point.y + 22, 80, 12), juce::Justification::centred);
                    // This port's level now: a thin bar under its reading.
                    const auto peak = (input ? meters_.inputPairPeaks : meters_.outputPairPeaks)[static_cast<std::size_t>(pair)];
                    const auto fill = juce::jlimit(0.f, 1.f, (juce::Decibels::gainToDecibels(peak, -60.f) + 60.f) / 60.f);
                    g.setColour(line); g.fillRoundedRectangle(point.x - 18, point.y + 36, 36, 3, 1.5f);
                    g.setColour(peak >= 1.f ? pal.danger : accent);
                    if (fill > 0) g.fillRoundedRectangle(point.x - 18, point.y + 36, 36 * fill, 3, 1.5f);
                    g.setColour(colour); g.fillEllipse(point.x - 20, point.y - 20, 40, 40);
                    g.setColour(marker.shown.available ? pal.onAccent : pal.muted);
                } else {
                    g.setColour(colour); g.drawEllipse(point.x - 19, point.y - 19, 38, 38, 1.5f);
                    g.setColour(marker.shown.available ? accent : pal.muted);
                }
                g.setFont(juce::FontOptions(10, juce::Font::bold));
                g.drawText(marker.title(), juce::Rectangle<float>(point.x - 20, point.y - 20, 40, 40),
                           juce::Justification::centred);
            }
        g.setColour(ink);
        g.setFont(juce::FontOptions(juce::jmax(11.0f, 10.0f / viewOf(static_cast<float>(getWidth()), static_cast<float>(getHeight())).scale)));
        for (const auto &node : state_.nodes) {
            if (node.slot < 0 || node.typeId == "utility.shunt") continue;
            const auto c = cellCentre(node.slot);
            const auto title = moduleTitle(node);
            // The name sits on a paper strip so a wire in the gap stays behind it.
            // One column wide; a longer name is shortened.
            const auto room = gridStepX - 4;
            const auto width = juce::jmin(room, juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), title) + 8);
            g.setColour(paper);
            g.fillRect(juce::Rectangle<float>(c.x - width / 2, c.y + 25, width, 16));
            g.setColour(ink);
            g.drawText(title, juce::Rectangle<float>(c.x - room / 2, c.y + 24, room, 18),
                       juce::Justification::centred, true);
            // Its aux inputs: where they come from ("SC: IN 2"), above the module.
            juce::String aux;
            int count = 0;
            for (const auto &a : state_.aux)
                if (a.node == node.instanceId) {
                    ++count;
                    if (const auto marker = markerOf(state_, a.source)) aux = "IN " + juce::String(marker->pair + 1);
                    else if (const auto *source = shownNode(a.source)) aux = moduleCaption(source->typeId);
                }
            if (count > 0) {
                g.setColour(pal.muted);
                g.setFont(juce::FontOptions(9.f, juce::Font::bold));
                g.drawText(count == 1 ? "SC: " + aux : "AUX x" + juce::String(count),
                           juce::Rectangle<float>(c.x - room / 2, c.y - 40, room, 12), juce::Justification::centred, true);
                g.setFont(juce::FontOptions(juce::jmax(11.0f, 10.0f / view.scale)));
            }
        }
        if (!state_.routingLocked.empty()) { // Played as it is: say why its routing is not editable.
            g.setColour(pal.danger);
            g.setFont(juce::FontOptions(11.f, juce::Font::bold));
            g.drawText("Routing locked: " + juce::String(state_.routingLocked), juce::Rectangle<float>(20, 500, 960, 18),
                       juce::Justification::centred, true);
        }
    } else text("The loaded rig cannot be edited here yet.", 30, 301, 700, 30, 16);
    // Block editor: three flat cards (identity, knobs, level and actions).
    const auto card = [&](juce::Rectangle<float> r) { // Flat: the window colour, a hairline.
        g.setColour(paper);
        g.fillRoundedRectangle(r, 8);
        g.setColour(line);
        g.drawRoundedRectangle(r.reduced(.5f), 8, 1);
    };
    card({12, 532, 170, 200});
    card({188, 532, 666, 200});
    card({860, 532, 128, 200});
    {
        // The identity: the selected module's colour and name, or the empty cell.
        const auto *node = shownNode(selected_);
        const auto marker = markerOf(state_, selected_);
        juce::Colour tint = accent;
        juce::String badge;
        if (marker) badge = marker->title(); // An IN / OUT level: the accent, like its marker.
        else if (node && node->typeId != "utility.shunt") { tint = moduleTint(node->typeId, pal); badge = moduleButton(selected_).getButtonText(); }
        else if (node) badge = "+";
        else if (selectedCell_ >= 0) badge = "+";
        const EditorJunction *junction = nullptr;
        for (const auto &j : state_.junctions) if (j.instanceId == selected_) junction = &j;
        if (!node && !marker && junction) badge = junction->split ? "S" : "M"; // A Split / Merge: its letter.
        if (badge.isNotEmpty()) {
            const juce::Rectangle<float> disc(24, 542, 44, 44);
            g.setColour(tint);
            g.fillEllipse(disc);
            g.setColour(textOn(tint));
            g.setFont(juce::FontOptions(juce::jmax(9.0f, 9.0f / view.scale), juce::Font::bold));
            g.drawText(badge.substring(0, 6), disc, juce::Justification::centred, false);
            // The name under the disc.
            const auto name = marker ? juce::String(marker->input ? "Input " : "Output ") + marker->title()
                              : node ? moduleTitle(*node)
                              : junction ? juce::String(junction->split ? "Split" : "Merge") + " (track " +
                                               juce::String::charToString(static_cast<juce::juce_wchar>('A' + junction->row)) + ")"
                                         : juce::String("Empty cell");
            text(name, 16, 594, 162, 22, 14, true);
        }
    }
    if (modelButton_.isVisible()) caption("MODEL", 16, 616, 100);
    if (kindBox_.isVisible()) caption("TYPE", 76, 542, 100);
    if (port_.isVisible()) caption("PORT", 16, 616, 100);
    if (ampFile_.isVisible() || cabFile_.isVisible()) caption("FILE", 16, 646, 100);
    if (gain_.isVisible()) caption("LEVEL", 868, 534, 100);
    g.setColour(ink);
    g.setFont(juce::FontOptions(juce::jmax(11.0f, 10.0f / view.scale)));
    for (std::size_t i = 0; i < knobCount; ++i)
        if (knobs_[i].isVisible()) {
            const auto slot = knobSlot(i).toFloat();
            g.drawText(knobs_[i].getName(), juce::Rectangle<float>(slot.getX(), slot.getY() - 13, 60, 12),
                       juce::Justification::centredLeft, true);
        }
    {
        static constexpr std::array<const char *, 4> names{"Night", "Day", "Follow system", "Custom"};
        g.setColour(pal.muted);
        g.setFont(juce::FontOptions(juce::jmax(10.0f, 10.0f / viewOf(static_cast<float>(getWidth()), static_cast<float>(getHeight())).scale)));
        g.drawText("Appearance: " + juce::String(names[static_cast<std::size_t>(shownAppearance_)]),
                   juce::Rectangle<float>(760, 740, 216, 18), juce::Justification::centredRight, true);
    }
}
void BesselEditor::paintOverChildren(juce::Graphics &g) {
    if (!dragging_) return;
    // Preview only: the rig changes when the processor reports the edit applied.
    const auto *target = moduleAt(dragAt_, nullptr);
    if (target && target->instanceId != dragId_) {
        g.setColour(ink);
        g.drawEllipse(target->getBounds().toFloat().expanded(3), 2);
    } else if (const auto slot = cellAt(dragAt_); slot >= 0 && !target) {
        const auto c = cellCentre(slot);
        const auto at = viewOf(static_cast<float>(getWidth()), static_cast<float>(getHeight())).toScreen(c);
        g.setColour(accent);
        g.drawEllipse(at.x - 18, at.y - 18, 36, 36, 2);
    }
    g.setColour(accent.withAlpha(.55f));
    g.fillEllipse(static_cast<float>(dragAt_.x) - 20, static_cast<float>(dragAt_.y) - 20, 40, 40);
}

// Tuner layer ----------------------------------------------------------------
BesselEditor::TunerOverlay::TunerOverlay(BesselEditor &owner) : owner_(owner) {
    mute_.setComponentID("tunerMute");
    lower_.setComponentID("tunerReferenceDown");
    higher_.setComponentID("tunerReferenceUp");
    mute_.setTooltip("Silence the output (the same Mute as the top bar's)");
    lower_.setTooltip("Lower the reference pitch of A4 by 1 Hz");
    higher_.setTooltip("Raise the reference pitch of A4 by 1 Hz");
    mute_.onClick = [this] { owner_.setTunerMuted(!owner_.tunerMuted_); }; // Shown on / off by sync.
    const auto step = [this](double by) {
        owner_.processor_.setTunerReference(std::round(owner_.processor_.tunerReference()) + by);
        owner_.saveTuner();
        sync();
        repaint();
    };
    lower_.onClick = [step] { step(-1); };
    higher_.onClick = [step] { step(1); };
    close_.setComponentID("tunerClose");
    close_.setTooltip("Close the tuner");
    close_.onClick = [this] { owner_.showTuner(false); };
    for (auto *button : {&mute_, &lower_, &higher_, &close_}) addAndMakeVisible(button);
}
void BesselEditor::showGlobalEqPanel(std::size_t pair) {
    junctionDrag_.reset();
    globalEq_.showOutput(pair);
    globalEq_.setVisible(true);
    globalEq_.toFront(true);
}
void BesselEditor::setGlobalEqSink(std::function<void(std::size_t, const OutputEq &)> sink) {
    globalEq_.onLive = sink;
    globalEqCard_.onLive = std::move(sink);
}
void BesselEditor::setOutputSampleRate(double rate) {
    globalEq_.setSampleRate(rate);
    globalEqCard_.setSampleRate(rate);
}
std::optional<std::size_t> BesselEditor::globalEqEditing() const {
    if (globalEq_.editing()) return globalEq_.output();
    if (globalEqCard_.editing()) return globalEqCard_.output();
    return std::nullopt;
}
void BesselEditor::setOutputSpectrum(std::function<bool(std::size_t, std::vector<float> &, std::vector<float> &)> spectrum) {
    globalEq_.spectrum = spectrum;
    globalEqCard_.spectrum = std::move(spectrum);
}
void BesselEditor::showOutputGlobalEq(bool global) {
    if (global == outputGlobal_) return;
    if (!global) globalEqCard_.cancelDrag();
    outputGlobal_ = global;
    refreshFromProcessor();
}
void BesselEditor::showGlobalPanel() {
    junctionDrag_.reset();
    globalPanel_.sync();
    globalPanel_.setVisible(true);
    globalPanel_.toFront(true);
}
void BesselEditor::timerCallback() {
    followSystemAppearance();
    if (paletteSeen_ != appearanceGeneration()) applyTheme();
    refreshFromProcessor();
}
void BesselEditor::applyTheme() {
    paletteSeen_ = appearanceGeneration();
    applyPalette(look_, pal);
    // Explicit slider colours are copied into a text box when it is made: set them first, as
    // the look-and-feel change below makes the text boxes again.
    std::vector<juce::Slider *> sliders{&gain_};
    for (auto &knob : knobs_) sliders.push_back(&knob);
    for (auto *slider : sliders) {
        slider->setColour(juce::Slider::textBoxTextColourId, ink);
        slider->setColour(juce::Slider::textBoxBackgroundColourId, pal.field);
        slider->setColour(juce::Slider::textBoxOutlineColourId, line);
    }
    setupNote_.setColour(juce::Label::backgroundColourId, pal.field);
    sendLookAndFeelChange();
    // A text field keeps the colour its text was typed in, and its placeholder's: recolour both.
    std::function<void(juce::Component &)> recolour = [&](juce::Component &c) {
        if (auto *field = dynamic_cast<juce::TextEditor *>(&c)) {
            field->applyColourToAllText(field->findColour(juce::TextEditor::textColourId), true);
            if (field->getTextToShowWhenEmpty().isNotEmpty())
                field->setTextToShowWhenEmpty(field->getTextToShowWhenEmpty(), pal.muted);
        }
        for (auto *child : c.getChildren()) recolour(*child);
    };
    recolour(*this);
    for (auto *child : gain_.getChildren())
        if (auto *label = dynamic_cast<juce::Label *>(child)) {
            label->setColour(juce::Label::textColourId, ink);
            label->setColour(juce::Label::textWhenEditingColourId, ink);
            label->setColour(juce::TextEditor::textColourId, ink);
            label->setColour(juce::TextEditor::backgroundColourId, pal.field);
        }
    repaint();
}
void BesselEditor::applyDisplay(const GlobalSettings &g) {
    useAppearance(g);
    if (shownAppearance_ != g.appearance) { shownAppearance_ = g.appearance; repaint(); }
    if (paletteSeen_ != appearanceGeneration()) applyTheme();
    // Only a new size resizes: another Global Setup change leaves a window the user resized.
    if (g.displayScale != displayScale_) {
        displayScale_ = g.displayScale;
        setSize(1000 * displayScale_ / 100, 760 * displayScale_ / 100);
    }
    tunerOverlay_.sync();
    refreshFromProcessor();
}
void BesselEditor::saveTuner() {
    GlobalSetup setup;
    auto global = setup.read();
    global.tunerReference = processor_.tunerReference();
    setup.write(global);
}
void BesselEditor::TunerOverlay::sync() {
    mute_.setToggleState(owner_.tunerMuted_, juce::dontSendNotification);
    const auto reference = owner_.processor_.tunerReference();
    lower_.setEnabled(reference > BesselProcessor::tunerReferenceMin);
    higher_.setEnabled(reference < BesselProcessor::tunerReferenceMax);
}
juce::Rectangle<float> BesselEditor::TunerOverlay::panel() const {
    const auto view = viewOf(static_cast<float>(getWidth()), static_cast<float>(getHeight()));
    return view.toScreen(juce::Rectangle<float>(250, 140, 500, 330)).toFloat(); // In the grid band.
}
void BesselEditor::TunerOverlay::resized() {
    const auto sx = viewOf(static_cast<float>(getWidth()), static_cast<float>(getHeight())).scale, sy = sx;
    const auto area = panel();
    const auto at = [&](juce::Component &c, float x, float w) {
        c.setBounds(juce::Rectangle<float>(area.getX() + x * sx, area.getBottom() - 46 * sy, w * sx, 30 * sy).toNearestInt());
    };
    at(lower_, 24, 30);
    at(higher_, 174, 30);
    at(mute_, 410, 64);
    close_.setBounds(juce::Rectangle<float>(area.getX() + 10 * sx, area.getY() + 10 * sy, 26 * sx, 26 * sy).toNearestInt());
}
void BesselEditor::TunerOverlay::mouseDown(const juce::MouseEvent &event) {
    // Inside the panel a click does nothing; anywhere else it closes the tuner.
    if (!panel().contains(event.position)) owner_.showTuner(false);
}
void BesselEditor::TunerOverlay::paint(juce::Graphics &g) {
    const auto sx = viewOf(static_cast<float>(getWidth()), static_cast<float>(getHeight())).scale, sy = sx;
    const auto green = pal.ok;
    g.fillAll(juce::Colours::black.withAlpha(.12f)); // The editor beneath is not live.
    const auto area = panel();
    g.setColour(pal.panel);
    g.fillRoundedRectangle(area, 10);
    g.setColour(line);
    g.drawRoundedRectangle(area, 10, 1);
    const auto &reading = owner_.tunerReading_;
    const auto centre = area.getCentreX();
    const bool heard = reading.has_value();
    const double cents = heard ? reading->cents : 0;
    const bool inTune = heard && std::abs(cents) <= tunerInTuneCents;
    g.setColour(heard ? (inTune ? green : ink) : line);
    g.setFont(juce::FontOptions(64 * sy, juce::Font::bold));
    g.drawText(heard ? juce::String(reading->note) + juce::String(reading->octave) : juce::String("--"),
               area.withHeight(110 * sy).translated(0, 10 * sy), juce::Justification::centred);
    g.setFont(juce::FontOptions(juce::jmax(11.f, 14 * sy)));
    g.setColour(ink);
    g.drawText(!heard ? juce::String(owner_.state_.prepared ? "Play a single string" : "Tuner needs the host to run audio")
                      : juce::String(cents >= 0 ? "+" : "") + juce::String(cents, 1) + " cents   " +
                            juce::String(reading->hz, 2) + " Hz",
               area.withY(area.getY() + 122 * sy).withHeight(24 * sy), juce::Justification::centred);
    // Scale: 50 cents either side, a tick every 10. The middle lights up green
    // when the note is in tune.
    const float scaleY = area.getY() + 196 * sy, half = 200 * sx;
    if (inTune) {
        g.setColour(green.withAlpha(.22f));
        g.fillRoundedRectangle(centre - half * .12f, scaleY - 26 * sy, half * .24f, 54 * sy, 6);
    }
    g.setColour(line);
    g.fillRect(centre - half, scaleY, 2 * half, 2 * sy);
    for (int tick = -5; tick <= 5; ++tick) {
        g.setColour(tick == 0 && inTune ? green : line);
        g.fillRect(centre + half * static_cast<float>(tick) / 5 - 1, scaleY - (tick == 0 ? 14 : 7) * sy, 2.f, (tick == 0 ? 28 : 14) * sy);
    }
    if (heard) {
        const float x = centre + half * static_cast<float>(juce::jlimit(-50.0, 50.0, cents) / 50);
        g.setColour(inTune ? green : pal.danger);
        g.fillRoundedRectangle(x - 4 * sx, scaleY - 22 * sy, 8 * sx, 46 * sy, 3);
    }
    g.setColour(ink);
    g.setFont(juce::FontOptions(juce::jmax(10.f, 11 * sy)));
    g.drawText("flat", juce::Rectangle<float>(centre - half, scaleY + 22 * sy, 60 * sx, 16 * sy), juce::Justification::centredLeft);
    g.drawText("sharp", juce::Rectangle<float>(centre + half - 60 * sx, scaleY + 22 * sy, 60 * sx, 16 * sy), juce::Justification::centredRight);
    // Reference pitch between its two buttons, and the output choice.
    g.setFont(juce::FontOptions(juce::jmax(11.f, 13 * sy)));
    const auto row = area.getBottom() - 46 * sy;
    g.drawText("A4 = " + juce::String(juce::roundToInt(owner_.processor_.tunerReference())) + " Hz",
               juce::Rectangle<float>(area.getX() + 58 * sx, row, 112 * sx, 30 * sy), juce::Justification::centred);

}
void BesselEditor::showTuner(bool shown) {
    tunerOpen_ = shown;
    tunerOverlay_.sync();
    refreshFromProcessor();
}
void BesselEditor::setTunerMuted(bool muted) {
    tunerMuted_ = muted;
    tunerOverlay_.sync();
    refreshFromProcessor();
}
// A typed tempo: a number of 20-300 BPM is the tap tempo; anything else shows the tempo again.
bool BesselEditor::typeTempo(const juce::String &text) {
    const auto t = text.trim();
    const bool number = t.isNotEmpty() && t.containsOnly("0123456789.") && t.indexOfChar('.') == t.lastIndexOfChar('.');
    const auto bpm = t.getDoubleValue();
    const bool ok = number && !processor_.tempoFromHost() && bpm >= 20 && bpm <= 300;
    if (ok) {
        processor_.setTapTempo(std::round(bpm * 10) / 10);
        tapTimes_.clear();
    }
    shownTempo_ = processor_.tempoInForce();
    tempo_.setText(juce::String(shownTempo_, 1), juce::dontSendNotification);
    return ok;
}
}

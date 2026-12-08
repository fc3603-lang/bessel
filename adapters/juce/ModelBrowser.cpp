#include "ModelBrowser.hpp"
#include "Appearance.hpp"
#include "bessel/modules/cab_models.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace bessel::desktop {
namespace {
// Letters and digits only, lower case: "Lead/Rhythm" and "lead rhythm" compare alike.
juce::String compact(const juce::String &s) {
    juce::String out;
    for (auto c : s.toLowerCase()) if (juce::CharacterFunctions::isLetterOrDigit(c)) out << juce::String::charToString(c);
    return out;
}
// A number range typed as "100-150" (also with "~" or an en dash; "12-" runs to the end): the
// numbers it picks, or {-1, -1}.
std::pair<int, int> rangeIn(const juce::String &query, int lastNumber) {
    const auto q = query.trim().replaceCharacter(L'\u2013', '-').replaceCharacter('~', '-');
    const auto dash = q.indexOfChar('-');
    if (dash <= 0 || !q.containsOnly("0123456789- ")) return {-1, -1};
    const auto a = q.substring(0, dash).trim(), b = q.substring(dash + 1).trim();
    if (!a.containsOnly("0123456789") || !b.containsOnly("0123456789") || a.length() > 4 || b.length() > 4) return {-1, -1};
    const int from = a.getIntValue(), to = b.isEmpty() ? lastNumber : b.getIntValue();
    return {juce::jmin(from, to), juce::jmax(from, to)};
}
// A query of one number ("93", "093"): that number, or -1.
int numberIn(const juce::String &query) {
    const auto q = query.trim();
    return q.isNotEmpty() && q.length() <= 4 && q.containsOnly("0123456789") ? q.getIntValue() : -1;
}
template <typename Model> void addAll(ModelCatalogue &c, std::span<const Model> set, auto group, auto style) {
    for (const auto &m : set) {
        c.entries.push_back({m.typeId, m.title, modelNumber(m.title), group(m), style(m)});
        c.lastNumber = std::max(c.lastNumber, modelNumber(m.title));
    }
}
} // namespace

const ModelCatalogue *modelCatalogueFor(std::string_view typeId) {
    static const ModelCatalogue heads = [] {
        ModelCatalogue c{"Amp model", "Amp", {headGainClasses.begin(), headGainClasses.end()}, {headModelStyles.begin(), headModelStyles.end()}, {}, 0};
        for (const auto set : {legacyHeadModels(), headModels()})
            addAll(c, set, [](const HeadModel &m) { return int{headVoiceGainClass[m.voice]}; }, [](const HeadModel &m) { return int{m.style}; });
        return c;
    }();
    static const ModelCatalogue drives = [] {
        ModelCatalogue c{"Drive model", "Drive", {driveModelGroups.begin(), driveModelGroups.end()}, {driveModelFamilies.begin(), driveModelFamilies.end()}, {}, 0};
        for (const auto set : {driveModels(), legacyDriveModels()})
            addAll(c, set, [](const DriveModel &m) { return int{m.group}; }, [](const DriveModel &m) { return int{m.family}; });
        return c;
    }();
    static const ModelCatalogue reverbs = [] {
        ModelCatalogue c{"Reverb model", "Reverb", {reverbModelGroups.begin(), reverbModelGroups.end()}, {}, {}, 0};
        for (const auto &m : reverbModels()) {
            c.entries.push_back({m.typeId, m.title, modelNumber(m.title), m.group, 0});
            c.lastNumber = std::max(c.lastNumber, modelNumber(m.title));
        }
        // reverb.room (its four spaces switchable) among the rooms.
        c.entries.push_back({"reverb.room", reverbRoomTitle, modelNumber(reverbRoomTitle), 0, 0});
        c.lastNumber = std::max(c.lastNumber, modelNumber(reverbRoomTitle));
        return c;
    }();
    static const ModelCatalogue delays = [] {
        ModelCatalogue c{"Delay model", "Delay", {delayModelGroups.begin(), delayModelGroups.end()}, {}, {}, 0};
        for (const auto &m : delayModels()) {
            c.entries.push_back({m.typeId, m.title, modelNumber(m.title), m.group, 0});
            c.lastNumber = std::max(c.lastNumber, modelNumber(m.title));
        }
        c.entries.push_back({"delay.digital", digitalDelayTitle, modelNumber(digitalDelayTitle), 0, 0}); // Among the digital ones.
        c.lastNumber = std::max(c.lastNumber, modelNumber(digitalDelayTitle));
        return c;
    }();
    const auto simple = [](std::string_view heading, std::string_view menu, auto groups, auto models, std::string_view original, std::string_view title) {
        ModelCatalogue c{heading, menu, {groups.begin(), groups.end()}, {}, {}, 0};
        for (const auto &m : models) {
            c.entries.push_back({m.typeId, m.title, modelNumber(m.title), m.group, 0});
            c.lastNumber = std::max(c.lastNumber, modelNumber(m.title));
        }
        c.entries.push_back({original, title, modelNumber(title), 0, 0});
        c.lastNumber = std::max(c.lastNumber, modelNumber(title));
        return c;
    };
    static const ModelCatalogue choruses = simple("Chorus model", "Chorus", chorusModelGroups, chorusModels(), "modulation.chorus", chorusTitle);
    static const ModelCatalogue flangers = simple("Flanger model", "Flanger", flangerModelGroups, flangerModels(), "modulation.flanger", flangerTitle);
    static const ModelCatalogue phasers = simple("Phaser model", "Phaser", phaserModelGroups, phaserModels(), "modulation.phaser", phaserTitle);
    if (typeId == "modulation.chorus" || typeId.rfind("modulation.chorus.m", 0) == 0) return findModulationModel(typeId) || typeId == "modulation.chorus" ? &choruses : nullptr;
    if (typeId == "modulation.flanger" || typeId.rfind("modulation.flanger.m", 0) == 0) return findModulationModel(typeId) || typeId == "modulation.flanger" ? &flangers : nullptr;
    if (typeId == "modulation.phaser" || findPhaserModel(typeId)) return &phasers;
    // The preset families (wah, compressor, tremolo, gate, enhancer, multitap, matrix, dense).
    static const std::vector<ModelCatalogue> families = [] {
        std::vector<ModelCatalogue> out;
        for (const auto &family : presetFamilies()) {
            ModelCatalogue c{family.heading, family.menuName, {family.groups.begin(), family.groups.end()}, {}, {}, 0};
            for (const auto &m : presetModels())
                if (m.base == family.base) c.entries.push_back({m.typeId, m.title, modelNumber(m.title), m.group, 0});
            c.entries.push_back({family.base, family.title, modelNumber(family.title), 0, 0});
            for (const auto &e : c.entries) c.lastNumber = std::max(c.lastNumber, e.number);
            out.push_back(std::move(c));
        }
        return out;
    }();
    const auto *preset = findPresetModel(typeId);
    for (std::size_t i = 0; i < presetFamilies().size(); ++i)
        if (presetFamilies()[i].base == typeId || (preset && preset->base == presetFamilies()[i].base)) return &families[i];
    // The catalogue cabs by size. A Cab IR module (a file of the user's) belongs here too: its
    // files are the browser's User side, not entries.
    static const ModelCatalogue cabs = [] {
        ModelCatalogue c{"Cab model", "Cab", {cabModelGroups.begin(), cabModelGroups.end()}, {}, {}, 0};
        for (const auto &m : cabModels()) c.entries.push_back({m.typeId, m.title, modelNumber(m.title), m.group, 0});
        for (const auto &e : c.entries) c.lastNumber = std::max(c.lastNumber, e.number);
        return c;
    }();
    if (typeId == "cab.ir" || findCabModel(typeId)) return &cabs;
    if (findHeadModel(typeId)) return &heads;
    if (typeId == "delay.digital" || findDelayModel(typeId)) return &delays;
    if (findDriveModel(typeId)) return &drives;
    if (typeId == "reverb.room" || findReverbModel(typeId)) return &reverbs;
    return nullptr;
}

const std::vector<BlockGroup> &blockGroups() {
    static const std::vector<BlockGroup> groups{
        {"Amp", {{"Amp", "head.clean"}}, false},
        {"NAM Amp", {{"NAM Amp", "amp"}}},
        {"Cab", {{"Cab", "cab.m001"}}},
        {"Drive", {{"Drive", "drive.overdrive"}, {"Dynamic Distortion", "distortion.dynamic"}}, true},
        {"Compressor", {{"Compressor", "dynamics.compressor"}, {"Multiband", "dynamics.multiband"}}, true},
        {"Gate", {{"Gate", "dynamics.gate"}}},
        {"Wah", {{"Wah", "filter.wah"}}, true},
        {"Filter", {{"Filter", "filter.basic"}, {"Formant", "filter.formant"}, {"Resonator", "filter.resonator"}}},
        {"EQ", {{"Parametric", "eq.parametric"}, {"Graphic", "eq.graphic"}}},
        {"Tone Match", {{"Tone Match", "eq.tonematch"}}},
        {"Chorus", {{"Chorus", "modulation.chorus"}}, true},
        {"Flanger", {{"Flanger", "modulation.flanger"}}},
        {"Phaser", {{"Phaser", "modulation.phaser"}}},
        {"Tremolo", {{"Tremolo", "modulation.tremolo"}}},
        {"Rotary", {{"Rotary", "modulation.rotary"}}},
        {"Ring Modulator", {{"Ring Modulator", "modulation.ring"}}},
        {"Delay", {{"Delay", "delay.digital"}, {"Multitap", "delay.multitap"}, {"Ten-Tap", "delay.tentap"},
                   {"Dense", "delay.dense"}, {"Matrix", "delay.matrix"}}, true},
        {"Reverb", {{"Reverb", "reverb.room"}}},
        {"Pitch", {{"Pitch", "pitch.shifter"}}, true},
        {"Synth", {{"Synth", "pitch.synth"}}},
        {"Vocoder", {{"Vocoder", "pitch.vocoder"}}},
        {"Looper", {{"Looper", "tool.looper"}}, true},
        {"Volume/Pan", {{"Volume/Pan", "volume.pan"}}},
        {"Gain", {{"Gain", "utility.gain"}}},
        {"Stereo Enhancer", {{"Stereo Enhancer", "stereo.enhancer"}}},
        {"Spectrum Analyzer", {{"Spectrum Analyzer", "analysis.rta"}}},
        {"Crossover", {{"Crossover", "routing.crossover"}}, true},
        {"Mixer", {{"Mixer", "routing.mixer"}}},
        {"Multiplexer", {{"Multiplexer", "routing.multiplexer"}}},
        {"Send", {{"Send", "routing.send"}}},
        {"Return", {{"Return", "routing.return"}}},
    };
    return groups;
}
bool blockKindHas(const BlockKind &kind, std::string_view typeId) {
    if (typeId == kind.anchor) return true;
    if (kind.anchor == "amp") return typeId.rfind("amp.", 0) == 0; // A NAM module's own type.
    const auto *catalogue = modelCatalogueFor(kind.anchor);
    return catalogue && catalogue == modelCatalogueFor(typeId);
}
BlockPlace blockPlaceOf(std::string_view typeId) {
    for (const auto &group : blockGroups())
        for (std::size_t k = 0; k < group.kinds.size(); ++k)
            if (blockKindHas(group.kinds[k], typeId)) return {&group, static_cast<int>(k)};
    return {};
}

int ModelBrowser::match(const juce::String &query, const juce::String &name) {
    const auto words = juce::StringArray::fromTokens(query.toLowerCase(), " \t", "");
    const auto lower = name.toLowerCase(), squeezed = compact(name);
    int score = 1;
    for (const auto &raw : words) {
        const auto word = compact(raw);
        if (word.isEmpty()) continue;
        const int at = lower.indexOf(raw);
        if (at >= 0) { // The word as it is: best at the start of the name, then of one of its words.
            score += 100 + (at == 0 ? 60 : 0) + (at > 0 && !juce::CharacterFunctions::isLetterOrDigit(lower[at - 1]) ? 40 : 0);
            continue;
        }
        if (squeezed.contains(word)) { score += 80; continue; } // Across spaces or punctuation.
        // Its letters in order and close together (a word of four letters or more: shorter ones
        // would match almost any name), the fewer gaps the better.
        if (word.length() < 4) return 0;
        int best = 0;
        for (int start = squeezed.indexOfChar(word[0]); start >= 0; start = squeezed.indexOfChar(start + 1, word[0])) {
            int from = start + 1, gaps = 0, last = start;
            bool whole = true;
            for (int i = 1; i < word.length(); ++i) {
                const int found = squeezed.indexOfChar(from, word[i]);
                if (found < 0) { whole = false; break; }
                if (found != last + 1) ++gaps;
                last = found;
                from = found + 1;
            }
            if (whole && last - start + 1 <= 2 * word.length()) best = juce::jmax(best, juce::jmax(1, 40 - 8 * gaps));
        }
        if (best == 0) return 0;
        score += best;
    }
    return score;
}

int ModelBrowser::ranges() const {
    // A catalogue that fits on one page (every one since the 12-01 selection) has no ranges.
    return catalogue_ && catalogue_->lastNumber > perPage ? (catalogue_->lastNumber + rangeSize - 1) / rangeSize : 0;
}

std::vector<const ModelEntry *> ModelBrowser::list(const juce::String &query, int group, int style, int range) const {
    struct Scored { const ModelEntry *model; int score; };
    std::vector<Scored> found;
    if (!catalogue_) return {};
    const auto [from, to] = rangeIn(query, catalogue_->lastNumber);
    const int exact = numberIn(query);
    for (const auto &entry : catalogue_->entries) {
        const auto *m = &entry;
        if (group >= 0 && m->group != group) continue;
        if (style >= 0 && m->style != style) continue;
        const int number = m->number;
        if (range > 0 && (number - 1) / rangeSize + 1 != range) continue;
        if (from >= 0) {
            if (number >= from && number <= to) found.push_back({m, 1});
            continue;
        }
        // The name, or the title with its number ("23 rkrvb", "58 clean"); a model whose
        // number is the query ("23") first. Numbers in names ("5152", "801") match as words.
        const int score = juce::jmax(match(query, juce::String(std::string(modelName(m->title)))),
                                     match(query, juce::String(std::string(m->title))));
        if (number == exact) found.push_back({m, score + 1000});
        else if (score > 0) found.push_back({m, score});
    }
    const bool byNumber = from >= 0 || range > 0;
    std::stable_sort(found.begin(), found.end(), [byNumber](const Scored &a, const Scored &b) {
        if (byNumber) return a.model->number < b.model->number;
        if (a.score != b.score) return a.score > b.score;
        const auto name = [](const ModelEntry &m) { return juce::String(std::string(modelName(m.title))); };
        return name(*a.model).compareNatural(name(*b.model), false) < 0;
    });
    std::vector<const ModelEntry *> out;
    for (const auto &f : found) out.push_back(f.model);
    return out;
}

float ModelBrowser::pagewards(const juce::MouseWheelDetails &wheel) {
    // The deltas move the content as the system scrolls it; reversed ("natural") devices report
    // them the other way, so the hand's own direction is the delta unreversed: up and left give
    // positive values, towards the later pages.
    const float delta = std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
    return wheel.isReversed ? -delta : delta;
}

// The pages, side by side, painted rather than built of buttons so that two can show at once
// while they scroll. position_ is in pages; target_ is where it settles.
class ModelBrowser::Grid final : public juce::Component, public juce::TooltipClient, private juce::Timer {
  public:
    explicit Grid(ModelBrowser &owner) : owner_(owner) { setComponentID("modelPage"); }
    float position() const { return position_; }
    int page() const { return juce::roundToInt(scrolling() ? target_ : position_); }
    void jump(int p) { // At once.
        stopTimer();
        gesture_ = false;
        position_ = target_ = static_cast<float>(juce::jlimit(0, owner_.pages() - 1, p));
        scrolled();
    }
    void settleOn(int p) {
        target_ = static_cast<float>(juce::jlimit(0, owner_.pages() - 1, p));
        startTimerHz(60);
    }
    void paint(juce::Graphics &g) override {
        const auto &pal = currentPalette();
        const auto &shown = owner_.shown_;
        const float w = static_cast<float>(getWidth());
        const int first = static_cast<int>(std::floor(position_));
        g.setFont(juce::FontOptions(juce::jlimit(11.0f, 15.0f, cellHeight() * .55f)));
        for (int p = first; p <= first + 1; ++p) {
            if (p < 0 || p >= owner_.pages()) continue;
            const float shift = (static_cast<float>(p) - position_) * w;
            for (int k = 0; k < perPage; ++k) {
                const auto index = static_cast<std::size_t>(p * perPage + k);
                if (index >= shown.size()) break;
                const auto cell = cellBounds(k).translated(shift, 0).reduced(2, 1);
                if (cell.getRight() < 0 || cell.getX() > w) continue;
                const bool on = shown[index]->typeId == owner_.current_, hot = static_cast<int>(index) == hover_;
                g.setColour(on ? pal.accent : hot ? pal.raised.brighter(.15f) : pal.raised);
                g.fillRoundedRectangle(cell, 4);
                g.setColour(pal.line);
                g.drawRoundedRectangle(cell, 4, 1);
                g.setColour(on ? pal.onAccent : owner_.enabled_ ? pal.text : pal.muted);
                g.drawFittedText(juce::String(std::string(shown[index]->title)), cell.toNearestInt().reduced(6, 0),
                                 juce::Justification::centred, 1, .85f);
            }
        }
    }
    juce::String getTooltip() override {
        const int index = indexAt(getMouseXYRelative().toFloat());
        if (index < 0) return {};
        const auto &m = *owner_.shown_[static_cast<std::size_t>(index)];
        const auto &cat = *owner_.catalogue_;
        juce::String kind;
        if (!cat.styles.empty()) kind << juce::String(std::string(cat.styles[static_cast<std::size_t>(m.style)])) << ", ";
        kind << juce::String(std::string(cat.groups[static_cast<std::size_t>(m.group)]));
        return kind + "  |  Click: choose   Right click: choose and close";
    }
    void mouseMove(const juce::MouseEvent &e) override { setHover(indexAt(e.position)); }
    void mouseExit(const juce::MouseEvent &) override { setHover(-1); }
    void mouseDown(const juce::MouseEvent &e) override {
        stopTimer();
        gesture_ = false;
        dragging_ = false;
        pressedAt_ = position_;
        lastX_ = e.position.x;
        lastTime_ = juce::Time::getMillisecondCounterHiRes();
        velocity_ = 0;
    }
    void mouseDrag(const juce::MouseEvent &e) override {
        if (!dragging_ && std::abs(e.getDistanceFromDragStartX()) < 6) return;
        dragging_ = true;
        setHover(-1);
        // The content follows the hand: dragging left brings the next page in.
        moveTo(pressedAt_ - static_cast<float>(e.getDistanceFromDragStartX()) / static_cast<float>(juce::jmax(1, getWidth())));
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (now > lastTime_) velocity_ = static_cast<float>((lastX_ - e.position.x) / (now - lastTime_)) * 1000.0f / static_cast<float>(juce::jmax(1, getWidth()));
        lastX_ = e.position.x;
        lastTime_ = now;
    }
    void mouseUp(const juce::MouseEvent &e) override {
        // A hand that stopped before letting go has no flick left.
        if (juce::Time::getMillisecondCounterHiRes() - lastTime_ > 80) velocity_ = 0;
        if (dragging_) { settle(velocity_); return; }
        const int index = indexAt(e.position);
        settle(0); // A click on a page still settling finishes it.
        if (index >= 0) owner_.choose(static_cast<std::size_t>(index), e.mods.isPopupMenu());
    }
    void mouseWheelMove(const juce::MouseEvent &, const juce::MouseWheelDetails &wheel) override {
        const float d = pagewards(wheel);
        if (!wheel.isSmooth) { // A mouse wheel: a page a notch.
            if (d != 0) settleOn(juce::roundToInt(target_) + (d > 0 ? 1 : -1));
            return;
        }
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (d == 0) return; // A finger resting on the pad (no movement) is not a swipe.
        if (wheel.isInertial) { // The hand has left the pad: settle (once), ignoring the glide.
            if (gesture_) settle(velocity_);
            lastWheel_ = now;
            return;
        }
        if (!gesture_ || now - lastWheel_ > 200) { gesture_ = true; velocity_ = 0; stopTimer(); }
        // The pad's deltas are about 1/512 of a point of finger travel each, so the page moves
        // with the fingers.
        const float pages = d * 512.0f / static_cast<float>(juce::jmax(1, getWidth()));
        moveTo(position_ + pages);
        if (now > lastWheel_) velocity_ = .7f * velocity_ + .3f * pages * 1000.0f / static_cast<float>(juce::jmax(8.0, now - lastWheel_));
        lastWheel_ = now;
        startTimerHz(60); // Settles when the events stop without a glide.
    }

  private:
    float cellHeight() const { return static_cast<float>(getHeight()) / rows; }
    juce::Rectangle<float> cellBounds(int k) const {
        const float w = static_cast<float>(getWidth()) / columns, h = cellHeight();
        return {static_cast<float>(k / rows) * w, static_cast<float>(k % rows) * h, w, h}; // Down, then across.
    }
    int indexAt(juce::Point<float> at) const {
        const int p = juce::roundToInt(position_);
        if (std::abs(position_ - static_cast<float>(p)) > .02f || !getLocalBounds().toFloat().contains(at)) return -1;
        const int column = static_cast<int>(at.x / (static_cast<float>(getWidth()) / columns)),
                  row = static_cast<int>(at.y / cellHeight());
        const auto index = p * perPage + juce::jlimit(0, columns - 1, column) * rows + juce::jlimit(0, rows - 1, row);
        return index < static_cast<int>(owner_.shown_.size()) ? index : -1;
    }
    void setHover(int index) {
        if (index != hover_) { hover_ = index; repaint(); }
    }
    bool scrolling() const { return isTimerRunning() || gesture_ || dragging_; }
    // Past either end it gives a little, then stops.
    void moveTo(float p) {
        position_ = juce::jlimit(-.25f, static_cast<float>(owner_.pages() - 1) + .25f, p);
        target_ = position_;
        scrolled();
    }
    // Nearest page, or the next one along when flicked (velocity: pages a second).
    void settle(float velocity) {
        gesture_ = false;
        dragging_ = false;
        int p = juce::roundToInt(position_);
        if (velocity > .8f) p = static_cast<int>(std::ceil(position_ - .05f));
        if (velocity < -.8f) p = static_cast<int>(std::floor(position_ + .05f));
        settleOn(p);
    }
    void timerCallback() override {
        if (gesture_) { // A pad gesture without a glide ends when its events stop.
            if (juce::Time::getMillisecondCounterHiRes() - lastWheel_ > 120) settle(0);
            return;
        }
        position_ += (target_ - position_) * .3f;
        if (std::abs(target_ - position_) < .002f) { position_ = target_; stopTimer(); }
        scrolled();
    }
    void scrolled() {
        repaint();
        owner_.pageChanged();
    }
    ModelBrowser &owner_;
    float position_{}, target_{}, pressedAt_{}, velocity_{}, lastX_{};
    double lastTime_{}, lastWheel_{};
    bool gesture_{}, dragging_{};
    int hover_{-1};
};

ModelBrowser::ModelBrowser(std::function<void(const std::string &)> choose) : choose_(std::move(choose)) {
    setComponentID("modelBrowser");
    setWantsKeyboardFocus(true);
    search_.setComponentID("modelSearch");
    search_.setTextToShowWhenEmpty("Search by name or number", juce::Colours::grey);
    search_.onTextChange = [this] { update(); grid_->jump(0); };
    search_.onEscapeKey = [this] { setVisible(false); };
    search_.addKeyListener(&pageKeys_); // Page Up / Down turn while typing; the arrows stay the text's.
    addAndMakeVisible(search_);
    styleBox_.setComponentID("modelStyle");
    styleBox_.onChange = [this] { setStyle(styleBox_.getSelectedId() - 2); };
    addAndMakeVisible(styleBox_);
    close_.setComponentID("modelClose");
    close_.onClick = [this] { setVisible(false); };
    addAndMakeVisible(close_);
    factoryTab_.setComponentID("shelfFactory");
    userTab_.setComponentID("shelfUser");
    import_.setComponentID("shelfImport");
    export_.setComponentID("shelfExport");
    factoryTab_.onClick = [this] { if (shelf_.factory) showSide(*shelf_.factory); };
    userTab_.onClick = [this] { if (shelf_.user) showSide(*shelf_.user); };
    import_.onClick = [this] { if (shelf_.onImport) shelf_.onImport(); };
    export_.onClick = [this] { if (shelf_.onExport) shelf_.onExport(); };
    for (auto *b : {&factoryTab_, &userTab_, &import_, &export_}) addChildComponent(*b);
    pageLabel_.setJustificationType(juce::Justification::centredRight);
    for (auto *l : {&pageLabel_, &count_}) addAndMakeVisible(*l);
    grid_ = std::make_unique<Grid>(*this);
    addAndMakeVisible(*grid_);
    update();
}
ModelBrowser::~ModelBrowser() = default;

int ModelBrowser::pages() const { return juce::jmax(1, (static_cast<int>(shown_.size()) + perPage - 1) / perPage); }
int ModelBrowser::page() const { return grid_->page(); }
float ModelBrowser::position() const { return grid_->position(); }
void ModelBrowser::setQuery(const juce::String &q) { // Set without the box's change message.
    search_.setText(q, false);
    update();
    grid_->jump(0);
}
void ModelBrowser::setGroup(int g) { group_ = g; update(); grid_->jump(0); }
void ModelBrowser::rebuild() {
    groupButtons_.clear();
    rangeButtons_.clear();
    styleBox_.clear(juce::dontSendNotification);
    if (!catalogue_) return;
    // Only groups and styles that have models (the 12-01 selection left some empty): no button
    // that would show an empty page. A button keeps its group's index.
    const auto used = [this](bool style, int index) {
        return std::any_of(catalogue_->entries.begin(), catalogue_->entries.end(),
                           [&](const ModelEntry &e) { return (style ? e.style : e.group) == index; });
    };
    for (int i = 0; i <= static_cast<int>(catalogue_->groups.size()) && catalogue_ != shelf_.user; ++i) { // User: no groups.
        if (i > 0 && !used(false, i - 1)) continue;
        auto b = std::make_unique<juce::TextButton>(i == 0 ? juce::String("All") : juce::String(std::string(catalogue_->groups[static_cast<std::size_t>(i - 1)])));
        b->setComponentID("modelGroup" + juce::String(i));
        b->onClick = [this, i] { setGroup(i - 1); };
        b->getProperties().set("group", i - 1);
        addAndMakeVisible(*b);
        groupButtons_.push_back(std::move(b));
    }
    for (int r = 0; ranges() > 0 && catalogue_ != shelf_.user && r <= ranges(); ++r) { // User: library numbers, no ranges.
        auto b = std::make_unique<juce::TextButton>(
            r == 0 ? juce::String("All Nos.")
                   : juce::String((r - 1) * rangeSize + 1).paddedLeft('0', 2) + "-" +
                         juce::String(juce::jmin(r * rangeSize, catalogue_->lastNumber)).paddedLeft('0', 2));
        b->setComponentID("modelRange" + juce::String(r));
        b->onClick = [this, r] { setRange(r); };
        addAndMakeVisible(*b);
        rangeButtons_.push_back(std::move(b));
    }
    styleBox_.addItem("All styles", 1);
    for (std::size_t s = 0; s < catalogue_->styles.size(); ++s)
        if (used(true, static_cast<int>(s))) styleBox_.addItem(juce::String(std::string(catalogue_->styles[s])), static_cast<int>(s) + 2);
    styleBox_.setSelectedId(1, juce::dontSendNotification);
    styleBox_.setVisible(!catalogue_->styles.empty());
    resized();
}
void ModelBrowser::setStyle(int s) {
    style_ = s;
    styleBox_.setSelectedId(s + 2, juce::dontSendNotification);
    update();
    grid_->jump(0);
}
void ModelBrowser::setRange(int r) { range_ = r; update(); grid_->jump(0); }
void ModelBrowser::setPage(int p) { grid_->jump(p); }
void ModelBrowser::turn(int by) { grid_->settleOn(page() + by); }
void ModelBrowser::choose(std::size_t index, bool close) {
    if (!enabled_ || index >= shown_.size()) return;
    const std::string type(shown_[index]->typeId);
    if (type != current_) {
        current_ = type;
        relabel();
        choose_(type);
    }
    if (close) setVisible(false);
}

void ModelBrowser::open(const ModelCatalogue &catalogue, const std::string &currentType, bool enabled) {
    if (shelf_.user) catalogue_ = nullptr; // From a shelf to a catalogue: rebuilt.
    shelf_ = {};
    show(catalogue, currentType, enabled);
}
void ModelBrowser::openShelf(const Shelf &shelf, const std::string &currentType, bool enabled) {
    if (!shelf.user) return;
    shelf_ = shelf;
    import_.setButtonText(shelf.importText);
    export_.setButtonText(shelf.exportText);
    const bool file = currentType.rfind("file:", 0) == 0;
    // The side that holds the current one; refilled (an import may have changed the files).
    const auto &side = file || !shelf.factory ? *shelf.user : *shelf.factory;
    if (&side == shelf.user) catalogue_ = nullptr;
    show(side, currentType, enabled);
}
void ModelBrowser::showSide(const ModelCatalogue &side) {
    if (&side == catalogue_) return;
    show(side, current_, enabled_);
}
void ModelBrowser::show(const ModelCatalogue &catalogue, const std::string &currentType, bool enabled) {
    if (&catalogue != catalogue_) { // Another kind of module: its own filters, cleared.
        catalogue_ = &catalogue;
        group_ = style_ = -1;
        range_ = 0;
        search_.setText({}, false);
        rebuild();
    }
    current_ = currentType;
    enabled_ = enabled;
    update();
    // The page that holds the current model, when it passes the filters.
    int at = 0;
    for (std::size_t i = 0; i < shown_.size(); ++i)
        if (shown_[i]->typeId == current_) at = static_cast<int>(i) / perPage;
    resized(); // The shelf's tabs shown or hidden by update().
    grid_->jump(at);
    setVisible(true);
    toFront(true);
    search_.grabKeyboardFocus();
}
void ModelBrowser::sync(const std::string &currentType, bool enabled) {
    if (currentType == current_ && enabled == enabled_) return;
    current_ = currentType;
    enabled_ = enabled;
    relabel();
}
void ModelBrowser::update() {
    shown_ = list(search_.getText(), group_, style_, range_);
    relabel();
}
void ModelBrowser::relabel() {
    const auto &pal = currentPalette();
    for (std::size_t i = 0; i < groupButtons_.size(); ++i) {
        const bool on = static_cast<int>(groupButtons_[i]->getProperties()["group"]) == group_;
        groupButtons_[i]->setColour(juce::TextButton::buttonColourId, on ? pal.accent : pal.raised);
        groupButtons_[i]->setColour(juce::TextButton::textColourOffId, on ? pal.onAccent : pal.text);
    }
    for (std::size_t r = 0; r < rangeButtons_.size(); ++r) {
        const bool on = static_cast<int>(r) == range_;
        rangeButtons_[r]->setColour(juce::TextButton::buttonColourId, on ? pal.accent : pal.raised);
        rangeButtons_[r]->setColour(juce::TextButton::textColourOffId, on ? pal.onAccent : pal.text);
    }
    const bool userSide = catalogue_ && catalogue_ == shelf_.user, both = shelf_.user && shelf_.factory;
    factoryTab_.setVisible(both);
    userTab_.setVisible(both);
    import_.setVisible(shelf_.user != nullptr);
    export_.setVisible(shelf_.user != nullptr);
    export_.setEnabled(enabled_ && current_.rfind("file:", 0) == 0);
    import_.setEnabled(enabled_);
    for (auto *tab : {&factoryTab_, &userTab_}) {
        const bool on = (tab == &userTab_) == userSide;
        tab->setColour(juce::TextButton::buttonColourId, on ? pal.accent : pal.raised);
        tab->setColour(juce::TextButton::textColourOffId, on ? pal.onAccent : pal.text);
    }
    if (userSide && catalogue_->entries.empty())
        count_.setText("The library is empty: " + shelf_.importText + " adds a file", juce::dontSendNotification);
    else count_.setText(shown_.empty() ? juce::String("No model matches") : juce::String(static_cast<int>(shown_.size())) + " models"
                   + (pages() > 1 ? "  |  Swipe, drag or scroll for more" : "")
                   + (enabled_ ? "  |  Right click: choose and close" : "  |  Wait until the current sound is ready to choose"),
                   juce::dontSendNotification);
    for (auto *l : {&pageLabel_, &count_}) l->setColour(juce::Label::textColourId, pal.muted);
    if (grid_) grid_->repaint();
    pageChanged();
}
void ModelBrowser::pageChanged() {
    if (!grid_) return;
    pageLabel_.setText("Page " + juce::String(juce::jlimit(0, pages() - 1, page()) + 1) + " / " + juce::String(pages()),
                       juce::dontSendNotification);
    repaint(dots_);
}

juce::Rectangle<int> ModelBrowser::panel() const {
    return getLocalBounds().withSizeKeepingCentre(juce::jmin(getWidth() - 20, 960), juce::jmin(getHeight() - 20, 680));
}
void ModelBrowser::paint(juce::Graphics &g) {
    g.fillAll(juce::Colours::black.withAlpha(.45f));
    const auto area = panel().toFloat();
    g.setColour(currentPalette().panel);
    g.fillRoundedRectangle(area, 8);
    g.setColour(currentPalette().line);
    g.drawRoundedRectangle(area, 8, 1);
    g.setColour(currentPalette().text);
    g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
    g.drawText(catalogue_ ? juce::String(std::string(catalogue_->heading)) : juce::String(), area.reduced(20, 14).removeFromTop(26),
               juce::Justification::centredLeft);
    // One dot a page, the one shown filled.
    const int n = pages();
    if (n > 1)
        for (int i = 0; i < n; ++i) {
            const auto dot = juce::Rectangle<float>(8, 8).withCentre({static_cast<float>(dots_.getX()) + 8.0f + 16.0f * static_cast<float>(i),
                                                                      static_cast<float>(dots_.getCentreY())});
            g.setColour(i == page() ? currentPalette().accent : currentPalette().muted.withAlpha(.5f));
            g.fillEllipse(dot);
        }
}
void ModelBrowser::resized() {
    auto area = panel().reduced(20, 14);
    {
        auto top = area.removeFromTop(28);
        top.removeFromLeft(130); // The title.
        close_.setBounds(top.removeFromRight(90).reduced(2, 0));
        search_.setBounds(top.removeFromLeft(juce::jmin(320, top.getWidth())).reduced(2, 0));
        top.removeFromLeft(10);
        import_.setBounds(top.removeFromLeft(juce::jmin(110, top.getWidth())).reduced(2, 0));
        export_.setBounds(top.removeFromLeft(juce::jmin(110, top.getWidth())).reduced(2, 0));
    }
    area.removeFromTop(8);
    if (!rangeButtons_.empty()) { // No row for a catalogue without number ranges.
        auto numbers = area.removeFromTop(28);
        const int each = numbers.getWidth() / juce::jmax(1, static_cast<int>(rangeButtons_.size()));
        for (auto &b : rangeButtons_) b->setBounds(numbers.removeFromLeft(each).reduced(2, 0));
        area.removeFromTop(6);
    }
    {
        auto filters = area.removeFromTop(28);
        // The style list keeps its width; the group buttons share the rest (narrow windows too).
        if (styleBox_.isVisible()) {
            styleBox_.setBounds(filters.removeFromRight(juce::jmin(180, filters.getWidth() / 3)).reduced(2, 0));
            filters.removeFromRight(10);
        }
        if (factoryTab_.isVisible()) {
            factoryTab_.setBounds(filters.removeFromLeft(80).reduced(2, 0));
            userTab_.setBounds(filters.removeFromLeft(70).reduced(2, 0));
            filters.removeFromLeft(14);
        }
        const int each = juce::jmin(96, filters.getWidth() / juce::jmax(1, static_cast<int>(groupButtons_.size())));
        for (auto &b : groupButtons_) b->setBounds(filters.removeFromLeft(each).reduced(2, 0));
    }
    area.removeFromTop(8);
    auto bottom = area.removeFromBottom(28);
    pageLabel_.setBounds(bottom.removeFromRight(100));
    dots_ = bottom.removeFromRight(16 * 8 + 8); // Room for eight pages' dots.
    count_.setBounds(bottom);
    area.removeFromBottom(6);
    grid_->setBounds(area); // Sixteen rows of four fill it.
}
void ModelBrowser::mouseDown(const juce::MouseEvent &e) {
    if (pages() < 2) return;
    const auto at = e.getPosition();
    if (const int dot = (at.x - dots_.getX()) / 16; dots_.contains(at) && dot < pages()) turn(dot - page());
}
bool ModelBrowser::keyPressed(const juce::KeyPress &key) {
    if (key == juce::KeyPress::escapeKey) { setVisible(false); return true; }
    if (key == juce::KeyPress::pageDownKey || key == juce::KeyPress::rightKey) { turn(1); return true; }
    if (key == juce::KeyPress::pageUpKey || key == juce::KeyPress::leftKey) { turn(-1); return true; }
    return false;
}
} // namespace bessel::desktop

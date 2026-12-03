#include "LivePanel.hpp"
#include "GlobalSetup.hpp"
#include "Appearance.hpp"
#include <algorithm>
#include <cmath>
#include <regex>

namespace bessel::desktop {
namespace {
constexpr std::array<std::uint32_t, 6> palette{0xff5a6b7d, 0xff2f7d5b, 0xffb5552b, 0xff8a3fa0, 0xffc49a1a, 0xff2b6cb5};
juce::String slotName(const EditorState &s, std::uint32_t slot) {
    auto text = juce::String(slot + 1).paddedLeft('0', 3);
    if (s.bank && slot < presetBankSlotCount && s.bank->slots[slot]) return text + " " + juce::String(s.bank->slots[slot]->name);
    return text + " (empty)";
}
const EditorParameter *parameterOf(const EditorState &s, const ParameterAddress &a) {
    for (const auto &node : s.nodes)
        if (node.instanceId == a.instanceId)
            for (const auto &p : node.parameters)
                if (p.id == a.parameterId) return &p;
    return nullptr;
}
juce::String moduleName(const EditorState &s, const std::string &id) {
    for (const auto &node : s.nodes)
        if (node.instanceId == id) return editorModuleTitle(node.instanceId, node.typeId);
    return juce::String(id);
}
// A whole number in [low, high] typed in a field, or nullopt (empty text: `empty`).
std::optional<int> typedInteger(const juce::String &text, int low, int high, std::optional<int> empty) {
    const auto t = text.trim();
    if (t.isEmpty()) return empty;
    if (!std::regex_match(t.toStdString(), std::regex("[0-9]{1,3}"))) return std::nullopt;
    const int v = t.getIntValue();
    return v >= low && v <= high ? std::optional{v} : std::nullopt;
}
std::optional<float> typedNumber(const juce::String &text) {
    const auto t = text.trim().toStdString();
    if (!std::regex_match(t, std::regex("-?[0-9]+(\\.[0-9]+)?"))) return std::nullopt;
    return juce::String(t).getFloatValue();
}
// Return commits and leaves the field (so the rows follow the state again); so does leaving it.
void commitOn(juce::TextEditor &field, std::function<void()> commit) {
    field.onReturnKey = [commit] {
        commit();
        juce::Component::unfocusAllComponents();
    };
    field.onFocusLost = commit;
}
} // namespace

// Click: its press action; mouse held down holdMilliseconds: its hold action; right-click: set-up.
class LivePanel::SwitchButton final : public juce::TextButton {
  public:
    SwitchButton(LivePanel &owner, std::size_t k) : owner_(owner), k_(k) {
        setComponentID("footswitch" + juce::String(static_cast<int>(k) + 1));
    }
    void mouseDown(const juce::MouseEvent &e) override {
        if (e.mods.isPopupMenu()) { owner_.showSwitchMenu(k_); return; }
        downAt_ = juce::Time::getMillisecondCounterHiRes();
        juce::TextButton::mouseDown(e);
    }
    void mouseUp(const juce::MouseEvent &e) override {
        juce::TextButton::mouseUp(e);
        if (e.mods.isPopupMenu() || downAt_ < 0) return;
        const bool hold = juce::Time::getMillisecondCounterHiRes() - downAt_ >= holdMilliseconds;
        downAt_ = -1;
        if (!isMouseOver(true)) return;
        std::string why;
        if (!owner_.processor_.requestEditorSwitch(k_, hold, &why) && !why.empty()) owner_.say(why);
        owner_.refreshSoon();
    }

  private:
    LivePanel &owner_;
    std::size_t k_;
    double downAt_{-1};
};
struct LivePanel::EntryRow {
    juce::Label text;
    juce::TextButton play{"Play"}, up{"Up"}, down{"Down"}, remove{"Remove"};
};
struct LivePanel::SectionRow {
    juce::TextEditor name;
    juce::String nameShown;
    juce::ComboBox preset, scene;
    juce::TextButton play{"Play"}, up{"Up"}, down{"Down"}, remove{"Remove"};
};
struct LivePanel::ControlRow {
    juce::TextEditor label, low, high;
    std::array<juce::String, 3> shown;
    juce::Slider value;
    juce::TextButton remove{"Remove"};
};

LivePanel::LivePanel(BesselProcessor &processor, std::function<void()> refresh)
    : processor_(processor), refresh_(std::move(refresh)) {
    setComponentID("livePanel");
    setAlwaysOnTop(true);
    close_.setComponentID("liveClose");
    close_.onClick = [this] { setVisible(false); };
    addAndMakeVisible(close_);
    addAndMakeVisible(viewport_);
    viewport_.setViewedComponent(&content_, false);
    viewport_.setScrollBarsShown(true, false);
    statusLabel_.setComponentID("liveStatus");
    lookAndFeelChanged();
    addAndMakeVisible(statusLabel_);
    const auto title = [this](juce::Label &label, const char *text) {
        label.setText(text, juce::dontSendNotification);
        label.setFont(juce::FontOptions(14.0f, juce::Font::bold));
        content_.addAndMakeVisible(label);
    };
    title(switchesTitle_, "Footswitches: click to press, hold the mouse down for the hold action, right-click to set up");
    title(footTitle_, "Foot controller: MIDI channel and the CC each switch sends (empty: none)");
    title(setlistTitle_, "Setlist");
    title(songsTitle_, "Songs: each section plays a preset position in a Scene");
    title(controlsTitle_, "Performance page of this sound: the controls to reach live, within their limits");
    // Footswitches.
    layout_.setComponentID("liveLayout");
    layout_.onChange = [this] {
        const auto id = layout_.getSelectedId();
        if (id == 1000) { // New layout.
            auto next = set_;
            if (next.layouts.size() >= maxLayouts) { say("At most 16 layouts"); return; }
            next.layouts.push_back({"Layout " + std::to_string(next.layouts.size() + 1), {FootswitchPage{}}});
            if (send(std::move(next)))
                processor_.requestEditorFootLayout(static_cast<std::uint32_t>(set_.layouts.size() - 1), 0);
        } else if (id > 0) processor_.requestEditorFootLayout(static_cast<std::uint32_t>(id - 1), 0);
        refreshSoon();
    };
    pageLabel_.setComponentID("livePage");
    pageLabel_.setJustificationType(juce::Justification::centred);
    const auto page = [this](SwitchAction a) { processor_.requestEditorSwitchAction({a, 0, {}}); refreshSoon(); };
    pagePrev_.onClick = [page] { page(SwitchAction::previousPage); };
    pageNext_.onClick = [page] { page(SwitchAction::nextPage); };
    addPage_.setComponentID("liveAddPage");
    addPage_.onClick = [this] {
        if (state_.footLayout >= set_.layouts.size()) return;
        auto next = set_;
        auto &pages = next.layouts[state_.footLayout].pages;
        if (pages.size() >= maxLayoutPages) { say("At most 8 pages"); return; }
        pages.push_back({});
        const auto layout = state_.footLayout;
        if (send(std::move(next)) && layout < set_.layouts.size())
            processor_.requestEditorFootLayout(layout, static_cast<std::uint32_t>(set_.layouts[layout].pages.size() - 1));
        refreshSoon();
    };
    removePage_.setComponentID("liveRemovePage");
    removePage_.onClick = [this] {
        if (state_.footLayout >= set_.layouts.size()) return;
        auto next = set_;
        auto &layouts = next.layouts;
        auto &pages = layouts[state_.footLayout].pages;
        const auto removedPage = state_.footPage;
        if (pages.size() > 1) {
            pages.erase(pages.begin() + removedPage);
            // Aliases on this layout: to the removed page gone, to later pages moved up.
            for (auto &page : pages)
                for (auto &sw : page.switches)
                    for (auto *b : {&sw.press, &sw.hold})
                        if (b->action == SwitchAction::alias) {
                            const auto p = b->number / switchesPerPage;
                            if (p == removedPage) *b = {};
                            else if (p > removedPage) b->number -= static_cast<std::uint32_t>(switchesPerPage);
                        }
        } else { // The last page: the layout goes, and the presets that showed it show the startup one.
            const auto gone = state_.footLayout;
            layouts.erase(layouts.begin() + gone);
            std::erase_if(next.presetLayouts, [gone](const PerformanceSet::PresetLayout &o) { return o.layout == gone; });
            for (auto &o : next.presetLayouts)
                if (o.layout > gone) --o.layout;
            if (next.startupLayout == gone || next.startupLayout >= layouts.size()) next.startupLayout = 0;
            else if (next.startupLayout > gone) --next.startupLayout;
        }
        send(std::move(next));
        refreshSoon();
    };
    for (auto *c : std::initializer_list<juce::Component *>{&layout_, &pageLabel_, &pagePrev_, &pageNext_, &addPage_,
                                                            &removePage_, &footChannel_})
        content_.addAndMakeVisible(c);
    for (int ch = 1; ch <= 16; ++ch) footChannel_.addItem("Channel " + juce::String(ch), ch);
    startupLayout_.setComponentID("liveStartupLayout");
    startupLayout_.setTooltip("The layout a window opens with, and the one presets without their own show");
    startupLayout_.onChange = [this] {
        const auto id = startupLayout_.getSelectedId();
        if (id <= 0 || static_cast<std::size_t>(id - 1) >= set_.layouts.size()) return;
        auto next = set_;
        next.startupLayout = static_cast<std::uint32_t>(id - 1);
        send(std::move(next));
    };
    presetLayout_.setComponentID("livePresetLayout");
    presetLayout_.setTooltip("The layout shown whenever this preset position is loaded");
    presetLayout_.onChange = [this] {
        if (!state_.activePresetSlot) return;
        const auto slot = *state_.activePresetSlot;
        const auto id = presetLayout_.getSelectedId();
        auto next = set_;
        std::erase_if(next.presetLayouts, [slot](const PerformanceSet::PresetLayout &o) { return o.slot == slot; });
        if (id > 1 && static_cast<std::size_t>(id - 2) < set_.layouts.size())
            next.presetLayouts.push_back({slot, static_cast<std::uint32_t>(id - 2)});
        send(std::move(next));
    };
    content_.addAndMakeVisible(startupLayout_);
    content_.addAndMakeVisible(presetLayout_);
    footChannel_.setComponentID("liveFootChannel");
    footChannel_.onChange = [this] { commitFootControllers(); };
    for (std::size_t k = 0; k < switchesPerPage; ++k) {
        switches_[k] = std::make_unique<SwitchButton>(*this, k);
        content_.addAndMakeVisible(*switches_[k]);
        auto &label = labels_[k];
        label.setComponentID("footswitchLabel" + juce::String(static_cast<int>(k) + 1));
        label.setTextToShowWhenEmpty("Label", currentPalette().muted);
        commitOn(label, [this, k] {
            if (!current()) return stale();
            const auto text = labels_[k].getText();
            if (text == labelShown_[k] || state_.footLayout >= set_.layouts.size()) return;
            auto next = set_;
            auto &layout = next.layouts[state_.footLayout];
            if (state_.footPage >= layout.pages.size()) return;
            layout.pages[state_.footPage].switches[k].label = text.toStdString();
            if (!send(std::move(next))) labels_[k].setText(labelShown_[k], juce::dontSendNotification);
        });
        content_.addAndMakeVisible(label);
        auto &cc = footCc_[k];
        cc.setComponentID("footswitchCc" + juce::String(static_cast<int>(k) + 1));
        cc.setInputRestrictions(3, "0123456789");
        commitOn(cc, [this] { commitFootControllers(); });
        content_.addAndMakeVisible(cc);
        auto &latch = latching_[k];
        latch.setButtonText("Latch");
        latch.setComponentID("footswitchLatch" + juce::String(static_cast<int>(k) + 1));
        latch.setTooltip("A latching pedal (sends on, then off, on each press): every press acts; no hold");
        latch.onClick = [this, k] {
            auto next = set_;
            next.switchLatching[k] = latching_[k].getToggleState();
            // It can never be held: refused while it has hold actions (they are not removed unasked).
            if (next.switchLatching[k])
                for (const auto &layout : next.layouts)
                    for (const auto &page : layout.pages)
                        if (page.switches[k].hold.action != SwitchAction::none) {
                            latching_[k].setToggleState(false, juce::dontSendNotification);
                            say("Switch " + juce::String(static_cast<int>(k) + 1) +
                                " has hold actions; set them to Nothing first (a latching pedal is never held)");
                            return;
                        }
            if (!send(std::move(next))) latching_[k].setToggleState(set_.switchLatching[k], juce::dontSendNotification);
        };
        content_.addAndMakeVisible(latch);
    }
    // Setlist.
    setlist_.setComponentID("liveSetlist");
    setlist_.onChange = [this] {
        const auto id = setlist_.getSelectedId();
        if (id == 1000) {
            auto next = set_;
            if (next.setlists.size() >= maxSetlists) { say("At most 32 Setlists"); return; }
            next.setlists.push_back({"Setlist " + std::to_string(next.setlists.size() + 1), {}});
            if (send(std::move(next))) shownSetlist_ = set_.setlists.size() - 1;
        } else if (id > 0) shownSetlist_ = static_cast<std::size_t>(id - 1);
        key_.clear();
        refreshSoon();
    };
    setlistName_.setComponentID("liveSetlistName");
    commitOn(setlistName_, [this] {
        if (shownSetlist_ >= set_.setlists.size() || setlistName_.getText() == setlistNameShown_) return;
        auto next = set_;
        next.setlists[shownSetlist_].name = setlistName_.getText().toStdString();
        send(std::move(next));
    });
    removeSetlist_.onClick = [this] {
        if (shownSetlist_ >= set_.setlists.size()) return;
        auto next = set_;
        next.setlists.erase(next.setlists.begin() + static_cast<std::ptrdiff_t>(shownSetlist_));
        if (send(std::move(next))) shownSetlist_ = 0;
    };
    addEntry_.setComponentID("liveAddEntry");
    addEntry_.onChange = [this] {
        const auto id = addEntry_.getSelectedId();
        if (id <= 0 || shownSetlist_ >= set_.setlists.size() || static_cast<std::size_t>(id - 1) >= set_.songs.size()) return;
        auto next = set_;
        next.setlists[shownSetlist_].songs.push_back(set_.songs[static_cast<std::size_t>(id - 1)].id);
        send(std::move(next));
    };
    const auto navigate = [this](juce::TextButton &button, SwitchAction a, const char *id) {
        button.setComponentID(id);
        button.onClick = [this, a] {
            std::string why;
            if (!processor_.requestEditorNavigate(a, &why)) say(why);
            refreshSoon();
        };
        content_.addAndMakeVisible(button);
    };
    navigate(songStart_, SwitchAction::songStart, "liveSongStart");
    navigate(previousSection_, SwitchAction::previousSection, "livePreviousSection");
    navigate(nextSection_, SwitchAction::nextSection, "liveNextSection");
    navigate(previousSong_, SwitchAction::previousSong, "livePreviousSong");
    navigate(nextSong_, SwitchAction::nextSong, "liveNextSong");
    position_.setComponentID("livePosition");
    position_.setFont(juce::FontOptions(15.0f, juce::Font::bold));
    for (auto *c : std::initializer_list<juce::Component *>{&setlist_, &setlistName_, &removeSetlist_, &addEntry_, &position_})
        content_.addAndMakeVisible(c);
    // Songs.
    song_.setComponentID("liveSong");
    song_.onChange = [this] {
        const auto id = song_.getSelectedId();
        if (id == 1000) {
            auto next = set_;
            if (next.songs.size() >= maxSongs) { say("At most 128 Songs"); return; }
            std::size_t n = next.songs.size() + 1;
            const auto taken = [&](const std::string &candidate) {
                return std::any_of(next.songs.begin(), next.songs.end(), [&](const Song &s) { return s.id == candidate; });
            };
            while (taken("song" + std::to_string(n))) ++n;
            next.songs.push_back({"song" + std::to_string(n), "Song " + std::to_string(next.songs.size() + 1), {}});
            if (send(std::move(next))) shownSong_ = set_.songs.size() - 1;
        } else if (id > 0) shownSong_ = static_cast<std::size_t>(id - 1);
        key_.clear();
        refreshSoon();
    };
    songName_.setComponentID("liveSongName");
    commitOn(songName_, [this] {
        if (shownSong_ >= set_.songs.size() || songName_.getText() == songNameShown_) return;
        auto next = set_;
        next.songs[shownSong_].name = songName_.getText().toStdString();
        send(std::move(next));
    });
    removeSong_.setComponentID("liveRemoveSongButton");
    removeSong_.onClick = [this] {
        if (shownSong_ >= set_.songs.size()) return;
        auto next = set_;
        const auto id = next.songs[shownSong_].id;
        next.songs.erase(next.songs.begin() + static_cast<std::ptrdiff_t>(shownSong_));
        for (auto &list : next.setlists) std::erase(list.songs, id); // Its Setlist entries go with it.
        if (send(std::move(next))) shownSong_ = 0;
    };
    addSection_.setComponentID("liveAddSection");
    addSection_.onClick = [this] {
        if (shownSong_ >= set_.songs.size()) return;
        if (!state_.activePresetSlot) { say("Load a preset from the library first"); return; }
        auto next = set_;
        auto &sections = next.songs[shownSong_].sections;
        if (sections.size() >= maxSongSections) { say("At most 32 sections"); return; }
        sections.push_back({"Section " + std::to_string(sections.size() + 1), *state_.activePresetSlot,
                            state_.scenesEnabled ? state_.scene : -1});
        send(std::move(next));
    };
    for (auto *c : std::initializer_list<juce::Component *>{&song_, &songName_, &removeSong_, &addSection_})
        content_.addAndMakeVisible(c);
    // Performance page.
    addControl_.setComponentID("liveAddControl");
    addControl_.onChange = [this] {
        const auto id = addControl_.getSelectedId();
        if (id <= 0 || static_cast<std::size_t>(id - 1) >= candidates_.size() || !state_.editToken) return;
        const auto &[address, name] = candidates_[static_cast<std::size_t>(id - 1)];
        const auto *p = parameterOf(state_, address);
        if (!p) return;
        auto controls = state_.performanceControls;
        controls.push_back({address, editorParameterCaption(address.parameterId).substring(0, 32).toStdString(),
                            p->minimum, p->maximum});
        if (!processor_.requestEditorPerformanceControls(std::move(controls), *state_.editToken))
            say("The Performance page cannot take it now");
        refreshSoon();
    };
    content_.addAndMakeVisible(addControl_);
    // Backup and import.
    backupTitle_.setText("Backup: presets (positions from - to), the library's Songs and layouts, Global Setup",
                         juce::dontSendNotification);
    backupTitle_.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    backupFirst_.setText("001", juce::dontSendNotification);
    backupLast_.setText("120", juce::dontSendNotification);
    backupFirst_.setInputRestrictions(3, "0123456789");
    backupLast_.setInputRestrictions(3, "0123456789");
    backupSongs_.setToggleState(true, juce::dontSendNotification);
    backupGlobal_.setToggleState(true, juce::dontSendNotification);
    backup_.setComponentID("liveBackup");
    import_.setComponentID("liveImport");
    importApply_.setComponentID("liveImportApply");
    backup_.onClick = [this] { startBackup(); };
    import_.onClick = [this] { startImport(); };
    importApply_.onClick = [this] { applyImport(); };
    importCancel_.onClick = [this] {
        preview_ = {};
        importing_ = juce::File();
        showPreview();
        say("Import cancelled; nothing was changed");
    };
    report_.setJustificationType(juce::Justification::topLeft);
    report_.setComponentID("liveReport");
    for (auto *c : std::initializer_list<juce::Component *>{&backupTitle_, &backupFirst_, &backupLast_, &backupSongs_,
                                                            &backupGlobal_, &backup_, &import_, &report_})
        content_.addAndMakeVisible(c);
    content_.addChildComponent(importApply_);
    content_.addChildComponent(importCancel_);
}
LivePanel::~LivePanel() { endDrag(); }
void LivePanel::endDrag() {
    if (!dragging_) return;
    dragging_ = false;
    // Only this panel's gesture: the editor may have others open (several can be).
    processor_.editorParameterGesture(dragged_.first, dragged_.second, false);
}

void LivePanel::startBackup() {
    if (state_.bankRoot.empty()) { say("Choose a preset library first"); return; }
    const auto library = juce::File(juce::String(state_.bankRoot));
    chooser_ = std::make_unique<juce::FileChooser>(
        "Back up the library to", library.getParentDirectory().getChildFile(library.getFileName() + ".besselbackup"),
        "*.besselbackup");
    chooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe = juce::Component::SafePointer<LivePanel>(this)](const juce::FileChooser &chooser) {
                              if (!safe || chooser.getResult() == juce::File{}) return;
                              auto folder = chooser.getResult();
                              if (!folder.hasFileExtension("besselbackup")) folder = folder.withFileExtension("besselbackup");
                              safe->backUpTo(folder);
                          });
}
void LivePanel::backUpTo(const juce::File &folder) {
    if (state_.bankRoot.empty()) { say("Choose a preset library first"); return; }
    const auto first = typedInteger(backupFirst_.getText(), 1, 120, 1), last = typedInteger(backupLast_.getText(), 1, 120, 120);
    if (!first || !last || *first > *last) { say("Positions are 001 to 120, the first not after the last"); return; }
    BackupChoice choice{static_cast<std::uint32_t>(*first - 1), static_cast<std::uint32_t>(*last - 1), true,
                        backupSongs_.getToggleState(), backupGlobal_.getToggleState()};
    showReport(writeBackup(std::filesystem::path(state_.bankRoot), GlobalSetup().file(), folder, choice),
               "Backup " + folder.getFileName());
}
void LivePanel::startImport() {
    if (state_.bankRoot.empty()) { say("Choose a preset library first"); return; }
    chooser_ = std::make_unique<juce::FileChooser>("Import a backup (a .besselbackup folder)",
                                                   juce::File(juce::String(state_.bankRoot)).getParentDirectory());
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [safe = juce::Component::SafePointer<LivePanel>(this)](const juce::FileChooser &chooser) {
                              if (safe && chooser.getResult() != juce::File{}) safe->previewFrom(chooser.getResult());
                          });
}
void LivePanel::previewFrom(const juce::File &folder) {
    importing_ = folder;
    importRoot_ = state_.bankRoot;
    preview_ = previewImport(folder, std::filesystem::path(state_.bankRoot), GlobalSetup().file());
    report_.setText({}, juce::dontSendNotification);
    if (!preview_.error.empty()) {
        say(juce::String(preview_.error));
        importing_ = juce::File();
    } else say("Tick what to import; occupied positions and settings are kept unless ticked");
    showPreview();
}
void LivePanel::tickImport(std::size_t item, bool take) {
    if (item < preview_.items.size() && preview_.items[item].problem.empty()) preview_.items[item].take = take;
    if (item < importRows_.size()) importRows_[item]->setToggleState(take, juce::dontSendNotification);
}
void LivePanel::showPreview() {
    importRows_.clear();
    for (std::size_t i = 0; i < preview_.items.size(); ++i) {
        const auto &item = preview_.items[i];
        juce::String text = item.kind == ImportItem::Kind::preset ? "Preset " + slotName({}, item.slot).substring(0, 3) + " " +
                                                                        juce::String(item.name)
                                                                  : juce::String(item.name);
        if (item.kind == ImportItem::Kind::preset && item.conflict)
            text << "  (replaces " << slotName(state_, item.slot).substring(4) << ")";
        else if (item.conflict) text << "  (replaces the one here)";
        if (item.same) text << "  (already here)";
        if (!item.problem.empty()) text << "  (" << juce::String(item.problem) << ")";
        if (!item.missingAssets.empty())
            text << "  missing: " << juce::String(item.missingAssets.front())
                 << (item.missingAssets.size() > 1 ? " and " + juce::String(static_cast<int>(item.missingAssets.size()) - 1) + " more"
                                                   : juce::String{});
        auto row = std::make_unique<juce::ToggleButton>(text);
        row->setComponentID("liveImportItem" + juce::String(static_cast<int>(i) + 1));
        row->setToggleState(item.take, juce::dontSendNotification);
        row->setEnabled(item.problem.empty() && !item.same);
        row->onClick = [this, i] { tickImport(i, importRows_[i]->getToggleState()); };
        content_.addAndMakeVisible(*row);
        importRows_.push_back(std::move(row));
    }
    const bool shown = importing_ != juce::File{} && preview_.error.empty();
    importApply_.setVisible(shown);
    importCancel_.setVisible(shown);
    resized();
}
void LivePanel::applyImport() {
    if (importing_ == juce::File{}) return;
    if (importRoot_ != state_.bankRoot) { // Another library was opened since the preview.
        say("Another library is open now: preview the import again");
        return;
    }
    const auto report = bessel::desktop::applyImport(importing_, std::filesystem::path(importRoot_), GlobalSetup().file(), preview_);
    preview_ = {};
    const auto from = importing_.getFileName();
    importing_ = juce::File();
    showPreview();
    showReport(report, "Import " + from);
    // The library and Global Setup as they are now.
    if (!processor_.requestEditorBank(state_.bankRoot))
        say("Imported. The library is busy: choose it again to see the imported presets");
    const auto global = GlobalSetup().read();
    processor_.setTunerReference(global.tunerReference);
    processor_.setTunerMutes(global.tunerMutes);
    refreshSoon();
}
void LivePanel::showReport(const BackupReport &report, const juce::String &what) {
    juce::String text = what + ": " + juce::String(static_cast<int>(report.done.size())) + " done, " +
                        juce::String(static_cast<int>(report.skipped.size())) + " skipped, " +
                        juce::String(static_cast<int>(report.failed.size())) + " failed";
    for (const auto &f : report.failed) text << "\nFailed: " << juce::String(f);
    for (const auto &s : report.skipped) text << "\nSkipped: " << juce::String(s);
    report_.setText(text, juce::dontSendNotification);
    say(report.failed.empty() ? juce::String{} : juce::String("Some items failed: see the list"));
    resized();
}

void LivePanel::lookAndFeelChanged() {
    statusLabel_.setColour(juce::Label::textColourId, currentPalette().danger);
}
juce::Rectangle<int> LivePanel::panel() const {
    return getLocalBounds().withSizeKeepingCentre(juce::jmin(getWidth() - 20, 900), juce::jmin(getHeight() - 20, 680));
}
void LivePanel::paint(juce::Graphics &g) {
    g.fillAll(juce::Colours::black.withAlpha(.45f));
    const auto area = panel().toFloat();
    g.setColour(currentPalette().panel);
    g.fillRoundedRectangle(area, 8);
    g.setColour(currentPalette().line);
    g.drawRoundedRectangle(area, 8, 1);
    g.setColour(currentPalette().text);
    g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
    g.drawText("Live", area.reduced(20, 14).removeFromTop(26), juce::Justification::centredLeft);
}

void LivePanel::say(const juce::String &text) {
    status_ = text;
    statusLabel_.setText(text, juce::dontSendNotification);
}
juce::String LivePanel::status() const { return status_; }
bool LivePanel::current() const { return key() == key_; }
void LivePanel::stale() {
    say("The list changed meanwhile; it is shown again. Make the change again.");
    key_.clear();
    juce::Component::unfocusAllComponents();
    refreshSoon();
}
void LivePanel::refreshSoon() {
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<LivePanel>(this)] {
        if (safe) safe->refresh_();
    });
}

bool LivePanel::send(PerformanceSet next) {
    // next was made from set_: refused when the processor's set is not that one any more.
    if (const auto now = processor_.readEditorState(); now.performance && *now.performance != set_) {
        stale();
        return false;
    }
    if (!processor_.requestEditorPerformanceSet(std::move(next))) {
        say(processor_.lastError().empty() ? juce::String("Busy: try again") : juce::String(processor_.lastError()));
        return false;
    }
    say({});
    set_ = *processor_.readEditorState().performance;
    refreshSoon(); // Rows are rebuilt then, never inside the callback of one of them.
    return true;
}

std::vector<std::pair<SwitchBinding, juce::String>> LivePanel::switchChoices() const {
    std::vector<std::pair<SwitchBinding, juce::String>> list;
    for (auto a : {SwitchAction::none, SwitchAction::nextSection, SwitchAction::previousSection, SwitchAction::songStart,
                   SwitchAction::nextSong, SwitchAction::previousSong, SwitchAction::nextPage, SwitchAction::previousPage,
                   SwitchAction::tuner})
        list.push_back({{a, 0, {}}, {}});
    for (std::uint32_t s = 0; s < editorSceneCount; ++s) list.push_back({{SwitchAction::scene, s, {}}, {}});
    if (state_.activePresetSlot) list.push_back({{SwitchAction::preset, *state_.activePresetSlot, {}}, {}});
    for (const auto &node : state_.nodes) {
        if (std::any_of(node.parameters.begin(), node.parameters.end(), [](const EditorParameter &p) { return p.id == "bypass"; }))
            list.push_back({{SwitchAction::bypass, 0, node.instanceId}, {}});
        for (std::uint32_t c = 0; c < node.channels; ++c) list.push_back({{SwitchAction::channel, c, node.instanceId}, {}});
    }
    // The other switches of the layout shown, as aliases (not those that are aliases themselves).
    if (state_.performance && state_.footLayout < state_.performance->layouts.size()) {
        const auto &layout = state_.performance->layouts[state_.footLayout];
        // A switch other aliases follow cannot become one itself.
        bool followed = false;
        if (editing_)
            for (const auto &page : layout.pages)
                for (const auto &sw : page.switches)
                    for (const auto *b : {&sw.press, &sw.hold})
                        followed |= b->action == SwitchAction::alias &&
                                    b->number == state_.footPage * switchesPerPage + *editing_;
        for (std::size_t p = 0; p < layout.pages.size() && !followed; ++p)
            for (std::size_t k = 0; k < switchesPerPage; ++k) {
                if (editing_ && p == state_.footPage && k == *editing_) continue; // Not itself.
                const auto &sw = layout.pages[p].switches[k];
                if (sw.press.action == SwitchAction::alias || sw.hold.action == SwitchAction::alias) continue;
                if (sw.press.action == SwitchAction::none && sw.hold.action == SwitchAction::none) continue;
                list.push_back({{SwitchAction::alias, static_cast<std::uint32_t>(p * switchesPerPage + k), {}}, {}});
            }
    }
    for (auto &[binding, name] : list) name = describe(binding);
    return list;
}
juce::String LivePanel::describe(const SwitchBinding &b) const {
    switch (b.action) {
    case SwitchAction::none: return "Nothing";
    case SwitchAction::preset: return "Preset " + slotName(state_, b.number);
    case SwitchAction::scene: return "Scene " + juce::String(static_cast<int>(b.number) + 1);
    case SwitchAction::bypass: return "Bypass " + moduleName(state_, b.instanceId);
    case SwitchAction::channel:
        return moduleName(state_, b.instanceId) + " Channel " + juce::String::charToString(static_cast<juce::juce_wchar>('A' + b.number));
    case SwitchAction::nextSection: return "Next section";
    case SwitchAction::previousSection: return "Previous section";
    case SwitchAction::songStart: return "Song start";
    case SwitchAction::nextSong: return "Next Song";
    case SwitchAction::previousSong: return "Previous Song";
    case SwitchAction::nextPage: return "Next page";
    case SwitchAction::previousPage: return "Previous page";
    case SwitchAction::tuner: return "Tuner";
    case SwitchAction::alias:
        return "Same as page " + juce::String(static_cast<int>(b.number / switchesPerPage) + 1) + " switch " +
               juce::String(static_cast<int>(b.number % switchesPerPage) + 1);
    }
    return {};
}
bool LivePanel::assignSwitch(std::size_t k, bool hold, SwitchBinding b) {
    if (k >= switchesPerPage) return false;
    auto next = set_;
    if (next.layouts.empty()) next.layouts.push_back({"Layout 1", {FootswitchPage{}}});
    const auto layout = state_.footLayout < next.layouts.size() ? state_.footLayout : 0;
    auto &pages = next.layouts[layout].pages;
    const auto page = state_.footPage < pages.size() ? state_.footPage : 0;
    auto &sw = pages[page].switches[k];
    (hold ? sw.hold : sw.press) = std::move(b);
    if (sw.label.empty() && !hold) sw.label = describe(sw.press).substring(0, 20).toStdString();
    return send(std::move(next));
}
void LivePanel::showSwitchMenu(std::size_t k) {
    editing_ = k;
    const auto choices = switchChoices();
    editing_.reset();
    const bool latching = set_.switchLatching[k];
    const FootswitchPage *page = footPageOf(state_);
    juce::PopupMenu menu;
    // Flat: a nested submenu may not report its choice in every host.
    for (const bool hold : {false, true}) {
        menu.addSectionHeader(hold ? "Hold" : "Press");
        const auto &current = page ? (hold ? page->switches[k].hold : page->switches[k].press) : SwitchBinding{};
        for (std::size_t i = 0; i < choices.size(); ++i)
            menu.addItem((hold ? 2000 : 1000) + static_cast<int>(i), choices[i].second, !(hold && latching),
                         choices[i].first == current);
    }
    menu.addSeparator();
    menu.addItem(3000, "Next colour", page != nullptr);
    menu.addItem(3001, "Learn the foot controller's CC for this switch");
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(switches_[k].get()),
                       [this, k, choices](int id) {
                           if (id >= 1000 && id < 3000) {
                               const bool hold = id >= 2000;
                               const auto i = static_cast<std::size_t>(id - (hold ? 2000 : 1000));
                               if (i < choices.size()) assignSwitch(k, hold, choices[i].first);
                           } else if (id == 3000) {
                               if (state_.footLayout >= set_.layouts.size() ||
                                   state_.footPage >= set_.layouts[state_.footLayout].pages.size())
                                   return;
                               auto next = set_;
                               auto &sw = next.layouts[state_.footLayout].pages[state_.footPage].switches[k];
                               const auto at = std::find(palette.begin(), palette.end(), sw.colour);
                               sw.colour = at == palette.end() || at + 1 == palette.end() ? palette[0] : *(at + 1);
                               send(std::move(next));
                           } else if (id == 3001) {
                               learning_ = k;
                               learnSince_ = processor_.lastMidiCc() >> 32;
                               say("Press switch " + juce::String(static_cast<int>(k) + 1) + " on the foot controller");
                           }
                       });
}
void LivePanel::commitFootControllers() {
    auto next = set_;
    next.switchChannel = static_cast<std::uint32_t>(juce::jmax(1, footChannel_.getSelectedId()));
    for (std::size_t k = 0; k < switchesPerPage; ++k) {
        const auto cc = typedInteger(footCc_[k].getText(), 1, 119, -1);
        if (!cc) { say("A switch's CC is 1 to 119 (not 32), or empty"); return; }
        next.switchControllers[k] = *cc;
    }
    if (next.switchChannel == set_.switchChannel && next.switchControllers == set_.switchControllers) return;
    if (!send(std::move(next)))
        for (std::size_t k = 0; k < switchesPerPage; ++k) footCc_[k].setText(ccShown_[k], juce::dontSendNotification);
}
void LivePanel::checkLearn() {
    if (!learning_) return;
    const auto heard = processor_.lastMidiCc();
    if ((heard >> 32) == learnSince_) return;
    const auto key = static_cast<std::uint32_t>(heard & 0xffffffffu);
    const auto k = *learning_;
    learning_.reset();
    if (key == 0) return;
    auto next = set_;
    const auto channel = (key - 1) / 128 + 1;
    const auto cc = static_cast<std::int32_t>((key - 1) % 128);
    // All switches share one channel: another switch on another channel would move with it.
    for (std::size_t other = 0; other < switchesPerPage; ++other)
        if (other != k && next.switchControllers[other] >= 0 && channel != next.switchChannel) {
            say("That CC came on channel " + juce::String(static_cast<int>(channel)) + "; the other switches use channel " +
                juce::String(static_cast<int>(next.switchChannel)));
            return;
        }
    next.switchChannel = channel;
    for (auto &other : next.switchControllers)
        if (other == cc) other = -1; // Moved to this switch.
    next.switchControllers[k] = cc;
    send(std::move(next));
}

juce::String LivePanel::key() const {
    juce::String k = juce::String(encodePerformanceSet(set_));
    k << "|" << static_cast<int>(shownSetlist_) << "|" << static_cast<int>(shownSong_) << "|"
      << static_cast<int>(state_.footLayout) << "/" << static_cast<int>(state_.footPage);
    for (const auto &c : state_.performanceControls)
        k << "|" << c.address.instanceId << "." << c.address.parameterId << "=" << c.label << ":" << c.minimum << ":" << c.maximum;
    for (const auto &node : state_.nodes) {
        k << "#" << node.instanceId << ":" << static_cast<int>(node.channels);
        for (const auto &p : node.parameters) k << "," << p.id;
    }
    if (state_.bank)
        for (std::uint32_t s = 0; s < presetBankSlotCount; ++s)
            if (state_.bank->slots[s]) k << "@" << static_cast<int>(s) << state_.bank->slots[s]->name;
    if (state_.activePresetSlot) k << "^" << static_cast<int>(*state_.activePresetSlot);
    return k;
}

void LivePanel::sync(const EditorState &state) {
    state_ = state;
    if (state_.performance) set_ = *state_.performance;
    checkLearn();
    // Rows are not rebuilt while a field of them is being typed in (the text would go).
    const auto *focused = juce::Component::getCurrentlyFocusedComponent();
    const bool typing = focused && dynamic_cast<const juce::TextEditor *>(focused) && content_.isParentOf(focused);
    if (const auto k = key(); k != key_ && !typing) {
        key_ = k;
        rebuild();
    }
    syncLive();
}

void LivePanel::rebuild() {
    // Footswitches: layout list, page, switches, the foot controller.
    layout_.clear(juce::dontSendNotification);
    for (std::size_t i = 0; i < set_.layouts.size(); ++i)
        layout_.addItem(juce::String(set_.layouts[i].name), static_cast<int>(i) + 1);
    layout_.addItem("New layout", 1000);
    if (state_.footLayout < set_.layouts.size())
        layout_.setSelectedId(static_cast<int>(state_.footLayout) + 1, juce::dontSendNotification);
    const auto *page = footPageOf(state_);
    for (std::size_t k = 0; k < switchesPerPage; ++k) {
        const auto *sw = page ? &page->switches[k] : nullptr;
        auto &button = *switches_[k];
        button.setButtonText(sw && !sw->label.empty() ? juce::String(sw->label) : juce::String(static_cast<int>(k) + 1));
        button.setColour(juce::TextButton::buttonColourId, juce::Colour(sw ? sw->colour : palette[0]));
        button.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
        button.setTooltip(sw ? "Press: " + describe(sw->press) + ". Hold: " + describe(sw->hold)
                             : juce::String("Right-click to give it an action"));
        labelShown_[k] = sw ? juce::String(sw->label) : juce::String{};
        if (!labels_[k].hasKeyboardFocus(true)) labels_[k].setText(labelShown_[k], juce::dontSendNotification);
        labels_[k].setEnabled(sw != nullptr);
        ccShown_[k] = set_.switchControllers[k] >= 0 ? juce::String(set_.switchControllers[k]) : juce::String{};
        if (!footCc_[k].hasKeyboardFocus(true)) footCc_[k].setText(ccShown_[k], juce::dontSendNotification);
    }
    footChannel_.setSelectedId(static_cast<int>(set_.switchChannel), juce::dontSendNotification);
    for (std::size_t k = 0; k < switchesPerPage; ++k)
        latching_[k].setToggleState(set_.switchLatching[k], juce::dontSendNotification);
    startupLayout_.clear(juce::dontSendNotification);
    presetLayout_.clear(juce::dontSendNotification);
    presetLayout_.addItem("This preset: the startup layout", 1);
    for (std::size_t i = 0; i < set_.layouts.size(); ++i) {
        startupLayout_.addItem("Startup: " + juce::String(set_.layouts[i].name), static_cast<int>(i) + 1);
        presetLayout_.addItem("This preset: " + juce::String(set_.layouts[i].name), static_cast<int>(i) + 2);
    }
    if (!set_.layouts.empty()) startupLayout_.setSelectedId(static_cast<int>(set_.startupLayout) + 1, juce::dontSendNotification);
    startupLayout_.setEnabled(!set_.layouts.empty());
    presetLayout_.setEnabled(!set_.layouts.empty() && state_.activePresetSlot.has_value());
    if (state_.activePresetSlot) {
        const auto own = std::find_if(set_.presetLayouts.begin(), set_.presetLayouts.end(),
                                      [&](const PerformanceSet::PresetLayout &o) { return o.slot == *state_.activePresetSlot; });
        presetLayout_.setSelectedId(own == set_.presetLayouts.end() ? 1 : static_cast<int>(own->layout) + 2,
                                    juce::dontSendNotification);
    }
    // Setlist.
    if (shownSetlist_ >= set_.setlists.size()) shownSetlist_ = 0;
    setlist_.clear(juce::dontSendNotification);
    for (std::size_t i = 0; i < set_.setlists.size(); ++i)
        setlist_.addItem(juce::String(set_.setlists[i].name), static_cast<int>(i) + 1);
    setlist_.addItem("New Setlist", 1000);
    const bool hasSetlist = shownSetlist_ < set_.setlists.size();
    if (hasSetlist) setlist_.setSelectedId(static_cast<int>(shownSetlist_) + 1, juce::dontSendNotification);
    setlistNameShown_ = hasSetlist ? juce::String(set_.setlists[shownSetlist_].name) : juce::String{};
    setlistName_.setText(setlistNameShown_, juce::dontSendNotification);
    setlistName_.setEnabled(hasSetlist);
    removeSetlist_.setEnabled(hasSetlist);
    addEntry_.clear(juce::dontSendNotification);
    addEntry_.setTextWhenNothingSelected("Add a Song to the Setlist");
    for (std::size_t i = 0; i < set_.songs.size(); ++i) addEntry_.addItem(juce::String(set_.songs[i].name), static_cast<int>(i) + 1);
    addEntry_.setEnabled(hasSetlist && !set_.songs.empty());
    entries_.clear();
    if (hasSetlist) {
        const auto &list = set_.setlists[shownSetlist_];
        for (std::size_t e = 0; e < list.songs.size(); ++e) {
            auto row = std::make_unique<EntryRow>();
            const auto *song = songAt(set_, {shownSetlist_, e, 0});
            row->text.setText(juce::String(static_cast<int>(e) + 1) + ". " + (song ? juce::String(song->name) : "?"),
                              juce::dontSendNotification);
            row->play.setComponentID("liveEntryPlay" + juce::String(static_cast<int>(e) + 1));
            row->play.onClick = [this, e] {
                std::string why;
                if (!processor_.requestEditorSetlistPosition({shownSetlist_, e, 0}, &why)) say(why);
                refreshSoon();
            };
            const auto move = [this, e](int by) {
                if (!current()) return stale();
                auto next = set_;
                auto &songs = next.setlists[shownSetlist_].songs;
                const auto to = static_cast<std::ptrdiff_t>(e) + by;
                if (to < 0 || to >= static_cast<std::ptrdiff_t>(songs.size())) return;
                std::swap(songs[e], songs[static_cast<std::size_t>(to)]);
                send(std::move(next));
            };
            row->up.onClick = [move] { move(-1); };
            row->down.onClick = [move] { move(1); };
            row->remove.onClick = [this, e] {
                if (!current()) return stale();
                auto next = set_;
                auto &songs = next.setlists[shownSetlist_].songs;
                songs.erase(songs.begin() + static_cast<std::ptrdiff_t>(e));
                send(std::move(next));
            };
            for (auto *c : std::initializer_list<juce::Component *>{&row->text, &row->play, &row->up, &row->down, &row->remove})
                content_.addAndMakeVisible(c);
            entries_.push_back(std::move(row));
        }
    }
    // Songs.
    if (shownSong_ >= set_.songs.size()) shownSong_ = 0;
    song_.clear(juce::dontSendNotification);
    for (std::size_t i = 0; i < set_.songs.size(); ++i) song_.addItem(juce::String(set_.songs[i].name), static_cast<int>(i) + 1);
    song_.addItem("New Song", 1000);
    const bool hasSong = shownSong_ < set_.songs.size();
    if (hasSong) song_.setSelectedId(static_cast<int>(shownSong_) + 1, juce::dontSendNotification);
    songNameShown_ = hasSong ? juce::String(set_.songs[shownSong_].name) : juce::String{};
    songName_.setText(songNameShown_, juce::dontSendNotification);
    songName_.setEnabled(hasSong);
    removeSong_.setEnabled(hasSong);
    addSection_.setEnabled(hasSong);
    sections_.clear();
    if (hasSong) {
        const auto &song = set_.songs[shownSong_];
        for (std::size_t i = 0; i < song.sections.size(); ++i) {
            auto row = std::make_unique<SectionRow>();
            const auto &section = song.sections[i];
            const auto change = [this, i](const std::function<void(SongSection &)> &f) {
                if (!current()) return stale();
                auto next = set_;
                f(next.songs[shownSong_].sections[i]);
                send(std::move(next));
            };
            row->nameShown = juce::String(section.name);
            row->name.setText(row->nameShown, juce::dontSendNotification);
            row->name.setComponentID("liveSectionName" + juce::String(static_cast<int>(i) + 1));
            auto *name = &row->name;
            auto *shown = &row->nameShown;
            commitOn(row->name, [change, name, shown] {
                if (name->getText() == *shown) return;
                const auto text = name->getText().toStdString();
                change([text](SongSection &s) { s.name = text; });
            });
            for (std::uint32_t s = 0; s < presetBankSlotCount; ++s) row->preset.addItem(slotName(state_, s), static_cast<int>(s) + 1);
            row->preset.setSelectedId(static_cast<int>(section.slot) + 1, juce::dontSendNotification);
            auto *preset = &row->preset;
            row->preset.onChange = [change, preset] {
                const auto slot = static_cast<std::uint32_t>(preset->getSelectedId() - 1);
                change([slot](SongSection &s) { s.slot = slot; });
            };
            row->scene.addItem("Its default Scene", 1);
            for (int s = 0; s < static_cast<int>(editorSceneCount); ++s) row->scene.addItem("Scene " + juce::String(s + 1), s + 2);
            row->scene.setSelectedId(section.scene + 2, juce::dontSendNotification);
            auto *scene = &row->scene;
            row->scene.onChange = [change, scene] {
                const auto value = scene->getSelectedId() - 2;
                change([value](SongSection &s) { s.scene = value; });
            };
            row->play.setComponentID("liveSectionPlay" + juce::String(static_cast<int>(i) + 1));
            row->play.onClick = [this, slot = section.slot, value = section.scene] {
                std::string why;
                if (!processor_.requestEditorRecall(slot, value, &why)) say(why);
                refreshSoon();
            };
            const auto move = [this, i](int by) {
                if (!current()) return stale();
                auto next = set_;
                auto &list = next.songs[shownSong_].sections;
                const auto to = static_cast<std::ptrdiff_t>(i) + by;
                if (to < 0 || to >= static_cast<std::ptrdiff_t>(list.size())) return;
                std::swap(list[i], list[static_cast<std::size_t>(to)]);
                send(std::move(next));
            };
            row->up.onClick = [move] { move(-1); };
            row->down.onClick = [move] { move(1); };
            row->remove.onClick = [this, i] {
                if (!current()) return stale();
                auto next = set_;
                auto &list = next.songs[shownSong_].sections;
                list.erase(list.begin() + static_cast<std::ptrdiff_t>(i));
                send(std::move(next));
            };
            for (auto *c : std::initializer_list<juce::Component *>{&row->name, &row->preset, &row->scene, &row->play,
                                                                    &row->up, &row->down, &row->remove})
                content_.addAndMakeVisible(c);
            sections_.push_back(std::move(row));
        }
    }
    // Performance page (a drag on a row that goes ends its gesture first).
    endDrag();
    controls_.clear();
    candidates_.clear();
    const auto &page_ = state_.performanceControls;
    for (std::size_t i = 0; i < page_.size(); ++i) {
        auto row = std::make_unique<ControlRow>();
        const auto &c = page_[i];
        const auto *p = parameterOf(state_, c.address);
        const auto send_ = [this, i](const std::function<void(PerformanceControl &)> &f) {
            if (!current()) { stale(); return false; }
            if (!state_.editToken || i >= state_.performanceControls.size()) return false;
            auto controls = state_.performanceControls;
            f(controls[i]);
            const bool accepted = processor_.requestEditorPerformanceControls(std::move(controls), *state_.editToken);
            if (!accepted) say("Not taken: limits inside the parameter's range, low not above high");
            refreshSoon();
            return accepted;
        };
        row->shown = {juce::String(c.label), juce::String(c.minimum), juce::String(c.maximum)};
        row->label.setText(row->shown[0], juce::dontSendNotification);
        row->low.setText(row->shown[1], juce::dontSendNotification);
        row->high.setText(row->shown[2], juce::dontSendNotification);
        row->label.setComponentID("liveControlLabel" + juce::String(static_cast<int>(i) + 1));
        row->low.setComponentID("liveControlLow" + juce::String(static_cast<int>(i) + 1));
        row->high.setComponentID("liveControlHigh" + juce::String(static_cast<int>(i) + 1));
        auto *r = row.get();
        commitOn(row->label, [r, send_] {
            if (r->label.getText() == r->shown[0]) return;
            const auto text = r->label.getText().toStdString();
            if (!send_([text](PerformanceControl &c) { c.label = text; })) r->label.setText(r->shown[0], juce::dontSendNotification);
        });
        const auto limits = [r, send_](bool high) {
            auto &field = high ? r->high : r->low;
            if (field.getText() == r->shown[high ? 2 : 1]) return;
            const auto value = typedNumber(field.getText());
            if (!value || !send_([&](PerformanceControl &c) { (high ? c.maximum : c.minimum) = *value; }))
                field.setText(r->shown[high ? 2 : 1], juce::dontSendNotification);
        };
        commitOn(row->low, [limits] { limits(false); });
        commitOn(row->high, [limits] { limits(true); });
        row->value.setComponentID("liveControl" + juce::String(static_cast<int>(i) + 1));
        row->value.setSliderStyle(juce::Slider::LinearHorizontal);
        row->value.setTextBoxStyle(juce::Slider::TextBoxRight, false, 70, 22);
        if (c.maximum > c.minimum) row->value.setRange(c.minimum, c.maximum, p && p->discrete ? 1 : 0);
        else row->value.setEnabled(false);
        // A drag is one gesture for the host, as on the knobs (it records automation that way).
        row->value.onDragStart = [this, address = c.address] {
            endDrag();
            processor_.editorParameterGesture(address.instanceId, address.parameterId, true);
            dragged_ = {address.instanceId, address.parameterId};
            dragging_ = true;
        };
        row->value.onDragEnd = [this] { endDrag(); };
        row->value.onValueChange = [this, i, r] {
            processor_.requestEditorPerformanceValue(i, static_cast<float>(r->value.getValue()));
        };
        row->remove.onClick = [this, i] {
            if (!current()) return stale();
            if (!state_.editToken) return;
            auto controls = state_.performanceControls;
            controls.erase(controls.begin() + static_cast<std::ptrdiff_t>(i));
            processor_.requestEditorPerformanceControls(std::move(controls), *state_.editToken);
            refreshSoon();
        };
        for (auto *comp : std::initializer_list<juce::Component *>{&row->label, &row->value, &row->low, &row->high, &row->remove})
            content_.addAndMakeVisible(comp);
        controls_.push_back(std::move(row));
    }
    addControl_.clear(juce::dontSendNotification);
    addControl_.setTextWhenNothingSelected("Add a parameter to the Performance page");
    for (const auto &node : state_.nodes)
        for (const auto &p : node.parameters) {
            if (p.unit == "button" || p.unit == "curve") continue;
            const ParameterAddress address{node.instanceId, p.id};
            if (std::any_of(page_.begin(), page_.end(), [&](const PerformanceControl &c) { return c.address == address; }))
                continue;
            candidates_.push_back({address, editorModuleTitle(node.instanceId, node.typeId) + ": " +
                                                editorParameterCaption(p.id)});
            addControl_.addItem(candidates_.back().second, static_cast<int>(candidates_.size()));
        }
    addControl_.setEnabled(state_.editToken.has_value() && page_.size() < maxPerformanceControls && !candidates_.empty());
    resized();
}

void LivePanel::syncLive() {
    // What changes without the rows: the page shown, where the player is, the controls' values.
    const auto pages = state_.footLayout < set_.layouts.size() ? set_.layouts[state_.footLayout].pages.size() : 0;
    pageLabel_.setText(pages ? "Page " + juce::String(static_cast<int>(state_.footPage) + 1) + " of " +
                                   juce::String(static_cast<int>(pages))
                             : juce::String("No layout yet: right-click a switch"),
                       juce::dontSendNotification);
    pagePrev_.setEnabled(pages > 1);
    pageNext_.setEnabled(pages > 1);
    addPage_.setEnabled(pages > 0 && pages < maxLayoutPages);
    removePage_.setEnabled(pages > 0);
    const auto *section = state_.setlistPosition && state_.performance ? sectionAt(*state_.performance, *state_.setlistPosition) : nullptr;
    const auto *song = state_.setlistPosition && state_.performance ? songAt(*state_.performance, *state_.setlistPosition) : nullptr;
    position_.setText(section && song ? juce::String(song->name) + ": " + juce::String(section->name) + "   (preset " +
                                            slotName(state_, section->slot) +
                                            (section->scene >= 0 ? ", Scene " + juce::String(section->scene + 1) : juce::String{}) + ")"
                                      : juce::String("Not playing a Setlist"),
                      juce::dontSendNotification);
    for (std::size_t e = 0; e < entries_.size(); ++e) {
        const bool here = state_.setlistPosition && state_.setlistPosition->setlist == shownSetlist_ &&
                          state_.setlistPosition->entry == e;
        entries_[e]->text.setColour(juce::Label::backgroundColourId,
                                    here ? currentPalette().accent.withAlpha(.3f) : juce::Colours::transparentBlack);
    }
    for (std::size_t i = 0; i < controls_.size() && i < state_.performanceControls.size(); ++i) {
        auto &slider = controls_[i]->value;
        if (slider.isMouseButtonDown()) continue;
        if (const auto *p = parameterOf(state_, state_.performanceControls[i].address))
            slider.setValue(p->value, juce::dontSendNotification);
    }
    juce::String problem = status_;
    if (problem.isEmpty()) problem = juce::String(state_.performanceError);
    if (problem.isEmpty() && state_.bankRoot.empty()) problem = "Choose a preset library: Songs, Setlists and layouts are kept in it";
    statusLabel_.setText(problem, juce::dontSendNotification);
}

void LivePanel::resized() {
    auto area = panel().reduced(20, 14);
    area.removeFromTop(34);
    auto bottom = area.removeFromBottom(32);
    close_.setBounds(bottom.removeFromRight(100));
    statusLabel_.setBounds(bottom);
    viewport_.setBounds(area);
    const int width = area.getWidth() - viewport_.getScrollBarThickness();
    juce::Rectangle<int> lines{0, 0, width, 100000};
    switchesTitle_.setBounds(lines.removeFromTop(24));
    {
        auto line = lines.removeFromTop(30);
        layout_.setBounds(line.removeFromLeft(200).reduced(2, 3));
        pagePrev_.setBounds(line.removeFromLeft(36).reduced(2, 3));
        pageLabel_.setBounds(line.removeFromLeft(200));
        pageNext_.setBounds(line.removeFromLeft(36).reduced(2, 3));
        addPage_.setBounds(line.removeFromLeft(100).reduced(2, 3));
        removePage_.setBounds(line.removeFromLeft(120).reduced(2, 3));
    }
    {
        auto line = lines.removeFromTop(30);
        startupLayout_.setBounds(line.removeFromLeft(260).reduced(2, 3));
        presetLayout_.setBounds(line.removeFromLeft(300).reduced(2, 3));
    }
    const int cell = width / static_cast<int>(switchesPerPage);
    auto buttons = lines.removeFromTop(60), names = lines.removeFromTop(28);
    lines.removeFromTop(4);
    footTitle_.setBounds(lines.removeFromTop(22));
    auto ccs = lines.removeFromTop(28), latches = lines.removeFromTop(24);
    for (std::size_t k = 0; k < switchesPerPage; ++k) {
        switches_[k]->setBounds(buttons.removeFromLeft(cell).reduced(4));
        labels_[k].setBounds(names.removeFromLeft(cell).reduced(4, 2));
        footCc_[k].setBounds(ccs.removeFromLeft(cell).reduced(4, 2));
        latching_[k].setBounds(latches.removeFromLeft(cell).reduced(4, 1));
    }
    footChannel_.setBounds(lines.removeFromTop(30).removeFromLeft(160).reduced(2, 3));
    lines.removeFromTop(10);
    setlistTitle_.setBounds(lines.removeFromTop(24));
    {
        auto line = lines.removeFromTop(30);
        setlist_.setBounds(line.removeFromLeft(200).reduced(2, 3));
        setlistName_.setBounds(line.removeFromLeft(200).reduced(2, 3));
        removeSetlist_.setBounds(line.removeFromLeft(130).reduced(2, 3));
    }
    position_.setBounds(lines.removeFromTop(28));
    {
        auto line = lines.removeFromTop(32);
        for (auto *b : {&previousSong_, &songStart_, &previousSection_, &nextSection_, &nextSong_})
            b->setBounds(line.removeFromLeft(110).reduced(2, 3));
    }
    for (auto &row : entries_) {
        auto line = lines.removeFromTop(28);
        row->remove.setBounds(line.removeFromRight(80).reduced(2, 2));
        row->down.setBounds(line.removeFromRight(60).reduced(2, 2));
        row->up.setBounds(line.removeFromRight(50).reduced(2, 2));
        row->play.setBounds(line.removeFromRight(60).reduced(2, 2));
        row->text.setBounds(line);
    }
    addEntry_.setBounds(lines.removeFromTop(30).withWidth(juce::jmin(width, 320)).reduced(2, 3));
    lines.removeFromTop(10);
    songsTitle_.setBounds(lines.removeFromTop(24));
    {
        auto line = lines.removeFromTop(30);
        song_.setBounds(line.removeFromLeft(200).reduced(2, 3));
        songName_.setBounds(line.removeFromLeft(200).reduced(2, 3));
        removeSong_.setBounds(line.removeFromLeft(120).reduced(2, 3));
    }
    for (auto &row : sections_) {
        auto line = lines.removeFromTop(28);
        row->remove.setBounds(line.removeFromRight(80).reduced(2, 2));
        row->down.setBounds(line.removeFromRight(60).reduced(2, 2));
        row->up.setBounds(line.removeFromRight(50).reduced(2, 2));
        row->play.setBounds(line.removeFromRight(60).reduced(2, 2));
        row->scene.setBounds(line.removeFromRight(150).reduced(2, 2));
        row->preset.setBounds(line.removeFromRight(200).reduced(2, 2));
        row->name.setBounds(line.reduced(2, 2));
    }
    addSection_.setBounds(lines.removeFromTop(30).withWidth(juce::jmin(width, 280)).reduced(2, 3));
    lines.removeFromTop(10);
    controlsTitle_.setBounds(lines.removeFromTop(24));
    for (auto &row : controls_) {
        auto line = lines.removeFromTop(30);
        row->remove.setBounds(line.removeFromRight(80).reduced(2, 3));
        row->high.setBounds(line.removeFromRight(70).reduced(2, 3));
        row->low.setBounds(line.removeFromRight(70).reduced(2, 3));
        row->label.setBounds(line.removeFromLeft(160).reduced(2, 3));
        row->value.setBounds(line.reduced(2, 3));
    }
    addControl_.setBounds(lines.removeFromTop(30).withWidth(juce::jmin(width, 360)).reduced(2, 3));
    lines.removeFromTop(10);
    backupTitle_.setBounds(lines.removeFromTop(24));
    {
        auto line = lines.removeFromTop(30);
        backupFirst_.setBounds(line.removeFromLeft(60).reduced(2, 3));
        backupLast_.setBounds(line.removeFromLeft(60).reduced(2, 3));
        backupSongs_.setBounds(line.removeFromLeft(160).reduced(2, 3));
        backupGlobal_.setBounds(line.removeFromLeft(130).reduced(2, 3));
        backup_.setBounds(line.removeFromLeft(110).reduced(2, 3));
        import_.setBounds(line.removeFromLeft(110).reduced(2, 3));
    }
    for (auto &row : importRows_) row->setBounds(lines.removeFromTop(26).reduced(2, 1));
    if (importApply_.isVisible()) {
        auto line = lines.removeFromTop(30);
        importApply_.setBounds(line.removeFromLeft(200).reduced(2, 3));
        importCancel_.setBounds(line.removeFromLeft(100).reduced(2, 3));
    }
    const auto reportLines = report_.getText().isEmpty() ? 0 : juce::StringArray::fromLines(report_.getText()).size();
    report_.setBounds(lines.removeFromTop(18 * reportLines + 4));
    content_.setSize(width, lines.getY() + 4);
}
} // namespace bessel::desktop

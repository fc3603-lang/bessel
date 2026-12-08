#include "PresetBrowser.hpp"
#include "Appearance.hpp"

namespace bessel::desktop {
namespace {
juce::String number(std::uint32_t slot) { return juce::String(slot + 1).paddedLeft('0', 3); }
} // namespace
PresetBrowser::PresetBrowser() {
    setComponentID("presetBrowser");
    setWantsKeyboardFocus(true);
    close_.setComponentID("presetBrowserClose");
    close_.setTooltip("Back to the rig (Esc)");
    close_.onClick = [this] { if (onClose) onClose(); };
    file_.setComponentID("presetFile");
    file_.setTooltip("Import or export a library or one preset; rename");
    file_.onClick = [this] { if (onFileMenu) onFileMenu(); };
    factory_.setComponentID("presetFactory");
    user_.setComponentID("presetUser");
    favorites_.setComponentID("presetFavorites");
    tags_.setComponentID("presetTags");
    factory_.setTooltip("Only the factory presets (click again for all)");
    user_.setTooltip("Only your presets, with the empty positions (click again for all)");
    favorites_.setTooltip("Only your favourites (right click a preset to mark one)");
    tags_.setTooltip("Only presets with these tags: any in a group, every group chosen");
    using Side = PresetFilter::Side;
    factory_.onClick = [this] {
        filter_.side = filter_.side == Side::factory ? Side::all : Side::factory;
        update();
    };
    user_.onClick = [this] {
        filter_.side = filter_.side == Side::user ? Side::all : Side::user;
        update();
    };
    favorites_.onClick = [this] {
        filter_.favorites = !filter_.favorites;
        update();
    };
    tags_.onClick = [this] { showTagMenu(); };
    for (auto *b : {&factory_, &user_, &favorites_, &tags_}) b->setClickingTogglesState(false);
    search_.setComponentID("presetSearch");
    search_.setTextToShowWhenEmpty("Search name or number", juce::Colours::grey);
    search_.onTextChange = [this] {
        filter_.search = search_.getText();
        update();
    };
    search_.onEscapeKey = [this] { if (onClose) onClose(); };
    list_.setComponentID("presetList");
    list_.setModel(this);
    list_.setRowHeight(28);
    note_.setComponentID("presetBrowserNote");
    for (auto *c : std::initializer_list<juce::Component *>{&close_, &file_, &factory_, &user_, &favorites_, &tags_, &search_, &list_, &note_})
        addAndMakeVisible(c);
    addChildComponent(prompt_);
}
PresetBrowser::Prompt::Prompt(PresetBrowser &owner) : owner_(owner) {
    setComponentID("presetUnsaved");
    setWantsKeyboardFocus(true);
    save.setComponentID("presetUnsavedSave");
    discard.setComponentID("presetUnsavedDiscard");
    cancel.setComponentID("presetUnsavedCancel");
    save.onClick = [&owner] { owner.answerUnsaved(Unsaved::save); };
    discard.onClick = [&owner] { owner.answerUnsaved(Unsaved::discard); };
    cancel.onClick = [&owner] { owner.answerUnsaved(Unsaved::cancel); };
    for (auto *b : {&save, &discard, &cancel}) addAndMakeVisible(b);
}
void PresetBrowser::Prompt::paint(juce::Graphics &g) {
    const auto &pal = currentPalette();
    g.fillAll(juce::Colours::black.withAlpha(.45f));
    const auto area = panel().toFloat();
    g.setColour(pal.panel);
    g.fillRoundedRectangle(area, 8);
    g.setColour(pal.line);
    g.drawRoundedRectangle(area, 8, 1);
    auto text = panel().reduced(20, 14);
    g.setColour(pal.text);
    g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
    g.drawText("Unsaved changes", text.removeFromTop(26), juce::Justification::centredLeft);
    g.setFont(juce::FontOptions(14.0f));
    g.setColour(pal.muted);
    g.drawFittedText(question, text.removeFromTop(48), juce::Justification::centredLeft, 2);
}
void PresetBrowser::Prompt::resized() {
    auto buttons = panel().reduced(20, 14).removeFromBottom(32);
    cancel.setBounds(buttons.removeFromRight(100));
    buttons.removeFromRight(10);
    discard.setBounds(buttons.removeFromRight(110));
    buttons.removeFromRight(10);
    save.setBounds(buttons.removeFromRight(100));
}
bool PresetBrowser::Prompt::keyPressed(const juce::KeyPress &key) {
    if (key == juce::KeyPress::escapeKey) owner_.answerUnsaved(Unsaved::cancel);
    return true; // The browser's own keys (Esc closes it) wait while this is open.
}
void PresetBrowser::askUnsaved(const juce::String &question, std::function<void(Unsaved)> answer) {
    answer_ = std::move(answer);
    prompt_.question = question;
    prompt_.setBounds(getLocalBounds());
    prompt_.setVisible(true);
    prompt_.toFront(false);
    if (prompt_.isShowing()) prompt_.grabKeyboardFocus();
    prompt_.repaint();
}
void PresetBrowser::answerUnsaved(Unsaved choice) {
    if (!prompt_.isVisible()) return;
    prompt_.setVisible(false);
    if (isShowing()) search_.grabKeyboardFocus();
    if (auto answer = std::exchange(answer_, nullptr)) answer(choice);
}
void PresetBrowser::setRows(std::vector<PresetRow> rows, std::optional<std::uint32_t> activeUserSlot) {
    rows_ = std::move(rows);
    active_ = activeUserSlot;
    update();
}
void PresetBrowser::setNote(const juce::String &text) {
    if (text == status_) return;
    status_ = text;
    update();
}
void PresetBrowser::setFilter(PresetFilter filter) {
    filter_ = std::move(filter);
    search_.setText(filter_.search, juce::dontSendNotification);
    update();
}
std::optional<PresetRow> PresetBrowser::selected() const {
    if (!selected_) return std::nullopt;
    for (const auto &row : shown_) // A row the filter hides is not acted on.
        if (row.factory == selected_->first && row.slot == selected_->second) return row;
    return std::nullopt;
}
void PresetBrowser::update() {
    shown_.clear();
    for (const auto &row : rows_)
        if (presetMatches(filter_, row)) shown_.push_back(row);
    using Side = PresetFilter::Side;
    factory_.setToggleState(filter_.side == Side::factory, juce::dontSendNotification);
    user_.setToggleState(filter_.side == Side::user, juce::dontSendNotification);
    favorites_.setToggleState(filter_.favorites, juce::dontSendNotification);
    const int chosen = juce::BigInteger(static_cast<juce::int64>(filter_.tags)).countNumberOfSetBits();
    tags_.setToggleState(chosen > 0, juce::dontSendNotification);
    tags_.setButtonText(chosen > 0 ? "By Tag (" + juce::String(chosen) + ")" : juce::String("By Tag"));
    list_.updateContent();
    int index = -1;
    for (std::size_t i = 0; i < shown_.size() && selected_; ++i)
        if (shown_[i].factory == selected_->first && shown_[i].slot == selected_->second) index = static_cast<int>(i);
    if (index >= 0) list_.selectRow(index, true, true);
    else list_.deselectAllRows();
    const juce::String empty = !shown_.empty() ? juce::String{}
                               : filter_.side == Side::factory ? "No factory presets yet."
                                                                : "No preset matches.";
    note_.setText(empty.isEmpty() ? status_ : status_.isEmpty() ? empty : empty + "  " + status_, juce::dontSendNotification);
    repaint();
}
void PresetBrowser::showTagMenu() {
    // Flat: a heading per group, the tags ticked; it opens again after each choice so several can
    // be ticked in turn.
    juce::PopupMenu menu;
    int bit = 0;
    for (const auto &group : presetTagGroups()) {
        menu.addSectionHeader(juce::String(std::string(group.name)));
        for (std::size_t i = 0; i < group.tags.size(); ++i, ++bit)
            menu.addItem(bit + 1, juce::String(std::string(group.tags[i])), true, (filter_.tags >> bit) & 1u);
    }
    menu.addSeparator();
    menu.addItem(1000, "Clear tags", filter_.tags != 0);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&tags_),
        [safe = juce::Component::SafePointer<PresetBrowser>(this)](int result) {
            if (!safe || result == 0) return;
            if (result == 1000) safe->filter_.tags = 0;
            else safe->filter_.tags ^= TagMask{1} << (result - 1);
            safe->update();
            if (result != 1000) safe->showTagMenu();
        });
}
void PresetBrowser::clickRow(int index, bool twice, bool menu) {
    if (index < 0 || index >= static_cast<int>(shown_.size())) return;
    const auto row = shown_[static_cast<std::size_t>(index)];
    selected_ = std::make_pair(row.factory, row.slot);
    list_.selectRow(index, true, true);
    if (menu) {
        if (onRowMenu) onRowMenu(row);
        return;
    }
    if (!row.empty() && onChoose) onChoose(row, twice); // An empty position: selected only.
    repaint();
}
void PresetBrowser::listBoxItemClicked(int row, const juce::MouseEvent &e) { clickRow(row, false, e.mods.isPopupMenu()); }
void PresetBrowser::selectedRowsChanged(int last) {
    if (last >= 0 && last < static_cast<int>(shown_.size()))
        selected_ = std::make_pair(shown_[static_cast<std::size_t>(last)].factory, shown_[static_cast<std::size_t>(last)].slot);
}
void PresetBrowser::listBoxItemDoubleClicked(int row, const juce::MouseEvent &e) {
    if (!e.mods.isPopupMenu()) clickRow(row, true);
}
void PresetBrowser::paintListBoxItem(int index, juce::Graphics &g, int width, int height, bool selected) {
    if (index < 0 || index >= static_cast<int>(shown_.size())) return;
    const auto &pal = currentPalette();
    const auto &row = shown_[static_cast<std::size_t>(index)];
    const bool active = !row.factory && active_ == row.slot;
    if (selected) g.fillAll(pal.accent.withAlpha(.25f));
    auto area = juce::Rectangle<int>(0, 0, width, height).reduced(10, 0);
    g.setFont(juce::FontOptions(14.0f, active ? juce::Font::bold : juce::Font::plain));
    g.setColour(active ? pal.accent : pal.muted);
    g.drawText((row.factory ? "F" : "") + number(row.slot), area.removeFromLeft(56), juce::Justification::centredLeft);
    g.setColour(row.favorite ? pal.accent : pal.muted.withAlpha(.4f));
    g.drawText(row.favorite ? juce::String::fromUTF8("★") : juce::String(), area.removeFromLeft(22), juce::Justification::centred);
    juce::StringArray tags;
    for (const auto &t : tagNames(row.tags)) tags.add(juce::String(t));
    g.setColour(pal.muted);
    g.setFont(juce::FontOptions(12.0f));
    g.drawText(tags.joinIntoString("  "), area.removeFromRight(juce::jmin(360, area.getWidth() / 2)), juce::Justification::centredRight);
    g.setFont(juce::FontOptions(14.0f, active ? juce::Font::bold : juce::Font::plain));
    g.setColour(row.empty() ? pal.muted : active ? pal.accent : pal.text);
    g.drawText(row.empty() ? juce::String("Empty") : row.name, area, juce::Justification::centredLeft);
}
void PresetBrowser::paint(juce::Graphics &g) {
    const auto &pal = currentPalette();
    g.fillAll(pal.background);
    g.setColour(pal.text);
    g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
    g.drawText("Presets", juce::Rectangle<int>(52, 12, 90, 30), juce::Justification::centredLeft);
    list_.setColour(juce::ListBox::backgroundColourId, pal.field);
    list_.setColour(juce::ListBox::outlineColourId, pal.line);
    note_.setColour(juce::Label::textColourId, pal.muted);
}
void PresetBrowser::resized() {
    auto area = getLocalBounds().reduced(12);
    auto top = area.removeFromTop(30);
    close_.setBounds(top.removeFromLeft(30));
    top.removeFromLeft(100); // The title.
    for (auto [button, width] : {std::pair<juce::Button *, int>{&file_, 70}, {&factory_, 80}, {&user_, 70}, {&favorites_, 90}, {&tags_, 110}}) {
        button->setBounds(top.removeFromLeft(width).reduced(2, 0));
        if (button == &file_) top.removeFromLeft(14);
    }
    top.removeFromLeft(12);
    search_.setBounds(top.removeFromLeft(juce::jmin(320, top.getWidth())));
    area.removeFromTop(10);
    note_.setBounds(area.removeFromBottom(24));
    area.removeFromBottom(6);
    list_.setBounds(area);
    prompt_.setBounds(getLocalBounds());
}
bool PresetBrowser::keyPressed(const juce::KeyPress &key) {
    if (key == juce::KeyPress::escapeKey) {
        if (onClose) onClose();
        return true;
    }
    return false;
}
void PresetBrowser::visibilityChanged() {
    if (!isVisible()) answerUnsaved(Unsaved::cancel); // Closed with the question open: nothing loads.
    if (isShowing()) (prompt_.isVisible() ? static_cast<juce::Component &>(prompt_) : search_).grabKeyboardFocus();
}
} // namespace bessel::desktop

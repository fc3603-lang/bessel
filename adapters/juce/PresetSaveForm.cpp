#include "PresetSaveForm.hpp"

namespace bessel::desktop {
PresetSaveForm::PresetSaveForm(std::shared_ptr<const PresetBankSnapshot> bank,
                               juce::String initialName, std::uint32_t selected, TagMask tags, bool renaming)
    : bank_(std::move(bank)), renaming_(renaming) {
    name_.setComponentID("presetName");
    position_.setComponentID("presetPosition");
    overwrite_.setComponentID("presetOverwrite");
    addAndMakeVisible(name_);
    addAndMakeVisible(position_);
    addAndMakeVisible(overwrite_);
    addAndMakeVisible(nameLabel_);
    addAndMakeVisible(positionLabel_);
    nameLabel_.setText("Name", juce::dontSendNotification);
    positionLabel_.setText("Position", juce::dontSendNotification);
    name_.setText(initialName, false);
    name_.setMultiLine(false);
    name_.onReturnKey = [this] { if (onSubmit) onSubmit(); };
    name_.onEscapeKey = [this] { if (onCancel) onCancel(); };
    position_.setEditableText(false);
    for (std::uint32_t slot = 0; slot < presetBankSlotCount; ++slot) {
        const auto entryName = bank_ && bank_->slots[slot]
            ? juce::String(bank_->slots[slot]->name) : juce::String("Empty");
        position_.addItem(juce::String(slot + 1).paddedLeft('0', 3) + "  " + entryName,
                          static_cast<int>(slot + 1));
    }
    position_.setSelectedId(static_cast<int>(selected < presetBankSlotCount ? selected + 1 : 1),
                            juce::dontSendNotification);
    position_.onChange = [this] { positionChanged(); };
    positionChanged();
    position_.setEnabled(!renaming_);
    if (renaming_) overwrite_.setVisible(false);
    for (std::size_t g = 0; g < groupLabels_.size(); ++g) {
        groupLabels_[g].setText(juce::String(std::string(presetTagGroups()[g].name)), juce::dontSendNotification);
        addAndMakeVisible(groupLabels_[g]);
    }
    for (int bit = 0; bit < presetTagCount(); ++bit) {
        auto &b = tagButtons_[static_cast<std::size_t>(bit)];
        b.setButtonText(juce::String(std::string(presetTagName(bit))));
        b.setComponentID("presetTag" + b.getButtonText());
        b.setToggleState((tags >> bit) & 1u, juce::dontSendNotification);
        addAndMakeVisible(b);
    }
    setSize(600, 236);
}
juce::String PresetSaveForm::presetName() const { return name_.getText().trim(); }
void PresetSaveForm::focusName() {
    name_.grabKeyboardFocus();
    name_.selectAll();
}
std::uint32_t PresetSaveForm::selectedSlot() const {
    const auto selected = position_.getSelectedId();
    return selected >= 1 && selected <= static_cast<int>(presetBankSlotCount)
        ? static_cast<std::uint32_t>(selected - 1) : 0;
}
TagMask PresetSaveForm::tags() const {
    TagMask mask{};
    for (int bit = 0; bit < presetTagCount(); ++bit)
        if (tagButtons_[static_cast<std::size_t>(bit)].getToggleState()) mask |= TagMask{1} << bit;
    return mask;
}
bool PresetSaveForm::replaceApproved() const {
    return selectedSlotOccupied() && overwrite_.getToggleState();
}
bool PresetSaveForm::selectedSlotOccupied() const {
    return bank_ && bank_->slots[selectedSlot()].has_value();
}
void PresetSaveForm::positionChanged() {
    const auto selected = position_.getSelectedId();
    if (selected < 1 || selected > static_cast<int>(presetBankSlotCount))
        position_.setSelectedId(1, juce::dontSendNotification);
    overwrite_.setToggleState(false, juce::dontSendNotification);
    overwrite_.setVisible(!renaming_ && selectedSlotOccupied());
}
void PresetSaveForm::resized() {
    const auto width = getWidth();
    constexpr int margin = 8, label = 72, gap = 8, row = 28;
    const auto fieldX = margin + label + gap;
    const auto fieldWidth = juce::jmax(1, width - fieldX - margin);
    nameLabel_.setBounds(margin, 8, label, row);
    name_.setBounds(fieldX, 8, fieldWidth, row);
    positionLabel_.setBounds(margin, 48, label, row);
    position_.setBounds(fieldX, 48, fieldWidth, row);
    overwrite_.setBounds(fieldX, 84, fieldWidth, 28);
    // Tags: a line per group (wrapping), each tag a toggle.
    int y = 120, bit = 0;
    constexpr int tagWidth = 74, tagHeight = 24; // Six a line from 540 wide.
    for (std::size_t g = 0; g < groupLabels_.size(); ++g) {
        groupLabels_[g].setBounds(margin, y, label, tagHeight);
        int x = fieldX;
        for (std::size_t i = 0; i < presetTagGroups()[g].tags.size(); ++i, ++bit) {
            if (x + tagWidth > width - margin && x > fieldX) { x = fieldX; y += tagHeight; }
            tagButtons_[static_cast<std::size_t>(bit)].setBounds(x, y, tagWidth, tagHeight);
            x += tagWidth;
        }
        y += tagHeight + 4;
    }
}
} // namespace bessel::desktop

#include "PresetSaveForm.hpp"

namespace bessel::desktop {
PresetSaveForm::PresetSaveForm(std::shared_ptr<const PresetBankSnapshot> bank,
                               juce::String initialName, std::uint32_t selected)
    : bank_(std::move(bank)) {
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
    setSize(440, 140);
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
    overwrite_.setVisible(selectedSlotOccupied());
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
    overwrite_.setBounds(fieldX, 88, fieldWidth, juce::jmax(1, juce::jmin(40, getHeight() - 96)));
}
} // namespace bessel::desktop

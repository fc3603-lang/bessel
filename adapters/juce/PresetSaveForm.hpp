#pragma once

#include "bessel/application/preset_bank.hpp"
#include "PresetTags.hpp"
#include <array>
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <memory>

namespace bessel::desktop {
class PresetSaveForm final : public juce::Component {
  public:
    // tags: ticked at first. renaming: the position is fixed (Rename in the preset browser).
    PresetSaveForm(std::shared_ptr<const PresetBankSnapshot> bank,
                   juce::String initialName, std::uint32_t selectedSlot, TagMask tags = 0, bool renaming = false);
    TagMask tags() const;
    bool renaming() const { return renaming_; }
    juce::String presetName() const;
    std::uint32_t selectedSlot() const;
    bool replaceApproved() const;
    // Puts the caret in the name, all of it selected, for typing over.
    void focusName();
    // Return / Esc in the name field.
    std::function<void()> onSubmit, onCancel;
    void resized() override;

  private:
    bool selectedSlotOccupied() const;
    void positionChanged();
    std::shared_ptr<const PresetBankSnapshot> bank_;
    juce::TextEditor name_;
    juce::ComboBox position_;
    juce::ToggleButton overwrite_{"Replace existing preset"};
    juce::Label nameLabel_, positionLabel_;
    std::array<juce::Label, 3> groupLabels_;
    std::array<juce::ToggleButton, 32> tagButtons_; // The first presetTagCount() are used.
    bool renaming_{};
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PresetSaveForm)
};
} // namespace bessel::desktop

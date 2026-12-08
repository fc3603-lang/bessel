#include "PresetSaveForm.hpp"
#include "support/test_harness.hpp"
#include <limits>
#include <memory>

using namespace bessel;
using namespace bessel::desktop;
using namespace bessel::test;

namespace {
juce::Component *findComponent(juce::Component &root, const juce::String &id) {
    if (root.getComponentID() == id) return &root;
    for (auto *child : root.getChildren())
        if (auto *found = findComponent(*child, id)) return found;
    return nullptr;
}
template <typename Widget>
Widget &widget(PresetSaveForm &form, const juce::String &id) {
    auto *found = dynamic_cast<Widget *>(findComponent(form, id));
    CHECK(found);
    return *found;
}
std::shared_ptr<PresetBankSnapshot> bankWithOccupiedBoundaries() {
    auto bank = std::make_shared<PresetBankSnapshot>();
    bank->slots[0] = PresetBankEntry{"First clean", {1, "first"}};
    bank->slots[40] = PresetBankEntry{"Café blues", {2, "middle"}};
    bank->slots[119] = PresetBankEntry{"Last lead", {3, "last"}};
    return bank;
}
}

// Catches missing positions, one-based save results, and names bound to the wrong slot.
BESSEL_TEST(preset_save_form_lists_and_selects_every_position, "preset_save_form") {
    juce::ScopedJuceInitialiser_GUI gui;
    PresetSaveForm form(bankWithOccupiedBoundaries(), "New preset", 40);
    auto &position = widget<juce::ComboBox>(form, "presetPosition");
    CHECK(position.getNumItems() == 120);
    CHECK(position.getItemText(0) == "001  First clean");
    CHECK(position.getItemText(1) == "002  Empty");
    CHECK(position.getItemText(40) == juce::String::fromUTF8("041  Café blues"));
    CHECK(position.getItemText(119) == "120  Last lead");
    CHECK(position.getSelectedId() == 41);
    CHECK(form.selectedSlot() == 40);
    CHECK(!position.isTextEditable());
    for (int item = 0; item < 120; ++item) {
        CHECK(position.getItemId(item) == item + 1);
        position.setSelectedId(item + 1, juce::sendNotificationSync);
        CHECK(form.selectedSlot() == static_cast<std::uint32_t>(item));
    }
}

// Catches lossy Unicode conversion, missing trim, and a character cap masquerading as byte validation.
BESSEL_TEST(preset_save_form_returns_trimmed_edited_unicode_name, "preset_save_form") {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto initial = juce::String::fromUTF8("  蓝调 Café 🎸  ");
    PresetSaveForm form(bankWithOccupiedBoundaries(), initial, 0);
    auto &name = widget<juce::TextEditor>(form, "presetName");
    CHECK(name.getText() == initial);
    CHECK(form.presetName() == juce::String::fromUTF8("蓝调 Café 🎸"));
    name.setText(juce::String::fromUTF8("  夜色 Lead  "), false);
    CHECK(form.presetName() == juce::String::fromUTF8("夜色 Lead"));
    name.setText("     ", false);
    CHECK(form.presetName().isEmpty());
    const auto longName = juce::String::repeatedString(juce::String::fromUTF8("声"), 100);
    CHECK(longName.getNumBytesAsUTF8() == 300);
    name.setText(longName, false);
    CHECK(form.presetName() == longName);
}

// Catches implicit overwrite permission and consent leaking to another occupied position.
BESSEL_TEST(preset_save_form_requires_fresh_consent_for_each_occupied_position, "preset_save_form") {
    juce::ScopedJuceInitialiser_GUI gui;
    PresetSaveForm form(bankWithOccupiedBoundaries(), "New", 0);
    auto &position = widget<juce::ComboBox>(form, "presetPosition");
    auto &overwrite = widget<juce::ToggleButton>(form, "presetOverwrite");
    CHECK(overwrite.isVisible());
    CHECK(!overwrite.getToggleState());
    CHECK(!form.replaceApproved());
    overwrite.setToggleState(true, juce::sendNotificationSync);
    CHECK(form.replaceApproved());
    position.setSelectedId(41, juce::sendNotificationSync);
    CHECK(form.selectedSlot() == 40);
    CHECK(overwrite.isVisible());
    CHECK(!overwrite.getToggleState());
    CHECK(!form.replaceApproved());
    overwrite.setToggleState(true, juce::sendNotificationSync);
    CHECK(form.replaceApproved());
    position.setSelectedId(2, juce::sendNotificationSync);
    CHECK(!overwrite.isVisible());
    CHECK(!overwrite.getToggleState());
    CHECK(!form.replaceApproved());
    position.setSelectedId(1, juce::sendNotificationSync);
    CHECK(overwrite.isVisible());
    CHECK(!overwrite.getToggleState());
    CHECK(!form.replaceApproved());
}

// Catches an always-visible overwrite control and hidden consent affecting an empty save.
BESSEL_TEST(preset_save_form_empty_positions_never_approve_replacement, "preset_save_form") {
    juce::ScopedJuceInitialiser_GUI gui;
    PresetSaveForm form(bankWithOccupiedBoundaries(), "New", 1);
    auto &position = widget<juce::ComboBox>(form, "presetPosition");
    auto &overwrite = widget<juce::ToggleButton>(form, "presetOverwrite");
    CHECK(form.selectedSlot() == 1);
    CHECK(!overwrite.isVisible());
    CHECK(!form.replaceApproved());
    overwrite.setToggleState(true, juce::sendNotificationSync);
    CHECK(!form.replaceApproved());
    position.setSelectedId(120, juce::sendNotificationSync);
    CHECK(overwrite.isVisible());
    CHECK(!overwrite.getToggleState());
    CHECK(!form.replaceApproved());
}

// Catches out-of-range snapshot indexing and unsigned underflow when selection is cleared.
BESSEL_TEST(preset_save_form_invalid_inputs_fall_back_to_first_position, "preset_save_form") {
    juce::ScopedJuceInitialiser_GUI gui;
    for (const auto requested : {0u, 119u, 120u, std::numeric_limits<std::uint32_t>::max()}) {
        PresetSaveForm form({}, "No library snapshot", requested);
        auto &position = widget<juce::ComboBox>(form, "presetPosition");
        auto &overwrite = widget<juce::ToggleButton>(form, "presetOverwrite");
        CHECK(position.getNumItems() == 120);
        CHECK(form.selectedSlot() == (requested == 119 ? 119u : 0u));
        CHECK(!overwrite.isVisible());
        CHECK(!form.replaceApproved());
        position.setSelectedId(0, juce::sendNotificationSync);
        CHECK(form.selectedSlot() == 0);
        CHECK(position.getSelectedId() == 1);
        position.setSelectedId(121, juce::sendNotificationSync);
        CHECK(form.selectedSlot() == 0);
        CHECK(position.getSelectedId() == 1);
    }
}

// Catches stale fixed bounds and labels or consent controls covering another input.
BESSEL_TEST(preset_save_form_resizing_keeps_visible_controls_inside_and_separate, "preset_save_form") {
    juce::ScopedJuceInitialiser_GUI gui;
    PresetSaveForm form(bankWithOccupiedBoundaries(), "New", 0);
    CHECK(form.getWidth() >= 400);
    CHECK(form.getHeight() >= 120);
    // Its own size and larger (12-08: the tags need 600 x 236).
    for (const auto size : {juce::Point<int>{540, form.getHeight()}, {form.getWidth(), form.getHeight()}, {640, 260}, {760, 300}}) {
        form.setSize(size.x, size.y);
        int labels = 0;
        for (auto *child : form.getChildren()) {
            if (dynamic_cast<juce::Label *>(child)) ++labels;
            if (!child->isVisible()) continue;
            CHECK(!child->getBounds().isEmpty());
            CHECK(form.getLocalBounds().contains(child->getBounds()));
            for (auto *other : form.getChildren())
                if (other != child && other->isVisible())
                    CHECK(!child->getBounds().intersects(other->getBounds()));
        }
        CHECK(labels >= 2);
        CHECK(widget<juce::TextEditor>(form, "presetName").getWidth() >= 160);
        CHECK(widget<juce::ComboBox>(form, "presetPosition").getWidth() >= 160);
    }
}

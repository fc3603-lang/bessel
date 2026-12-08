#pragma once

#include "PresetTags.hpp"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <optional>
#include <vector>

namespace bessel::desktop {
// The preset browser (12-08): over the whole editor. A top row (x, File, Factory, User,
// Favorites, By Tag, search) over the list the filter leaves. A click on a preset loads it; a
// double click loads it and closes the browser; a click on an empty position only selects it
// (File > Import preset... then fills it). Right click: the row's menu. Menus stay flat.
class PresetBrowser final : public juce::Component, private juce::ListBoxModel {
  public:
    PresetBrowser();
    // Every position of each library, and the one this window is bound to.
    void setRows(std::vector<PresetRow> rows, std::optional<std::uint32_t> activeUserSlot);
    void setNote(const juce::String &);
    const PresetFilter &filter() const { return filter_; }
    void setFilter(PresetFilter);
    const std::vector<PresetRow> &shown() const { return shown_; }
    std::optional<PresetRow> selected() const;
    // A click on the index-th row shown (as the list takes one): twice is a double click; menu a
    // right click.
    void clickRow(int index, bool twice, bool menu = false);
    std::function<void(const PresetRow &, bool close)> onChoose;
    std::function<void(const PresetRow &)> onRowMenu;
    std::function<void()> onFileMenu, onClose;
    // Over the browser, before a click replaces a sound with unsaved edits (12-09): Save, Don't Save
    // or Cancel (also Esc). A click beside it does nothing.
    enum class Unsaved { cancel, save, discard };
    void askUnsaved(const juce::String &question, std::function<void(Unsaved)> answer);
    bool asking() const { return prompt_.isVisible(); }
    void answerUnsaved(Unsaved); // As its buttons do.
    void paint(juce::Graphics &) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress &) override;
    void visibilityChanged() override;

  private:
    int getNumRows() override { return static_cast<int>(shown_.size()); }
    void paintListBoxItem(int row, juce::Graphics &, int width, int height, bool selected) override;
    void listBoxItemClicked(int row, const juce::MouseEvent &) override;
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent &) override;
    void selectedRowsChanged(int lastRowSelected) override; // Keys move the selection too.
    void update();
    void showTagMenu();
    std::vector<PresetRow> rows_, shown_;
    std::optional<std::uint32_t> active_;
    std::optional<std::pair<bool, std::uint32_t>> selected_; // factory, slot
    PresetFilter filter_;
    juce::TextButton close_{"x"}, file_{"File"}, factory_{"Factory"}, user_{"User"}, favorites_{"Favorites"}, tags_{"By Tag"};
    juce::TextEditor search_;
    juce::ListBox list_;
    juce::Label note_;
    juce::String status_; // The editor's line; an empty list adds why.
    class Prompt final : public juce::Component {
      public:
        explicit Prompt(PresetBrowser &);
        void paint(juce::Graphics &) override;
        void resized() override;
        bool keyPressed(const juce::KeyPress &) override;
        void mouseDown(const juce::MouseEvent &) override {} // Nothing behind it takes the click.
        juce::Rectangle<int> panel() const { return getLocalBounds().withSizeKeepingCentre(juce::jmin(getWidth() - 20, 460), 150); }
        juce::String question;
        juce::TextButton save{"Save"}, discard{"Don't Save"}, cancel{"Cancel"};
      private:
        PresetBrowser &owner_;
    };
    Prompt prompt_{*this};
    std::function<void(Unsaved)> answer_;
};
} // namespace bessel::desktop

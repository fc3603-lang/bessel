#pragma once

#include "bessel/modules/drive_models.hpp"
#include "bessel/modules/effect_models.hpp"
#include "bessel/modules/head_models.hpp"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace bessel::desktop {
// One model in a browser's catalogue: its title starts with its number.
struct ModelEntry {
    std::string_view typeId, title;
    int number, group, style; // group / style: indexes into the catalogue's filter names.
};
// The models of one kind of module: the amp heads, the drives.
struct ModelCatalogue {
    std::string_view heading, menuName;             // "Amp model", "Amp" (the add menu's entry)
    std::vector<std::string_view> groups, styles;    // The filter buttons; the style list (empty: none).
    std::vector<ModelEntry> entries;
    int lastNumber{};
};
// The catalogue a module type belongs to (heads, drives, reverbs, delays, choruses, flangers, phasers), or nullptr.
const ModelCatalogue *modelCatalogueFor(std::string_view typeId);

// The add menu (12-08): one flat list of block names, in sections. A block with several kinds
// (Delay: the catalogue, Multitap, Ten-Tap...) offers them in the card's Type list, which
// replaces the module. A kind is a module type and every type of the same model catalogue.
struct BlockKind {
    std::string_view label, anchor;
};
struct BlockGroup {
    std::string_view name;
    std::vector<BlockKind> kinds;
    bool sectionStart{}; // A separator goes before it.
};
const std::vector<BlockGroup> &blockGroups();
bool blockKindHas(const BlockKind &, std::string_view typeId);
// Where a type is listed: its group and kind, or {nullptr, -1} (hidden: the Cab IR and the IR
// Player, reached from the Cab's browser or kept only for old presets).
struct BlockPlace {
    const BlockGroup *group{};
    int kind{-1};
};
BlockPlace blockPlaceOf(std::string_view typeId);

// The model browser: every model of one catalogue (the amp heads, the drives) a page at a time, in
// name order, narrowed by group, style, a number range and a fuzzy name search. The pages lie
// side by side and scroll continuously under a swipe or a drag, settling on a page when it ends
// (as a touch screen pages); a mouse wheel turns a page a notch. Wheel up and a leftward swipe or
// drag go to the next page, wheel down and a rightward one to the previous. Opened from the
// selected module's card under the grid; a click on a model replaces the module in place and keeps the
// browser open, so models can be compared one after another; a right click replaces it and
// closes the browser. Inside the editor, never a window of its own.
class ModelBrowser final : public juce::Component {
  public:
    static constexpr int columns = 4, rows = 16, perPage = columns * rows;
    static constexpr int rangeSize = 50; // The number ranges (1-50, 51-100...) of a catalogue larger than a page.
    // The models that pass the filters (group / style: an index into the catalogue's, or -1 for
    // all; range: 1 for the first number range..., or 0 for all), in
    // name order. A query of a number range ("100-150") picks by number, in number order, as a
    // range does. Any other query: best match first (each word of it must be in the name or the
    // title, as a whole or, from four letters, with its letters in order and close together;
    // a query of one number puts the model of that number first), name order among equals.
    std::vector<const ModelEntry *> list(const juce::String &query, int group, int style, int range = 0) const;
    int ranges() const; // How many number ranges (0 when the catalogue fits on one page).
    // How well the query matches the name: 0 is no match, higher is better.
    static int match(const juce::String &query, const juce::String &name);
    // The page movement a wheel event asks for (positive: towards later pages): the larger of its
    // two axes, by the hand's direction whatever the system's scroll direction setting.
    static float pagewards(const juce::MouseWheelDetails &);

    explicit ModelBrowser(std::function<void(const std::string &typeId)> choose);
    ~ModelBrowser() override;
    // Opens on the page that holds the current model of that catalogue (its filters cleared when it
    // is another catalogue's); enabled: whether a choice may be made now.
    void open(const ModelCatalogue &, const std::string &currentType, bool enabled);
    const ModelCatalogue *catalogue() const { return catalogue_; }
    // The Cab's and the NAM Amp's browser (12-08): Factory (a catalogue) and User (the files of
    // the asset library, as entries whose typeId is "file:" + path), with Import and Export.
    // Export is offered only for a User file (factory cabs are not exported).
    struct Shelf {
        const ModelCatalogue *factory{}, *user{}; // NAM: no factory.
        juce::String importText, exportText;
        std::function<void()> onImport, onExport;
    };
    void openShelf(const Shelf &, const std::string &currentType, bool enabled);
    bool showsShelf() const { return shelf_.user != nullptr; }
    // Follows the shown state while open (the head may have been replaced meanwhile).
    void sync(const std::string &currentType, bool enabled);
    void paint(juce::Graphics &) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent &) override; // Nothing behind it takes the click; a page dot turns there.
    // Esc closes; Page Up / Down turn (in the search box too), as do the arrows outside it.
    bool keyPressed(const juce::KeyPress &) override;
    juce::Rectangle<int> panel() const;
    // For tests and the status line.
    const std::vector<const ModelEntry *> &shown() const { return shown_; }
    int page() const; // The page it shows or is settling on.
    int pages() const;
    float position() const; // In pages, between them while scrolling.
    void setQuery(const juce::String &);
    void setGroup(int);
    void setStyle(int);
    void setRange(int);
    void setPage(int);    // At once.
    void turn(int pages); // Scrolls there.
    // What a click (close: a right click) on the shown model at index does.
    void choose(std::size_t index, bool close);

  private:
    class Grid;
    void update(); // Re-filters, keeps the page in range, relabels.
    void relabel();
    void pageChanged(); // The page label and dots.
    std::function<void(const std::string &)> choose_;
    std::string current_;
    bool enabled_{true};
    void rebuild(); // The filter buttons for the catalogue.
    const ModelCatalogue *catalogue_{};
    std::vector<const ModelEntry *> shown_;
    int group_{-1}, style_{-1}, range_{};
    juce::TextEditor search_;
    std::vector<std::unique_ptr<juce::TextButton>> groupButtons_; // All, then each group that has models.
    std::vector<std::unique_ptr<juce::TextButton>> rangeButtons_; // All, then each range.
    juce::ComboBox styleBox_;
    juce::TextButton close_{"Close"};
    Shelf shelf_;
    juce::TextButton factoryTab_{"Factory"}, userTab_{"User"}, import_, export_;
    void showSide(const ModelCatalogue &); // One side of the shelf, its filters cleared.
    void show(const ModelCatalogue &, const std::string &currentType, bool enabled);
    juce::Label pageLabel_, count_;
    std::unique_ptr<Grid> grid_;
    struct PageKeys final : juce::KeyListener {
        explicit PageKeys(ModelBrowser &b) : browser(b) {}
        bool keyPressed(const juce::KeyPress &key, juce::Component *) override {
            if (key == juce::KeyPress::pageDownKey) { browser.turn(1); return true; }
            if (key == juce::KeyPress::pageUpKey) { browser.turn(-1); return true; }
            return false;
        }
        ModelBrowser &browser;
    } pageKeys_{*this};
    juce::Rectangle<int> dots_;
};
} // namespace bessel::desktop

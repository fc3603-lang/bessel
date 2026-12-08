#pragma once

#include "BesselProcessor.hpp"
#include "LibraryBackup.hpp"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <memory>

namespace bessel::desktop {
// Live: the footswitch page shown (click a switch to press it, hold the mouse down
// holdMilliseconds for its hold action, right-click to set it up), the foot controller's CCs, the
// Setlist with its navigation, the Songs and their sections, and the Performance page of the
// sound. Songs, Setlists and layouts belong to the preset library; the Performance page to the
// preset. Inside the editor (as the Control Map), never a window of its own.
class LivePanel final : public juce::Component {
  public:
    LivePanel(BesselProcessor &, std::function<void()> refresh);
    ~LivePanel() override;
    void sync(const EditorState &); // From the shown state; rows rebuilt only when they change.
    void paint(juce::Graphics &) override;
    void lookAndFeelChanged() override; // Status colour from the appearance in use.
    void resized() override;
    void mouseDown(const juce::MouseEvent &) override {} // Nothing behind it takes the click.
    juce::Rectangle<int> panel() const;
    // What the switch set-up menu does (also for tests): switch k of the page shown gets this
    // press or hold action.
    bool assignSwitch(std::size_t k, bool hold, SwitchBinding);
    // The text of the status line: the last refusal or error.
    juce::String status() const;
    // The choices the set-up menu offers for the shown sound, with their names.
    std::vector<std::pair<SwitchBinding, juce::String>> switchChoices() const;
    juce::String describe(const SwitchBinding &) const;

  private:
    class SwitchButton;
    struct EntryRow;
    struct SectionRow;
    struct ControlRow;
    bool send(PerformanceSet next);
    void say(const juce::String &text);
    void refreshSoon(); // The editor's refresh, after the callback that asks for it.
    // Whether the rows were built from the state shown now; a row edit made on older rows is
    // refused (its index may mean another item) and the rows are rebuilt.
    bool current() const;
    void stale();
    void rebuild();
    void syncLive();
    void showSwitchMenu(std::size_t k);
    void commitFootControllers();
    void checkLearn();
    juce::String key() const;
    BesselProcessor &processor_;
    std::function<void()> refresh_;
    EditorState state_;
    PerformanceSet set_;
    juce::String key_, status_;
    std::size_t shownSetlist_{}, shownSong_{};
    std::optional<std::size_t> learning_;
    std::optional<std::size_t> editing_; // The switch the set-up menu is for, while its choices are made.
    bool dragging_{}; // A Performance slider's host gesture is open (closed before its row goes).
    std::pair<std::string, std::string> dragged_; // Its (instance, parameter).
    void endDrag();
    std::uint64_t learnSince_{};
    // Footswitches.
    juce::Label switchesTitle_, pageLabel_, footTitle_;
    juce::ComboBox layout_, footChannel_;
    juce::TextButton pagePrev_{"<"}, pageNext_{">"}, addPage_{"Add page"}, removePage_{"Remove page"};
    std::array<std::unique_ptr<SwitchButton>, switchesPerPage> switches_;
    std::array<juce::TextEditor, switchesPerPage> labels_, footCc_;
    std::array<juce::ToggleButton, switchesPerPage> latching_;
    juce::ComboBox startupLayout_, presetLayout_; // The startup layout; the playing preset's own one.
    std::array<juce::String, switchesPerPage> labelShown_, ccShown_;
    // Setlist.
    juce::Label setlistTitle_, position_;
    juce::ComboBox setlist_, addEntry_;
    juce::TextEditor setlistName_;
    juce::String setlistNameShown_;
    juce::TextButton removeSetlist_{"Remove Setlist"};
    juce::TextButton songStart_{"|< Song"}, previousSection_{"< Section"}, nextSection_{"Section >"},
        previousSong_{"<< Song"}, nextSong_{"Song >>"};
    std::vector<std::unique_ptr<EntryRow>> entries_;
    // Songs.
    juce::Label songsTitle_;
    juce::ComboBox song_;
    juce::TextEditor songName_;
    juce::String songNameShown_;
    juce::TextButton removeSong_{"Remove Song"}, addSection_{"Add section (the sound playing)"};
    std::vector<std::unique_ptr<SectionRow>> sections_;
    // Performance page.
    juce::Label controlsTitle_;
    juce::ComboBox addControl_;
    std::vector<std::pair<ParameterAddress, juce::String>> candidates_;
    std::vector<std::unique_ptr<ControlRow>> controls_;
    // Backup and import of the library (and Global Setup).
    juce::Label backupTitle_;
    juce::TextEditor backupFirst_, backupLast_;
    juce::ToggleButton backupSongs_{"Songs and layouts"}, backupGlobal_{"Global Setup"};
    juce::TextButton backup_{"Back up..."}, import_{"Import..."}, importApply_{"Import the ticked items"},
        importCancel_{"Cancel"};
    std::unique_ptr<juce::FileChooser> chooser_;
    juce::File importing_;
    std::string importRoot_; // The library the preview was made against.
    ImportPreview preview_;
    std::vector<std::unique_ptr<juce::ToggleButton>> importRows_;
    juce::Label report_;
    void startBackup();
    void startImport();
    void showPreview();
    void showReport(const BackupReport &, const juce::String &what);
  public:
    // Tests: back up to / preview and import from this folder, as the buttons do after their choosers.
    void backUpTo(const juce::File &folder);
    void previewFrom(const juce::File &folder);
    void tickImport(std::size_t item, bool take);
    void applyImport();
    const ImportPreview &shownPreview() const { return preview_; }
    juce::String shownReport() const { return report_.getText(); }
  private:
    juce::Label statusLabel_;
    juce::Viewport viewport_;
    juce::Component content_;
    juce::TextButton close_{"Close"};
};
} // namespace bessel::desktop

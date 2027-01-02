#pragma once

#include "Extras.hpp"
#include "Frame.hpp"
#include "Painted.hpp"
#include "Shell.hpp"
#include "Thumbnails.hpp"

#include "rmw/model/Model.hpp"
#include "rmw/base/Error.hpp"
#include "rmw/client/CoreClient.hpp"
#include "rmw/domain/CursorArt.hpp"
#include "rmw/domain/IconArt.hpp"
#include "rmw/domain/PluginManifest.hpp"
#include "rmw/ipc/JsonRpc.hpp"
#include "rmw/settings/Model.hpp"
#include "rmw/settings/WallpaperEngine.hpp"

#include <app.h>

#include <Personal.hpp> // rmw-bar's: a city and where it is

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace rmw::settingsapp
{

// The settings window (docs/04 M7): fills the pages from the core, the rice being edited and
// settings.toml, and does what they ask. The window thread never waits on the core: calls go to a
// thread of their own and their answers come back to the window thread.
class SettingsApp
{
public:
    explicit SettingsApp(std::filesystem::path dataDirectory);
    ~SettingsApp();
    SettingsApp(const SettingsApp&) = delete;
    SettingsApp& operator=(const SettingsApp&) = delete;
    SettingsApp(SettingsApp&&) = delete;
    SettingsApp& operator=(SettingsApp&&) = delete;

    // Shows the window until it is closed.
    void run();
    // Another rmw-settings was started: this window comes to the front.
    void bringToFront();
    // A page by its name on the command line (--page): "home", "rices", "bar", "widgets", "pet", "settings".
    void openPage(std::string_view name);
    // Mira exits (the tray's Exit, `rmw shutdown`): from any thread, nothing starts the core
    // again; then, on the UI thread, the window closes.
    void closeForExit() noexcept { m_closing = true; }
    void hideForExit();
    // This window is replacing a core of another build (after an update): that core closes the settings
    // window as it stops, and this one stays.
    [[nodiscard]] bool replacingCore() const noexcept { return m_replacingCore.load(); }
    // The whole window is drawn again (it came back from off the screen, from minimized, from
    // another monitor): the renderer redraws only what it knows changed.
    void repaintAll();
    // The window's width in logical pixels: below 1000 the side bar shows icons only.
    void setWidth(double logical);
    // The window became maximized, or is not any more.
    void setMaximized(bool maximized);
    // A message of the window, for its own title bar first (`next`: what would happen without it).
    [[nodiscard]] std::optional<LRESULT> frameMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
                                                      const std::function<LRESULT()>& next)
    {
        return m_frame.handle(window, message, wParam, lParam, next);
    }
    // Windows' settings changed (its light or dark mode, its animations).
    void followWindows();
    // The window closed: the worker stops after what it does now. False when that takes longer than
    // `patience` (a call the core takes minutes over, a large copy): the process then leaves without it.
    [[nodiscard]] bool stop(std::chrono::milliseconds patience);

private:
    // Watches the window's messages for when it must be drawn whole again.
    void watchWindow();
    using Reply = Result<ipc::Json>;
    using Done = std::function<void(Reply)>;
    using Task = std::function<void(client::CoreClient&, const std::stop_token&)>;

    // ---- the core, on the worker thread --------------------------------------------------------
    // `operation`: a change (apply, restore...): waits while the core is busy, shows the busy state.
    void call(std::string method, ipc::Json params, Done done, bool operation = false);
    // Work of our own (no core, no window) on the same thread; `busy` shows the busy state.
    void background(std::function<Reply()> job, Done done, bool busy = true);
    void work(const std::stop_token& stop);
    // Waits `time` on the worker thread: true when the window closed meanwhile.
    bool pause(const std::stop_token& stop, std::chrono::milliseconds time);

    // ---- what the pages show ---------------------------------------------------------------------
    void bind();
    void bindTiling();                         // the tiling page (M13)
    void bindUpdates();                        // new versions of the app
    void showUpdates(const ipc::Json& update); // what the core says of them
    // The person's own models for the companion (OwnBuddy.cpp).
    struct OwnBuddy
    {
        std::string name; // of its file
        std::optional<model::Model> model;
    };
    void bindOwnBuddy();
    void readOwnBuddies();
    void showOwnBuddies();
    void takeModel(const std::filesystem::path& file);
    std::vector<OwnBuddy> m_ownBuddies;
    // The study page (StudyPage.cpp).
    void bindStudy();
    void followStudy(bool shown);
    void askStudy();
    void doStudy(ipc::Json what);
    void showStudy(ipc::Json study);
    void tickStudy();
    ipc::Json m_study = ipc::Json::object();
    bool m_studyPending = false;
    slint::Timer m_studyAsk;
    slint::Timer m_studyTick;
    // A change on the tiling page: saved when it would read back (else the page says why).
    bool saveTiling(domain::Settings next);
    // The places the person drew, on the page.
    void showOwnPlaces(const domain::SplitNode& own);
    domain::SplitNode m_ownShown = domain::defaultOwnSplits();
    std::optional<domain::SplitNode> m_ownTaken; // as they were when a line was taken
    void refreshStatus();
    void refreshRices(); // reads every rice.toml: on the worker thread
    void showRices(const std::vector<std::filesystem::path>& remembered);
    void showGlass(); // what the window is made of: the look on show, or the one being edited
    void showSeen();  // the rice Home is about: the one clicked, else the applied one
    void showLook();  // the colors of the window, away from the rices' own pages
    // The edited rice's colors and its selected bar, as they are now (unsaved changes too).
    void showEditedLook();
    void refreshPlugins();
    // ---- the plugins page (PluginsPage.cpp)
    void bindPlugins();
    void openPlugins();  // the page came: its look is the one being edited, or the one on the screen
    void showPlugins();  // the gallery and the chosen one, from what was last read
    void showPlugin(const PluginRow& row);
    void readSamples();  // the plugins that come with the app
    void addPlugin(const std::string& id);
    void putPlugin(const std::string& id, std::size_t bar, bool on);
    void dropPlugin(const std::string& id); // uninstalled: off the look, too
    void configPlugin(const std::string& key, domain::Value value);
    void withLook(std::function<void()> then); // with a look to change: the one on the screen when none is open
    [[nodiscard]] PluginRow rowOf(const ipc::Json& entry);
    [[nodiscard]] std::optional<domain::PluginManifest> selectedManifest() const;
    [[nodiscard]] std::string pluginColor(std::string_view key) const; // for the color window
    [[nodiscard]] std::vector<Permission> permissionRows(const domain::PluginPermissions& asked) const;
    void refreshMonitors();
    void refreshSettings();
    void refreshDiagnostics();
    // The hotkeys of settings.toml, with what the core said of each in its last status (`force`:
    // even when that did not change).
    void showHotkeys(bool force = false);
    void notice(NoticeKind kind, const std::string& detail = {}, bool canUndo = false);
    void failed(const Error& error);
    // A history label the core recorded in English, as the user reads it (Words.history).
    [[nodiscard]] std::string historyLabel(std::string_view label) const;
    // The pointers we draw, in the rice's colors, and the ready sets of colors.
    void showPointers(const domain::Rice& rice);
    // A .wav is heard until it ends or another one is. `what`: whose button asked, for Api.sound-playing.
    void playSound(std::vector<std::byte> wave, const std::string& what);
    void stopSound();
    // The files Windows itself has for its events; empty where it has none.
    [[nodiscard]] const std::array<std::filesystem::path, domain::kSoundEventCount>& windowsSounds();
    // What of the edited rice is on the screen, which may not be what its file says now.
    void askApplied(const std::filesystem::path& folder);
    // Saved, and on the screen at once when the edited rice is the one that is on.
    void showIconPacks(const domain::Rice& rice);
    std::optional<std::pair<domain::IconColors, float>> m_iconsShown; // what the packs were drawn from
    void pointersEdited();
    // The switches of the parts of a look, as the core and the applied rice say.
    void showParts();
    void switchPart(const std::string& id, bool on);
    // Something the window does not do, and why, in the user's language (`why`: a Words.problem key).
    void refused(std::string_view why);
    void applyLanguage();

    // ---- the rice being edited -------------------------------------------------------------------
    // On an editor page with nothing being edited: the applied rice, or the current look saved as
    // "My look".
    void ensureEditing(Page page);
    // `page`: where the window goes (none: it stays where the user is).
    void startEditing(const std::filesystem::path& folder, std::optional<Page> page);
    void showEdited();
    void showWallpapers();
    void showBars();
    [[nodiscard]] slint::Image petPicture(std::string_view kind, std::string_view coat, float length);
    void showScreenParts(); // the widgets of the desktop, the pet, the island
    // Whether the applied rice has changes Windows does not show yet.
    void showDirty();
    // The edited rice's file changed and it was not this window: read again.
    void readOutside();
    [[nodiscard]] static std::filesystem::file_time_type writtenAt(const std::filesystem::path& folder);
    void pickColor(const std::string& what);              // Windows' color window, for Api.pick-color
    void customize(int tab);                              // the panel over the screen itself (rmw-bar's)
    void removeRice(const std::filesystem::path& folder); // to the Recycle Bin
    // Writes rice.toml; `show` refreshes the pages from the model afterwards. A change that would
    // make the rice unreadable is not written: the model goes back to the file, the user hears why.
    void saveEdited(bool show = true);
    void showLockWidgets(const domain::Rice& rice);
    // The changes saved a moment after the last one (sliders, the bar's fields) are saved now:
    // before applying, sharing, editing another rice, closing.
    void flushEdits();
    void applyFolder(const std::filesystem::path& folder);
    // The gallery's "Try": applied, and back by itself after Api.try-seconds unless kept.
    void tryRice(const std::filesystem::path& folder);
    // keep: the rice stays. Otherwise it goes back to right before its apply; then the window
    // hides when `hide` (it was closed while trying).
    void endTry(bool keep, bool hide = false);
    void quit();
    [[nodiscard]] domain::Rice* edited() noexcept { return m_edit ? &m_edit->loaded.rice : nullptr; }
    // Copies a picked file or folder into the edited rice on the worker thread (a video may be 4 GB, a
    // slideshow 500 images, each hashed); then `use` gets its package path, if that rice is still the
    // one edited.
    void importInto(std::filesystem::path source, settings::AssetKind kind,
                    std::function<void(const std::string&)> use);
    [[nodiscard]] bool stillEditing(const std::filesystem::path& folder) const;

    // ---- helpers ---------------------------------------------------------------------------------
    void* window() const;
    void fitToMonitor();
    [[nodiscard]] std::vector<std::string> knownActions() const;
    void saveSettings();
    void showApps(std::string_view filter);
    [[nodiscard]] std::string appName(std::string_view id) const;
    void matchChoices();
    void widgetChoices();
    [[nodiscard]] std::string pluginName(std::string_view id) const;
    // The selected plugin's entry in m_plugins (by its id: the list's order changes), or null.
    [[nodiscard]] const ipc::Json* selectedPlugin() const;
    void rememberFolder(const std::filesystem::path& folder);
    void forgetFolder(const std::filesystem::path& folder);
    void writeRemembered(const std::vector<std::filesystem::path>& folders);
    void engineScan(); // looks for Wallpaper Engine's wallpapers, then lists them
    [[nodiscard]] std::vector<std::filesystem::path> rememberedFolders() const;

    // Extras.cpp: the sound of the look's videos, and the graphics card.
    void bindExtras();
    void showVideoSound(const domain::Rice& rice);
    void keepVideoSound(domain::WallpaperPolicy& policy) const; // from the page
    void stopHearing();
    void refreshGraphics();          // asks Windows for the cards
    void showGraphics(bool names);   // `names`: the list too, not only what is chosen and in use
    Extras m_extras;
    slint::Timer m_hearingOver;

    void showBuddy(); // the companion of the mouse, and its coats
    void changeBuddy(const std::function<void(domain::BuddySettings&)>& how);
    [[nodiscard]] slint::Image buddyPicture(std::string_view kind, std::string_view coat, float length);

    struct Edit
    {
        std::filesystem::path folder;
        settings::LoadedRice loaded;
        std::filesystem::file_time_type written; // its rice.toml, as last read or saved here
        domain::Rice base;                       // what that said
    };

    std::filesystem::path m_dataDirectory;
    slint::ComponentHandle<AppWindow> m_ui;
    Thumbnails m_thumbnails;
    Painted m_painted;
    std::string m_glassOf; // what the window's glass shows now
    ProcessWatch m_processes;
    Frame m_frame;
    bool m_darkNow = true;               // Windows' mode, for the rices that follow it
    std::filesystem::path m_seen;        // the rice Home shows (empty: the applied one)
    std::filesystem::path m_seenPicture; // the file its large picture came from
    std::filesystem::path m_editPicture; // the same, of the edited rice
    std::optional<Edit> m_edit;
    bool m_preparingEdit = false;
    std::optional<domain::Settings> m_settings;
    // settings.toml as it was when m_settings was read: a save tells from it what changed outside since.
    std::optional<settings::ReadSettings> m_settingsRead;
    ipc::Json m_status;
    ipc::Json m_plugins = ipc::Json::array();
    struct Sample // a plugin that comes with the app
    {
        std::filesystem::path folder;
        domain::PluginManifest manifest;
    };
    std::vector<Sample> m_samples;
    bool m_samplesRead = false;
    std::shared_ptr<slint::VectorModel<PluginRow>> m_pluginRows = std::make_shared<slint::VectorModel<PluginRow>>();
    std::vector<std::string> m_pluginTexts; // what each row says: only the ones that change are changed
    std::shared_ptr<slint::VectorModel<PluginPlace>> m_pluginPlaces =
        std::make_shared<slint::VectorModel<PluginPlace>>();
    std::shared_ptr<slint::VectorModel<ConfigField>> m_pluginFields =
        std::make_shared<slint::VectorModel<ConfigField>>();
    std::map<std::string, slint::Image, std::less<>> m_pluginPictures; // by file
    std::vector<barapp::WeatherPlace> m_cities; // the ones Api.cities names
    int m_cityAsked = 0;                        // the last search: an older one's answer is not shown
    std::function<void()> m_afterEdit;
    bool m_portuguese = false;
    ipc::Json m_monitors = ipc::Json::array();
    std::vector<std::string> m_actionNames;
    std::vector<std::string> m_matchChoices;
    // Wallpaper Engine (M12): what was found, the folders the user pointed at, the rule it is for.
    std::vector<settings::EngineWallpaper> m_engine;
    std::vector<std::filesystem::path> m_engineFolders;
    int m_engineRule = -1;
    bool m_engineScanning = false;
    ipc::Json m_apps = ipc::Json::array();                // apps.list, once asked
    std::optional<std::pair<int, int>> m_appFor;          // the hotkey (0) or rule (1) picking an app
    std::string m_selectedPlugin;                         // the plugin whose settings show (its id)
    std::map<std::string, std::string> m_hotkeyProblems;  // what the hotkey rows show, by keys
    std::vector<settings::RiceEntry> m_riceEntries;       // the library as last read
    std::shared_ptr<slint::VectorModel<PartRow>> m_parts; // the switch of each part of a look
    std::map<std::string, slint::Image, std::less<>> m_petPictures;
    int m_petGroup = 0;     // the pets that are offered: 0 detailed cats, 1 simple ones, 2 the animals of the mouse
    std::string m_petSeen;  // the one there was when that was last chosen from it
    int m_operations = 0;       // running changes (the busy state)
    int m_appliedLanguage = -1; // what applyLanguage() last chose
    // One status, one library scan and one diagnostics read at a time: a slow core (or disk) would
    // get one every 3 s, and they would pile up behind it. "Again": one more once it answers.
    bool m_statusPending = false;
    bool m_statusAgain = false;
    bool m_ricesPending = false;
    bool m_ricesAgain = false;
    bool m_diagnosticsPending = false;
    slint::Timer m_refresh;
    slint::Timer m_windowSetup; // until the native window exists
    slint::Timer m_noticeAway;
    slint::Timer m_outside; // whether the edited rice's file changed
    std::string m_applied;  // the edited rice as it was applied (appliedPart)
    domain::Rice m_appliedRice;
    slint::Timer m_pointersLive; // the pointers go on a moment after the last change
    struct PointersShown
    {
        domain::CursorColors colors; // what the previews were drawn from
        domain::CursorColors own;    // the rice's, without the ones chosen for the pointers
        domain::CursorStyle style = domain::CursorStyle::Soft;
        float scale = 1.0F;

        friend bool operator==(const PointersShown&, const PointersShown&) = default;
    };
    std::optional<PointersShown> m_pointersShown;
    std::vector<std::byte> m_sound; // the .wav that plays: Windows reads it from here until it ends
    slint::Timer m_soundOver;
    std::optional<std::array<std::filesystem::path, domain::kSoundEventCount>> m_windowsSounds; // once asked
    slint::Timer m_barSave;        // the bar's settings are saved a moment after the last change
    slint::Timer m_try;            // a rice being tried: once a second
    std::int64_t m_tryHistory = 0; // the history entry its apply made (0: nothing is being tried)
    int m_tryLeft = 0;
    bool m_tryBusy = false;       // it is being applied, or going back
    bool m_closeAfterTry = false; // the window was closed meanwhile

    std::atomic<bool> m_closing{false}; // Mira exits: the core is not started again
    std::atomic<bool> m_replacingCore{false};

    // The worker thread and what it is asked.
    std::mutex m_mutex;
    std::condition_variable_any m_wake;
    std::condition_variable m_stopped;
    bool m_workerDone = false;
    std::deque<Task> m_tasks;
    bool m_repaintQueued = false;
    std::jthread m_worker; // last: stops first
};

} // namespace rmw::settingsapp

#pragma once

#include "AppBarSpace.hpp"
#include "BarWindow.hpp"
#include "BuddyWindow.hpp"
#include "Customizer.hpp"
#include "Desk.hpp"
#include "Island.hpp"
#include "LockWidgets.hpp"
#include "Notice.hpp"
#include "PetWindow.hpp"
#include "PluginBridge.hpp"
#include "PluginWidgets.hpp"
#include "ScreenWatch.hpp"
#include "SlintPlatform.hpp"
#include "StartMenu.hpp"
#include "Widgets.hpp"
#include "WinKeyHook.hpp"

#include "rmw/bar/Plan.hpp"
#include "rmw/platform/NativeTaskbar.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace rmw::barapp
{

// The bars of the plan, one window per matching monitor. When the plan changes (the core rewrote it) or
// monitors come and go, the bars that are not what they should be are made again; all of them when Explorer
// restarts (app bars and the hidden taskbar belong to it). With nothing to show it ends the loop: the core
// shows the native taskbar again when we exit.
class BarApp
{
public:
    // `bridgePipe`: where the plugin host reaches us (empty: no plugin widgets get data).
    BarApp(Win32Platform& loop, std::filesystem::path planFile, std::wstring bridgePipe = {});
    ~BarApp();
    BarApp(const BarApp&) = delete;
    BarApp& operator=(const BarApp&) = delete;
    BarApp(BarApp&&) = delete;
    BarApp& operator=(BarApp&&) = delete;

    // Shows the plan's bars and starts watching; false when there is no plan (or no bar in it).
    // A plan whose monitors are all absent keeps running: they may come back.
    [[nodiscard]] bool start();
    // The platform asks for the window of the bar being created.
    [[nodiscard]] std::unique_ptr<slint::platform::WindowAdapter> createAdapter();

private:
    struct Access;
    struct Shown
    {
        Instance instance;
        std::vector<std::unique_ptr<Provider>> providers;
        BarWindow* window = nullptr; // Slint owns it
        domain::BarConfig config;
        std::array<std::vector<std::string>, 3> slots; // its widgets' names in its source, zone by zone
        std::size_t index = 0;                         // in the plan's list
        std::size_t number = 0; // its own: no other bar has it, or had it
        std::string made;       // what it was made from: another text, another bar
    };
    struct Pending
    {
        domain::BarConfig config;
        void* monitor = nullptr;
        std::unique_ptr<AppBarSpace> space; // of the bar it replaces
    };
    // What a bar is made of.
    struct Drawing
    {
        bar::GeneratedBar generated;
        std::optional<slint::interpreter::ComponentDefinition> definition; // none: every widget is ours
    };
    // A monitor, for the plan's rules and for its bars.
    struct Screen
    {
        domain::MonitorFacts facts;
        void* handle = nullptr; // HMONITOR
        unsigned dpi = 96;
    };
    // A plugin widget on screen: what the host addresses as `key` ("<bar>/<slot>").
    struct PluginSlot
    {
        std::string key;
        const PluginWidget* widget = nullptr;
        std::string prefix;
        std::weak_ptr<BuiltUi> instance;
        domain::Value config;
        std::size_t bar = 0; // the number of the bar it is on (its key may be older than that bar)
        std::map<std::string, PluginRows, std::less<>> rows;
    };

    // When the plan was last written, and its size: what tells it apart from the other files there.
    struct PlanVersion
    {
        std::uint64_t written = 0;
        std::uint64_t size = 0;
        bool operator==(const PlanVersion&) const = default;
    };
    [[nodiscard]] std::optional<PlanVersion> planVersion() const;
    // `everything`: also the bars that are as they should be (Explorer restarted, a plugin was rewritten).
    [[nodiscard]] bool rebuild(bool everything);
    // Puts that plan on the screen: what is there as it should be stays.
    void present(bar::Plan plan, bool everything);
    [[nodiscard]] static std::vector<Screen> screens();
    [[nodiscard]] std::unique_ptr<Shown> makeBar(const domain::BarConfig& config, const Drawing& drawing,
                                                 void* monitor, std::unique_ptr<AppBarSpace> space,
                                                 bool replaces);
    // Windows' light or dark mode, or its accent, changed: the bars that are there take their colors again.
    void recolor();
    void wearColors(const Shown& shown, bool light) const;
    void dressPanels(); // Start, the menus and the tips, as the first bar
    void stepAside(const ScreenWatch::State& state);
    void barMenu(const Shown& shown);                               // a right click on no widget
    void showDesk(const std::vector<Screen>& monitors, bool again); // the widgets of the desktop
    void makeDesk();
    void showLock(const std::vector<Screen>& monitors); // the widgets of the lock screen's picture
    // Changes a bar of the plan in the rice's file: `how` gets it as the file writes it, and the rice's
    // colors.
    void editBar(std::size_t index,
                 std::function<void(domain::BarConfig&, const std::vector<domain::PaletteEntry>&)> how);
    [[nodiscard]] bool comesFromRice(const std::string& source) const; // the applied one (PlanSources)
    // "Personalizar": that bar, or the first one.
    void customize(Customizer::Tab tab, const Shown* bar = nullptr);
    [[nodiscard]] std::optional<Customizer::Target> customized() const;
    [[nodiscard]] PanelLook anyLook() const; // of what opens from no bar
    // What a right click in Start pinned: written in the rice.
    void pinApps(const std::vector<std::string>& pinned);
    // A part of the screen for every rice: "bar", "widgets", "pet", "island" (the core keeps it).
    void switchPart(std::string_view part, bool on);
    void wearPins(const Shown& shown) const; // its docks have the apps its config says
    void showPet();
    void showBuddy();
    void showNotice();
    void petMenu();
    void changePet(std::optional<domain::PetConfig> pet);
    void showIsland();
    // Where it goes now; nothing: its monitor is not there.
    [[nodiscard]] std::optional<Island::Place> islandPlace() const;
    // A bar came, went or changed: Explorer works out the free part of the screen a moment later, and what
    // stands on it goes along (the island hung where the bar of the look before had been).
    void roomChanged();
    void settleRoom();
    void changeIsland(std::optional<domain::IslandConfig> island);
    [[nodiscard]] PetGround petGround() const;
    // <data>\bar\space.json: what the bars hold of the screen now, for the core to give back if this
    // process ends badly (rmw/bar/Space.hpp); gone when they give it back themselves.
    void writeSpace();
    void forgetSpace() noexcept;
    // The plan's program icons that are valid .ico files go to the icon drawing; true when they changed.
    bool useAppIcons(const std::vector<bar::PlanAppIcon>& icons);
    void clear();
    void drop(std::unique_ptr<Shown> shown);
    void scheduleRebuild(bool everything = false);
    void scheduleReload(); // a plugin being written changed: rebuild soon
    void watchDevPlugins(const std::vector<bar::PlanPlugin>& plugins);
    [[nodiscard]] bool leaveOutBrokenWidgets(const domain::BarConfig& config);
    void onPluginMessage(bar::bridge::Message message);
    void sendInstances();
    void onPluginPanel(const bar::bridge::Panel& panel);
    void applyProperties(PluginSlot& slot, const domain::Value::Table& properties, bool again = false);
    // The pictures the plugins show of windows ("window:") or of the tray ("tray:") may be others now.
    void showPicturesAgain(std::string_view scheme);
    // <data>\bar\plugins.json: the widgets that could not be shown, and why, for the window to say.
    void writePluginProblems() const;
    void windowAction(const bar::bridge::Action& action);
    void trayAction(const bar::bridge::Action& action);
    void watchTray(bool wanted);
    void provideTray();
    // Ricing Manager's Start (M11): next to the bar the click came from, or the main one (Win key).
    void openStart(bool fromKey);

    Win32Platform* m_loop;
    std::filesystem::path m_planFile;
    bar::Plan m_plan; // the one that shows
    std::vector<std::unique_ptr<Shown>> m_bars;
    std::size_t m_nextBar = 0; // the number of the next one
    std::unique_ptr<Desk> m_desk;
    std::unique_ptr<LockWidgets> m_lock;
    std::unique_ptr<PetWindow> m_pet;
    std::unique_ptr<BuddyWindow> m_buddy;
    std::unique_ptr<Notice> m_notice;
    bool m_settled = false; // a plan was shown before: what comes now was asked for just now
    domain::PetConfig m_petShown;
    std::unique_ptr<Island> m_island;
    Island::Place m_islandAt;
    slint::Timer m_roomSoon; // the free part of the screen, looked at again
    slint::Timer m_roomLater;
    std::unique_ptr<Customizer> m_customizer;
    std::size_t m_customIndex = 0; // the bar it works on: in the plan, and on which monitor
    void* m_customMonitor = nullptr;
    std::optional<Pending> m_pending;
    BarWindow* m_created = nullptr; // the window Slint just took (it owns it)
    platform::NativeTaskbarHider m_native;
    void* m_events = nullptr;                 // HWND: display changes, Explorer restarts, the rebuild timer
    void* m_planWatch = nullptr;              // change notification on the plan's folder
    std::optional<PlanVersion> m_planVersion; // the one the bars show
    std::string m_spaceText;                  // what space.json holds (empty: no file of ours)
    unsigned m_taskbarCreated = 0;
    unsigned m_customizeMessage = 0;    // the settings window asks for "Personalizar"
    unsigned m_shellHook = 0;           // the message the shell tells of flashing windows with
    bool m_everything = false;          // of the rebuild that is coming
    bool m_dragNear = false;            // a window is dragged at the top of the screen
    std::size_t m_traySubscription = 0; // plugins watch "tray"

    // Every bar with a plugin's widget Slint compiled here, by its source.
    std::map<std::string, slint::interpreter::ComponentDefinition, std::less<>> m_definitions;
    PluginWidgets m_plugins;
    std::vector<bar::PlanPlugin> m_loadedPlugins; // the ones m_plugins has
    std::vector<PluginSlot> m_pluginSlots;
    // What the host last set on each widget (and for which plugin): shown again after a rebuild.
    struct CachedValues
    {
        std::string plugin;
        domain::Value::Table values;
    };
    std::map<std::string, CachedValues, std::less<>> m_pluginValues;
    std::vector<std::pair<std::filesystem::path, void*>> m_devWatches; // folder, change notification
    std::size_t m_windowSubscription = 0;
    std::size_t m_glassSubscription = 0; // Backdrop's, for the bars with frosted glass
    std::unique_ptr<StartMenu> m_start;
    bar::StartPlan m_startPlan;
    std::map<std::wstring, std::wstring> m_appIconFiles; // the rice's program icons, checked
    std::unique_ptr<WinKeyHook> m_winKey;
    std::unique_ptr<ScreenWatch> m_watch;
    std::shared_ptr<int> m_alive = std::make_shared<int>(0); // what was put off asks for it
    std::unique_ptr<PluginBridge> m_bridge;                  // last: its callbacks reach everything above
};

} // namespace rmw::barapp

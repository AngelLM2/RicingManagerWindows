#pragma once

#include "PanelLook.hpp"

#include "rmw/bar/Geometry.hpp"
#include "rmw/bar/Plan.hpp"
#include "rmw/platform/Apps.hpp"
#include "rmw/providers/Windows.hpp"

#include <slint-interpreter.h>

#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmw::barapp
{

// Where the menu opens from: the bar whose Start button was clicked (or the main one, for the Win key).
struct StartAnchor
{
    bar::Rect bar;  // the bar window, physical pixels
    bar::Rect work; // its monitor's work area
    double scale = 1.0;
    domain::BarPosition edge = domain::BarPosition::Bottom;
    bool centered = false; // the Start button is in the bar's middle (Windows 11's place)
};

// Where a menu of `width` x `height` physical pixels goes: next to the bar, on the Start button's
// side (or in the middle), inside the work area.
[[nodiscard]] bar::Rect startMenuRect(const StartAnchor& anchor, std::int32_t width,
                                      std::int32_t height) noexcept;

// Names as the search compares them: without case or accents.
[[nodiscard]] std::vector<std::wstring> foldedNames(std::span<const platform::InstalledApp> apps);
// The apps that match what is typed, best first: the name starts with it, then a word of it does,
// then it is somewhere in it (letters compared without case or accents); at most `limit`.
[[nodiscard]] std::vector<std::size_t> searchNames(std::span<const std::wstring> folded,
                                                   std::string_view query, std::size_t limit);

// Ricing Manager's Start menu (M11): all apps and a search, the rice's pinned apps, the user's
// folders, Settings and the power buttons, in the rice's colors. Lives in rmw-bar, opened by its
// Start button and, when the user wants, by the Win key.
class StartMenu
{
public:
    // `pin`: a right click on an app pinned it, or took it off; what is pinned now.
    static std::unique_ptr<StartMenu> create(const bar::StartPlan& plan,
                                             std::function<void(const std::vector<std::string>&)> pin);
    ~StartMenu();
    StartMenu(const StartMenu&) = delete;
    StartMenu& operator=(const StartMenu&) = delete;
    StartMenu(StartMenu&&) = delete;
    StartMenu& operator=(StartMenu&&) = delete;

    // The rice's look: its tint, text, accent and corners.
    void setLook(const PanelLook& look);
    // Opens it next to `anchor`, from its bar (HWND), or closes it when open. `click`: a click asks for it,
    // on the button that, pressed with the menu open, already closed it.
    void toggle(const StartAnchor& anchor, void* bar, bool click);
    [[nodiscard]] bool shown() const noexcept;

    using Instance = slint::ComponentHandle<slint::interpreter::ComponentInstance>;

private:
    using Value = slint::interpreter::Value;
    using Batch = std::vector<std::pair<std::size_t, providers::IconPixels>>;
    // Where the loader hands its work back: the menu, or null once it is gone.
    using Self = std::shared_ptr<std::atomic<StartMenu*>>;

    class AppRows;
    // What the loader's thread is asked for: the icons of the rows in sight, the last asked first.
    struct Loader
    {
        std::mutex mutex;
        std::condition_variable wake;
        std::vector<std::pair<std::size_t, std::wstring>> asked; // an app's index, and its id
        bool over = false;
    };

    StartMenu() = default;
    // The app list, and then the icons rows ask for, on a thread of its own (the Shell takes up to 50 ms per
    // icon and hundreds of milliseconds for the list: on the bar's thread a rebuild or a typed letter could
    // take it past its heartbeat). What it finds comes back to onApps() and onIcons(). `names`: folded, what
    // the search compares.
    void load();
    static void loading(const Self& self, const std::shared_ptr<Loader>& loader, int iconSide);
    void onApps(std::vector<platform::InstalledApp> apps, std::vector<std::wstring> names);
    void onIcons(Batch icons);
    // An app as a row shows it; its icon is asked for the first time.
    [[nodiscard]] slint::interpreter::Value row(std::size_t app);
    void showPinned();
    void search(std::string_view query);
    void launch(std::string_view id);
    void more(std::string_view id);
    void power(std::string_view action);
    void place(std::string_view name);
    void hide();

    std::optional<Instance> m_instance;
    MenuWindow* m_window = nullptr; // Slint owns it
    double m_radius = 14.0;
    int m_iconSide = 0; // physical pixels its icons were made for
    bar::StartPlan m_plan;
    Self m_self = std::make_shared<std::atomic<StartMenu*>>(nullptr);
    std::vector<platform::InstalledApp> m_apps;
    std::vector<std::wstring> m_names; // of m_apps, folded
    std::vector<slint::Image> m_icons; // by app index; empty until a row asked for it
    std::vector<bool> m_asked;
    std::shared_ptr<Loader> m_loader;
    std::shared_ptr<AppRows> m_all;
    std::shared_ptr<AppRows> m_pinned;
    std::shared_ptr<AppRows> m_found;
    std::function<void(const std::vector<std::string>&)> m_pin;
    PanelLook m_look;
    bool m_asking = false; // the menu of an app is opening
    bool m_quiet = false;  // Slint only looks at what the rows are of: no icon is wanted yet
    slint::Timer m_rest;   // closed for a while: its drawing goes
    void show(const char* property, std::shared_ptr<AppRows> rows);
    void rest();
};

} // namespace rmw::barapp

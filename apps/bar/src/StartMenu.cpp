#include "StartMenu.hpp"

#include "Folders.hpp"
#include "PopupMenu.hpp"
#include "Trim.hpp"
#include "Widgets.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/providers/Windows.hpp"

#include <windows.h>

#include <knownfolders.h>
#include <powrprof.h>
#define SECURITY_WIN32
#include <shellapi.h>
#include <shlobj.h>

#include <security.h>
#include <shellscalingapi.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cwctype>
#include <format>
#include <iterator>
#include <numeric>
#include <thread>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Value;

constexpr int kMenuWidth = 640; // logical pixels
constexpr int kMenuHeight = 700;
constexpr int kMenuGap = 8;        // from the bar
constexpr double kIconSize = 32.0; // logical pixels
constexpr std::size_t kResults = 24;
constexpr std::size_t kIconsAtOnce = 16;                    // about what is in sight: the last asked go first
constexpr auto kBatchEvery = std::chrono::milliseconds(40); // the ones found are handed over this often
constexpr std::size_t kFirstIcons = 12;                     // ready before the menu is first opened
constexpr auto kRestsAfter = std::chrono::seconds(30);

struct Words
{
    std::string_view search, searchLabel, noMatch, allApps, pinned, back, allAppsButton, nothingPinned,
        folder, documents, downloads, pictures, settings, power, lock, sleep, signOut, restart, shutDown;
};

constexpr Words kEnglish{"Type to search apps",
                         "Search apps",
                         "No app is called that.",
                         "All apps",
                         "Pinned",
                         "\u2039 Back",
                         "All apps \u203A",
                         "Right click an app to pin it",
                         "Your folder",
                         "Documents",
                         "Downloads",
                         "Pictures",
                         "Settings",
                         "Power",
                         "Lock",
                         "Sleep",
                         "Sign out",
                         "Restart",
                         "Shut down"};
constexpr Words kPortuguese{"Digite para procurar apps",
                            "Procurar apps",
                            "Nenhum app com esse nome.",
                            "Todos os apps",
                            "Fixados",
                            "\u2039 Voltar",
                            "Todos os apps \u203A",
                            "Bot\u00E3o direito num app para fixar",
                            "Sua pasta",
                            "Documentos",
                            "Downloads",
                            "Imagens",
                            "Configura\u00E7\u00F5es",
                            "Energia",
                            "Bloquear",
                            "Suspender",
                            "Sair",
                            "Reiniciar",
                            "Desligar"};

Value wordsValue(const Words& w)
{
    const auto text = [](std::string_view value) { return Value(slint::SharedString(value)); };
    return Value(slint::interpreter::Struct{{"search", text(w.search)},
                                            {"search-label", text(w.searchLabel)},
                                            {"no-match", text(w.noMatch)},
                                            {"all-apps", text(w.allApps)},
                                            {"pinned", text(w.pinned)},
                                            {"back", text(w.back)},
                                            {"all-apps-button", text(w.allAppsButton)},
                                            {"nothing-pinned", text(w.nothingPinned)},
                                            {"folder", text(w.folder)},
                                            {"documents", text(w.documents)},
                                            {"downloads", text(w.downloads)},
                                            {"pictures", text(w.pictures)},
                                            {"settings", text(w.settings)},
                                            {"power", text(w.power)},
                                            {"lock", text(w.lock)},
                                            {"sleep", text(w.sleep)},
                                            {"sign-out", text(w.signOut)},
                                            {"restart", text(w.restart)},
                                            {"shut-down", text(w.shutDown)}});
}

// Lower case, without accents: what search compares (á = a, Ç = c).
std::wstring folded(std::wstring_view text)
{
    std::wstring out(text);
    if (!out.empty())
    {
        std::array<wchar_t, 512> buffer{};
        const int written = FoldStringW(MAP_COMPOSITE, out.c_str(), static_cast<int>(out.size()),
                                        buffer.data(), static_cast<int>(buffer.size()));
        if (written > 0)
        {
            out.clear();
            for (int i = 0; i < written; ++i)
            {
                const wchar_t c = buffer[static_cast<std::size_t>(i)];
                if (c < 0x0300 || c > 0x036F) // the accents, now apart: dropped
                {
                    out += c;
                }
            }
        }
    }
    std::ranges::transform(out, out.begin(),
                           [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return out;
}

// A user's display name ("Ana Souza"), else their account name.
std::string userName()
{
    std::array<wchar_t, 256> name{};
    auto size = static_cast<ULONG>(name.size());
    if (GetUserNameExW(NameDisplay, name.data(), &size) != FALSE && name[0] != L'\0')
    {
        return utf16To8Lossy(name.data());
    }
    auto length = static_cast<DWORD>(name.size());
    return GetUserNameW(name.data(), &length) != FALSE ? utf16To8Lossy(name.data()) : std::string();
}

void openKnownFolder(const KNOWNFOLDERID& folder)
{
    PWSTR path = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(folder, KF_FLAG_DEFAULT, nullptr, &path)))
    {
        folders::open(path, "start menu");
    }
    CoTaskMemFree(path);
}

// The physical pixels an icon takes on a monitor of that scale, as the menu's window is drawn (MenuWindow).
int iconSideAt(double scale)
{
    return static_cast<int>(std::lround(kIconSize * scale * (scale < 1.75 ? 2.0 : 1.0)));
}

// Shutting down, restarting and signing out need the shutdown privilege, which a user has but
// which is off in a process until asked for.
bool enableShutdownPrivilege()
{
    HANDLE token = nullptr;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token) == FALSE)
    {
        return false;
    }
    TOKEN_PRIVILEGES privileges{};
    privileges.PrivilegeCount = 1;
    privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    const bool ok =
        LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME, &privileges.Privileges[0].Luid) != FALSE &&
        AdjustTokenPrivileges(token, FALSE, &privileges, 0, nullptr, nullptr) != FALSE &&
        GetLastError() == ERROR_SUCCESS;
    CloseHandle(token);
    return ok;
}

Value appValue(const platform::InstalledApp& app, const slint::Image& icon)
{
    return Value(slint::interpreter::Struct{{"id", Value(slint::SharedString(app.id))},
                                            {"name", Value(slint::SharedString(app.name))},
                                            {"icon", Value(icon)}});
}

} // namespace

bar::Rect startMenuRect(const StartAnchor& anchor, std::int32_t width, std::int32_t height) noexcept
{
    const auto gap = static_cast<std::int32_t>(std::lround(kMenuGap * anchor.scale));
    const bar::Rect& work = anchor.work;
    width = std::min(width, work.width() - (2 * gap));
    height = std::min(height, work.height() - (2 * gap));
    bar::Rect menu;
    const auto clampX = [&](std::int32_t left) {
        return std::clamp(left, work.left + gap, work.right - gap - width);
    };
    const auto clampY = [&](std::int32_t top) {
        return std::clamp(top, work.top + gap, work.bottom - gap - height);
    };
    switch (anchor.edge)
    {
    case domain::BarPosition::Bottom:
    case domain::BarPosition::Top: {
        const std::int32_t left =
            anchor.centered ? anchor.bar.left + ((anchor.bar.width() - width) / 2) : anchor.bar.left + gap;
        const std::int32_t top = anchor.edge == domain::BarPosition::Bottom ? anchor.bar.top - gap - height
                                                                            : anchor.bar.bottom + gap;
        menu.left = clampX(left);
        menu.top = clampY(top);
        break;
    }
    case domain::BarPosition::Left:
    case domain::BarPosition::Right: {
        const std::int32_t left =
            anchor.edge == domain::BarPosition::Left ? anchor.bar.right + gap : anchor.bar.left - gap - width;
        const std::int32_t top =
            anchor.centered ? anchor.bar.top + ((anchor.bar.height() - height) / 2) : anchor.bar.top + gap;
        menu.left = clampX(left);
        menu.top = clampY(top);
        break;
    }
    }
    menu.right = menu.left + width;
    menu.bottom = menu.top + height;
    return menu;
}

std::vector<std::wstring> foldedNames(std::span<const platform::InstalledApp> apps)
{
    std::vector<std::wstring> names;
    names.reserve(apps.size());
    for (const auto& app : apps)
    {
        names.push_back(folded(utf8To16Lossy(app.name)));
    }
    return names;
}

std::vector<std::size_t> searchNames(std::span<const std::wstring> names, std::string_view query,
                                     std::size_t limit)
{
    const std::wstring wanted = folded(utf8To16Lossy(query));
    std::vector<std::pair<int, std::size_t>> ranked; // rank (lower is better), index
    if (wanted.empty())
    {
        return {};
    }
    for (std::size_t i = 0; i < names.size(); ++i)
    {
        const std::wstring& name = names[i];
        const auto at = name.find(wanted);
        if (at == std::wstring::npos)
        {
            continue;
        }
        const bool wordStart = at == 0 || std::iswalnum(name[at - 1]) == 0;
        ranked.emplace_back(at == 0 ? 0 : wordStart ? 1 : 2, i);
    }
    std::ranges::stable_sort(ranked, {}, &std::pair<int, std::size_t>::first);
    std::vector<std::size_t> out;
    for (const auto& [rank, index] : ranked)
    {
        if (out.size() >= limit)
        {
            break;
        }
        out.push_back(index);
    }
    return out;
}

// Some of the apps, for a list that makes only the rows in sight: a row that is never seen costs nothing.
class StartMenu::AppRows final : public slint::Model<slint::interpreter::Value>
{
public:
    AppRows(StartMenu& menu, std::vector<std::size_t> which)
        : m_menu(&menu)
        , m_which(std::move(which))
    {
    }
    [[nodiscard]] std::size_t row_count() const override { return m_which.size(); }
    [[nodiscard]] std::optional<slint::interpreter::Value> row_data(std::size_t row) const override
    {
        return row < m_which.size() ? std::optional(m_menu->row(m_which[row])) : std::nullopt;
    }
    void changed(std::size_t app)
    {
        for (std::size_t row = 0; row < m_which.size(); ++row)
        {
            if (m_which[row] == app)
            {
                notify_row_changed(row);
            }
        }
    }

private:
    StartMenu* m_menu;                // it owns the instance that shows them
    std::vector<std::size_t> m_which; // indexes of its apps
};

std::unique_ptr<StartMenu> StartMenu::create(const bar::StartPlan& plan,
                                             std::function<void(const std::vector<std::string>&)> pin)
{
    Menu made = makeMenu("start");
    if (made.window == nullptr)
    {
        return nullptr;
    }
    std::unique_ptr<StartMenu> menu(new StartMenu());
    menu->m_plan = plan;
    menu->m_pin = std::move(pin);
    menu->m_instance = std::move(made.instance);
    menu->m_window = made.window;
    const Ui& instance = menu->m_instance;
    StartMenu* self = menu.get();
    menu->m_window->setOnHidden([self] {
        if (const Ui& i = self->m_instance)
        {
            i->set_property("query", Value(slint::SharedString()));
            i->set_property("all-apps", Value(false));
            i->set_property("power-open", Value(false));
        }
        self->rest();
    });
    menu->m_window->setStaysWhile([self] { return self->m_asking || PopupMenu::instance().openFor(self); });
    instance->set_callback("search", [self](std::span<const Value> args) {
        if (!args.empty())
        {
            if (auto text = args[0].to_string())
            {
                self->search(std::string_view(*text));
            }
        }
        return Value();
    });
    instance->set_callback("launch", [self](std::span<const Value> args) {
        if (!args.empty())
        {
            if (auto id = args[0].to_string())
            {
                self->launch(std::string_view(*id));
            }
        }
        return Value();
    });
    instance->set_callback("more", [self](std::span<const Value> args) {
        if (!args.empty())
        {
            if (auto id = args[0].to_string())
            {
                self->more(std::string_view(*id));
            }
        }
        return Value();
    });
    instance->set_callback("power", [self](std::span<const Value> args) {
        if (!args.empty())
        {
            if (auto action = args[0].to_string())
            {
                self->power(std::string_view(*action));
            }
        }
        return Value();
    });
    instance->set_callback("place", [self](std::span<const Value> args) {
        if (!args.empty())
        {
            if (auto name = args[0].to_string())
            {
                self->place(std::string_view(*name));
            }
        }
        return Value();
    });
    instance->set_callback("dismiss", [self](std::span<const Value>) {
        self->hide();
        return Value();
    });
    instance->set_property("user", Value(slint::SharedString(userName())));
    instance->set_property("words", wordsValue(plan.language == "pt-BR" ? kPortuguese : kEnglish));
    instance->show(); // prepared, not shown: MenuWindow shows it on toggle()
    menu->m_self->store(self);
    // Its first frame, unseen, at the main monitor's scale.
    UINT dpiX = 96;
    UINT dpiY = 96;
    GetDpiForMonitor(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), MDT_EFFECTIVE_DPI, &dpiX, &dpiY);
    const double scale = dpiX / 96.0;
    menu->m_iconSide = iconSideAt(scale);
    menu->load();
    MenuPlace place;
    place.rect = {0, 0, static_cast<std::int32_t>(std::lround(kMenuWidth * scale)),
                  static_cast<std::int32_t>(std::lround(kMenuHeight * scale))};
    place.scale = scale;
    menu->m_window->warmUp(place);
    menu->rest();
    return menu;
}

void StartMenu::rest()
{
    m_rest.start(slint::TimerMode::SingleShot, kRestsAfter, [this] {
        m_window->letGo();
        giveBackMemory();
    });
}

StartMenu::~StartMenu()
{
    m_self->store(nullptr); // what the loader still sends back is dropped
    if (PopupMenu::instance().openFor(this))
    {
        PopupMenu::instance().hide(); // the menu of an app that is here no more
    }
    if (m_loader)
    {
        const std::scoped_lock lock(m_loader->mutex);
        m_loader->over = true;
        m_loader->wake.notify_all();
    }
    if (m_instance)
    {
        m_instance->hide();
    }
}

void StartMenu::setLook(const PanelLook& look)
{
    if (m_instance)
    {
        m_look = look;
        m_radius = std::clamp(look.radius, 10.0, 18.0);
        wear(*m_instance, look, m_radius);
    }
}

bool StartMenu::shown() const noexcept
{
    return m_window != nullptr && m_window->shown();
}

void StartMenu::toggle(const StartAnchor& anchor, void* bar, bool click)
{
    if (m_window == nullptr || !m_instance)
    {
        return;
    }
    if (m_window->shown())
    {
        hide();
        return;
    }
    if (click && m_window->closedByThisClick())
    {
        return; // the button went down with the menu open: that closed it
    }
    if (const int side = iconSideAt(anchor.scale); side != m_iconSide)
    {
        m_iconSide = side; // a monitor of another scale: the icons are made again for it
        load();
    }
    const auto width = static_cast<std::int32_t>(std::lround(kMenuWidth * anchor.scale));
    const auto height = static_cast<std::int32_t>(std::lround(kMenuHeight * anchor.scale));
    MenuPlace place;
    place.rect = startMenuRect(anchor, width, height);
    place.scale = anchor.scale;
    place.from = anchor.edge;
    place.radius = m_radius;
    m_rest.stop();
    if (m_window->wasLetGo())
    {
        // Slint draws again what changed: its ground, which is all of it.
        const Ui& instance = m_instance;
        instance->set_property("tint", Value(slint::Brush(m_look.tint.with_alpha(0.5F))));
        instance->set_property("tint", Value(slint::Brush(m_look.tint)));
    }
    m_window->showAt(place, bar);
    m_instance->invoke("ready");
}

void StartMenu::hide()
{
    if (m_window != nullptr)
    {
        m_window->hide();
    }
}

void StartMenu::load()
{
    if (m_loader)
    {
        const std::scoped_lock lock(m_loader->mutex);
        m_loader->over = true; // the one before, of another size
        m_loader->wake.notify_all();
    }
    m_loader = std::make_shared<Loader>();
    try
    {
        std::thread([self = m_self, loader = m_loader, iconSide = m_iconSide] {
            const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
            try
            {
                loading(self, loader, iconSide);
            }
            catch (const std::exception& e)
            {
                log::warn("start menu: loading the apps: {}", e.what());
            }
            if (SUCCEEDED(com))
            {
                CoUninitialize();
            }
        }).detach();
    }
    catch (const std::system_error& e)
    {
        log::warn("start menu: no thread to load the apps: {}", e.what());
    }
}

void StartMenu::loading(const Self& self, const std::shared_ptr<Loader>& loader, int iconSide)
{
    const auto send = [&](auto work) {
        slint::invoke_from_event_loop([self, loader, work = std::move(work)]() mutable {
            if (StartMenu* menu = self->load(); menu != nullptr && menu->m_loader == loader)
            {
                work(*menu);
            }
        });
    };
    auto apps = platform::installedApps();
    if (!apps)
    {
        log::warn("start menu: the app list: {}", apps.error().toString());
        return;
    }
    auto names = foldedNames(*apps); // here: Windows reads its tables of letters the first time
    send([list = std::move(*apps), names = std::move(names)](StartMenu& menu) mutable {
        menu.onApps(std::move(list), std::move(names));
    });
    while (true)
    {
        std::vector<std::pair<std::size_t, std::wstring>> wanted;
        {
            std::unique_lock lock(loader->mutex);
            loader->wake.wait(lock, [&] { return loader->over || !loader->asked.empty(); });
            if (loader->over)
            {
                return;
            }
            // The last ones asked for are the rows in sight now.
            const auto from = loader->asked.end() -
                              static_cast<std::ptrdiff_t>(std::min(loader->asked.size(), kIconsAtOnce));
            wanted.assign(std::make_move_iterator(from), std::make_move_iterator(loader->asked.end()));
            loader->asked.erase(from, loader->asked.end());
        }
        Batch batch;
        auto sent = std::chrono::steady_clock::now();
        const auto handOver = [&] {
            if (!batch.empty())
            {
                send([icons = std::move(batch)](StartMenu& menu) mutable { menu.onIcons(std::move(icons)); });
            }
            batch = {};
            sent = std::chrono::steady_clock::now();
        };
        for (const auto& [index, id] : wanted)
        {
            batch.emplace_back(index, providers::fitPixels(providers::appIconPixels(id, iconSide), iconSide));
            if (std::chrono::steady_clock::now() - sent > kBatchEvery)
            {
                handOver();
            }
        }
        handOver();
    }
}

void StartMenu::onApps(std::vector<platform::InstalledApp> apps, std::vector<std::wstring> names)
{
    m_apps = std::move(apps);
    m_names = std::move(names);
    m_icons.assign(m_apps.size(), slint::Image());
    m_asked.assign(m_apps.size(), false);
    std::vector<std::size_t> every(m_apps.size());
    std::iota(every.begin(), every.end(), std::size_t{0});
    m_all = std::make_shared<AppRows>(*this, std::move(every));
    show("apps", m_all);
    showPinned();
    if (auto query = m_instance->get_property("query"); query && query->to_string())
    {
        search(std::string_view(*query->to_string())); // typed before the list came
    }
    // What it opens on has its icons already.
    const AppRows& first = m_pinned->row_count() > 0 ? *m_pinned : *m_all;
    for (std::size_t i = 0; i < std::min(first.row_count(), kFirstIcons); ++i)
    {
        [[maybe_unused]] const auto asked = first.row_data(i);
    }
    log::info("start menu: {} apps, {} pinned", m_apps.size(), m_pinned->row_count());
}

void StartMenu::showPinned()
{
    std::vector<std::size_t> pinned;
    for (const auto& id : m_plan.pinned)
    {
        const auto found = std::ranges::find(m_apps, id, &platform::InstalledApp::id);
        if (found != m_apps.end())
        {
            pinned.push_back(static_cast<std::size_t>(found - m_apps.begin()));
        }
    }
    m_pinned = std::make_shared<AppRows>(*this, std::move(pinned));
    show("pinned", m_pinned);
}

void StartMenu::show(const char* property, std::shared_ptr<AppRows> rows)
{
    m_instance->set_rows(property, std::move(rows));
}

slint::interpreter::Value StartMenu::row(std::size_t app)
{
    if (app >= m_apps.size())
    {
        return {};
    }
    if (!m_asked[app] && m_loader)
    {
        m_asked[app] = true;
        const std::scoped_lock lock(m_loader->mutex);
        m_loader->asked.emplace_back(app, utf8To16Lossy(m_apps[app].id));
        m_loader->wake.notify_one();
    }
    return appValue(m_apps[app], m_icons[app]);
}

void StartMenu::onIcons(Batch icons)
{
    for (auto& [app, pixels] : icons)
    {
        if (app >= m_apps.size())
        {
            continue;
        }
        m_icons[app] = imageFromPixels(pixels);
        for (const auto& rows : {m_all, m_pinned, m_found})
        {
            if (rows)
            {
                rows->changed(app);
            }
        }
    }
}

void StartMenu::search(std::string_view query)
{
    m_found = std::make_shared<AppRows>(*this, searchNames(m_names, query, kResults));
    show("results", m_found);
}

void StartMenu::more(std::string_view id)
{
    const auto app = std::ranges::find(m_apps, id, &platform::InstalledApp::id);
    if (app == m_apps.end())
    {
        return;
    }
    const bool pinned = std::ranges::find(m_plan.pinned, id) != m_plan.pinned.end();
    const bool pt = portuguese();
    std::vector<PopupRow> rows = {
        {.label = app->name, .heading = true},
        {.id = "open", .label = pt ? "Abrir" : "Open", .icon = "play"},
        {.id = "admin", .label = pt ? "Abrir como administrador" : "Open as administrator", .icon = "shield"},
        {.id = "pin",
         .label = pinned ? (pt ? "Tirar dos fixados" : "Unpin") : (pt ? "Fixar" : "Pin"),
         .icon = "pin",
         .checked = pinned},
    };
    platform::askAdmin(std::string(id), {});
    if (!platform::opensAsAdmin(id, {}))
    {
        std::erase_if(rows, [](const PopupRow& row) { return row.id == "admin"; });
    }
    PanelLook look = m_look;
    const PanelAnchor anchor = anchorAtMouse(look.edge);
    m_asking = true;
    PopupMenu::instance().show(
        look, anchor, nullptr, std::move(rows),
        [this, id = std::string(id), pinned](std::string_view chosen) {
            if (chosen == "open")
            {
                launch(id);
                return;
            }
            if (chosen == "admin")
            {
                hide();
                platform::launchAsAdminInBackground(id, {}, "start menu");
                return;
            }
            if (pinned)
            {
                std::erase(m_plan.pinned, id);
            }
            else
            {
                m_plan.pinned.push_back(id);
            }
            showPinned();
            m_pin(m_plan.pinned);
        },
        this);
    m_asking = false;
}

void StartMenu::launch(std::string_view id)
{
    hide();
    folders::launch(std::string(id), "start menu");
}

void StartMenu::place(std::string_view name)
{
    hide();
    if (name == "home")
    {
        openKnownFolder(FOLDERID_Profile);
    }
    else if (name == "documents")
    {
        openKnownFolder(FOLDERID_Documents);
    }
    else if (name == "downloads")
    {
        openKnownFolder(FOLDERID_Downloads);
    }
    else if (name == "pictures")
    {
        openKnownFolder(FOLDERID_Pictures);
    }
    else if (name == "settings")
    {
        platform::openInBackground(L"ms-settings:", "start menu");
    }
}

void StartMenu::power(std::string_view action)
{
    hide();
    log::info("start menu: {}", action);
    if (action == "lock")
    {
        LockWorkStation();
        return;
    }
    if (action == "sleep")
    {
        // It only comes back when the PC wakes up: not on the thread whose pulse the core counts.
        std::thread([] { SetSuspendState(FALSE, FALSE, FALSE); }).detach();
        return;
    }
    // EWX_LOGOFF is 0: what to do is told apart by name, not by flags.
    const bool signOut = action == "signout";
    const UINT how = action == "restart"    ? EWX_REBOOT
                     : action == "shutdown" ? EWX_SHUTDOWN | EWX_POWEROFF
                                            : EWX_LOGOFF;
    if (!signOut && action != "restart" && action != "shutdown")
    {
        return;
    }
    if (!signOut && !enableShutdownPrivilege())
    {
        log::warn("start menu: no shutdown privilege");
        return;
    }
    // Apps are asked to close, as when Windows' own Start does it.
    ExitWindowsEx(how, SHTDN_REASON_FLAG_PLANNED); // reason: other (0), planned
}

} // namespace rmw::barapp

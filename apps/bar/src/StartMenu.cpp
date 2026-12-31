#include "StartMenu.hpp"

#include "EmbeddedUi.hpp"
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
#include <thread>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Value;

constexpr int kMenuWidth = 640;   // logical pixels
constexpr int kMenuHeight = 700;
constexpr int kMenuGap = 8;       // from the bar
constexpr double kIconSize = 32.0; // logical pixels
constexpr std::size_t kResults = 24;
constexpr std::size_t kIconsPerBatch = 24;                 // handed to the menu together
constexpr auto kBatchEvery = std::chrono::milliseconds(100); // ... or what there is after this long

struct Words
{
    std::string_view search, searchLabel, noMatch, allApps, pinned, back, allAppsButton, nothingPinned, folder,
        documents, downloads, pictures, settings, power, lock, sleep, signOut, restart, shutDown;
};

constexpr Words kEnglish{"Type to search apps", "Search apps", "No app is called that.", "All apps", "Pinned",
                         "\u2039 Back", "All apps \u203A",
                         "Nothing pinned yet: the rice's [start] pinned, or Settings > Taskbar.", "Your folder",
                         "Documents", "Downloads", "Pictures", "Settings", "Power", "Lock", "Sleep", "Sign out",
                         "Restart", "Shut down"};
constexpr Words kPortuguese{"Digite para procurar apps", "Procurar apps", "Nenhum app com esse nome.",
                            "Todos os apps", "Fixados", "\u2039 Voltar", "Todos os apps \u203A",
                            "Nada fixado ainda: o [start] pinned do rice, ou Configura\u00E7\u00F5es > Barra de tarefas.",
                            "Sua pasta", "Documentos", "Downloads", "Imagens", "Configura\u00E7\u00F5es", "Energia",
                            "Bloquear", "Suspender", "Sair", "Reiniciar", "Desligar"};

Value wordsValue(const Words& w)
{
    const auto text = [](std::string_view value) { return Value(slint::SharedString(value)); };
    return Value(slint::interpreter::Struct{
        {"search", text(w.search)},           {"search-label", text(w.searchLabel)},
        {"no-match", text(w.noMatch)},         {"all-apps", text(w.allApps)},
        {"pinned", text(w.pinned)},            {"back", text(w.back)},
        {"all-apps-button", text(w.allAppsButton)}, {"nothing-pinned", text(w.nothingPinned)},
        {"folder", text(w.folder)},            {"documents", text(w.documents)},
        {"downloads", text(w.downloads)},      {"pictures", text(w.pictures)},
        {"settings", text(w.settings)},        {"power", text(w.power)},
        {"lock", text(w.lock)},                {"sleep", text(w.sleep)},
        {"sign-out", text(w.signOut)},         {"restart", text(w.restart)},
        {"shut-down", text(w.shutDown)}});
}

// Lower case, without accents: what search compares (á = a, Ç = c).
std::wstring folded(std::wstring_view text)
{
    std::wstring out(text);
    if (!out.empty())
    {
        std::array<wchar_t, 512> buffer{};
        const int written = FoldStringW(MAP_COMPOSITE, out.c_str(), static_cast<int>(out.size()), buffer.data(),
                                        static_cast<int>(buffer.size()));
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
    std::ranges::transform(out, out.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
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
        platform::openInBackground(path, "start menu");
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
    const bool ok = LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME, &privileges.Privileges[0].Luid) != FALSE &&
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
    const auto clampX = [&](std::int32_t left) { return std::clamp(left, work.left + gap, work.right - gap - width); };
    const auto clampY = [&](std::int32_t top) { return std::clamp(top, work.top + gap, work.bottom - gap - height); };
    switch (anchor.edge)
    {
    case domain::BarPosition::Bottom:
    case domain::BarPosition::Top: {
        const std::int32_t left = anchor.centered ? anchor.bar.left + ((anchor.bar.width() - width) / 2)
                                                  : anchor.bar.left + gap;
        const std::int32_t top = anchor.edge == domain::BarPosition::Bottom ? anchor.bar.top - gap - height
                                                                            : anchor.bar.bottom + gap;
        menu.left = clampX(left);
        menu.top = clampY(top);
        break;
    }
    case domain::BarPosition::Left:
    case domain::BarPosition::Right: {
        const std::int32_t left = anchor.edge == domain::BarPosition::Left ? anchor.bar.right + gap
                                                                           : anchor.bar.left - gap - width;
        const std::int32_t top = anchor.centered ? anchor.bar.top + ((anchor.bar.height() - height) / 2)
                                                 : anchor.bar.top + gap;
        menu.left = clampX(left);
        menu.top = clampY(top);
        break;
    }
    }
    menu.right = menu.left + width;
    menu.bottom = menu.top + height;
    return menu;
}

std::vector<std::size_t> searchApps(std::span<const platform::InstalledApp> apps, std::string_view query,
                                    std::size_t limit)
{
    const std::wstring wanted = folded(utf8To16Lossy(query));
    std::vector<std::pair<int, std::size_t>> ranked; // rank (lower is better), index
    if (wanted.empty())
    {
        return {};
    }
    for (std::size_t i = 0; i < apps.size(); ++i)
    {
        const std::wstring name = folded(utf8To16Lossy(apps[i].name));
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

std::unique_ptr<StartMenu> StartMenu::create(const bar::StartPlan& plan)
{
    Menu made = makeMenu(std::string(startMenuSource()), "start menu");
    if (made.window == nullptr)
    {
        return nullptr;
    }
    std::unique_ptr<StartMenu> menu(new StartMenu());
    menu->m_plan = plan;
    menu->m_instance = std::move(made.instance);
    menu->m_window = made.window;
    auto& instance = *menu->m_instance;
    StartMenu* self = menu.get();
    menu->m_window->setOnHidden([self] {
        if (auto& i = self->m_instance)
        {
            (*i)->set_property("query", Value(slint::SharedString()));
            (*i)->set_property("all-apps", Value(false));
            (*i)->set_property("power-open", Value(false));
        }
        self->m_results.clear();
    });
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
    loadInBackground(menu->m_self, plan.pinned, menu->m_iconSide);
    MenuPlace place;
    place.rect = {0, 0, static_cast<std::int32_t>(std::lround(kMenuWidth * scale)),
                  static_cast<std::int32_t>(std::lround(kMenuHeight * scale))};
    place.scale = scale;
    menu->m_window->warmUp(place);
    return menu;
}

StartMenu::~StartMenu()
{
    m_self->store(nullptr); // what the loader still sends back is dropped
    if (m_instance)
    {
        (*m_instance)->hide();
    }
}

void StartMenu::setLook(const PanelLook& look)
{
    if (m_instance)
    {
        m_radius = std::clamp(look.radius, 10.0, 18.0);
        wear(**m_instance, look, m_radius);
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
        loadInBackground(m_self, m_plan.pinned, side);
    }
    const auto width = static_cast<std::int32_t>(std::lround(kMenuWidth * anchor.scale));
    const auto height = static_cast<std::int32_t>(std::lround(kMenuHeight * anchor.scale));
    MenuPlace place;
    place.rect = startMenuRect(anchor, width, height);
    place.scale = anchor.scale;
    place.from = anchor.edge;
    place.radius = m_radius;
    m_window->showAt(place, bar);
}

void StartMenu::hide()
{
    if (m_window != nullptr)
    {
        m_window->hide();
    }
}

void StartMenu::loadInBackground(Self self, std::vector<std::string> pinned, int iconSide)
{
    const auto send = [](const Self& to, auto work) {
        slint::invoke_from_event_loop([to, work = std::move(work)]() mutable {
            if (StartMenu* menu = to->load())
            {
                work(*menu);
            }
        });
    };
    try
    {
        std::thread([self = std::move(self), pinned = std::move(pinned), iconSide, send] {
            const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
            try
            {
                auto apps = platform::installedApps();
                if (!apps)
                {
                    log::warn("start menu: the app list: {}", apps.error().toString());
                }
                else
                {
                    // Pinned first: they show the moment the menu opens.
                    std::vector<std::size_t> order;
                    order.reserve(apps->size());
                    for (const auto& id : pinned)
                    {
                        if (const auto found = std::ranges::find(*apps, id, &platform::InstalledApp::id);
                            found != apps->end())
                        {
                            order.push_back(static_cast<std::size_t>(found - apps->begin()));
                        }
                    }
                    for (std::size_t i = 0; i < apps->size(); ++i)
                    {
                        if (std::ranges::find(order, i) == order.end())
                        {
                            order.push_back(i);
                        }
                    }
                    std::vector<std::wstring> ids;
                    ids.reserve(apps->size());
                    for (const auto& app : *apps)
                    {
                        ids.push_back(utf8To16Lossy(app.id));
                    }
                    send(self, [list = std::move(*apps)](StartMenu& menu) mutable { menu.onApps(std::move(list)); });
                    Batch batch;
                    auto sent = std::chrono::steady_clock::now();
                    for (const std::size_t index : order)
                    {
                        if (self->load() == nullptr)
                        {
                            break; // the menu is gone (a rebuild): nobody wants the rest
                        }
                        batch.emplace_back(
                            index,
                            providers::fitPixels(providers::appIconPixels(ids[index], iconSide), iconSide));
                        if (batch.size() >= kIconsPerBatch || std::chrono::steady_clock::now() - sent > kBatchEvery)
                        {
                            send(self, [icons = std::move(batch)](StartMenu& menu) mutable {
                                menu.onIcons(std::move(icons));
                            });
                            batch = {};
                            sent = std::chrono::steady_clock::now();
                        }
                    }
                    if (!batch.empty())
                    {
                        send(self, [icons = std::move(batch)](StartMenu& menu) mutable { menu.onIcons(std::move(icons)); });
                    }
                }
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

void StartMenu::onApps(std::vector<platform::InstalledApp> apps)
{
    m_apps = std::move(apps);
    m_icons.assign(m_apps.size(), slint::Image());
    m_pinnedApps.clear();
    for (const auto& id : m_plan.pinned)
    {
        const auto found = std::ranges::find(m_apps, id, &platform::InstalledApp::id);
        if (found != m_apps.end())
        {
            m_pinnedApps.push_back(static_cast<std::size_t>(found - m_apps.begin()));
        }
    }
    m_pinnedModel = std::make_shared<slint::VectorModel<Value>>();
    for (const std::size_t index : m_pinnedApps)
    {
        m_pinnedModel->push_back(appValue(m_apps[index], m_icons[index]));
    }
    m_allModel = std::make_shared<slint::VectorModel<Value>>();
    for (std::size_t i = 0; i < m_apps.size(); ++i)
    {
        m_allModel->push_back(appValue(m_apps[i], m_icons[i]));
    }
    (*m_instance)->set_property("pinned", Value(std::shared_ptr<slint::Model<Value>>(m_pinnedModel)));
    (*m_instance)->set_property("apps", Value(std::shared_ptr<slint::Model<Value>>(m_allModel)));
    if (auto query = (*m_instance)->get_property("query"); query && query->to_string())
    {
        search(std::string_view(*query->to_string())); // typed before the list came
    }
    log::info("start menu: {} apps, {} pinned", m_apps.size(), m_pinnedApps.size());
}

void StartMenu::onIcons(Batch icons)
{
    for (auto& [index, pixels] : icons)
    {
        if (index >= m_apps.size())
        {
            continue;
        }
        m_icons[index] = imageFromPixels(pixels);
        const Value row = appValue(m_apps[index], m_icons[index]);
        m_allModel->set_row_data(index, row);
        for (std::size_t i = 0; i < m_pinnedApps.size(); ++i)
        {
            if (m_pinnedApps[i] == index)
            {
                m_pinnedModel->set_row_data(i, row);
            }
        }
        for (std::size_t i = 0; i < m_results.size() && m_resultsModel; ++i)
        {
            if (m_results[i] == index)
            {
                m_resultsModel->set_row_data(i, row);
            }
        }
    }
}

void StartMenu::search(std::string_view query)
{
    // Whatever icons are there: the others come as the loader finds them (onIcons).
    m_results = searchApps(m_apps, query, kResults);
    m_resultsModel = std::make_shared<slint::VectorModel<Value>>();
    for (const std::size_t index : m_results)
    {
        m_resultsModel->push_back(appValue(m_apps[index], m_icons[index]));
    }
    (*m_instance)->set_property("results", Value(std::shared_ptr<slint::Model<Value>>(m_resultsModel)));
}

void StartMenu::launch(std::string_view id)
{
    hide();
    platform::launchAppInBackground(std::string(id), "start menu");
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
    const UINT how = action == "restart" ? EWX_REBOOT : action == "shutdown" ? EWX_SHUTDOWN | EWX_POWEROFF : EWX_LOGOFF;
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

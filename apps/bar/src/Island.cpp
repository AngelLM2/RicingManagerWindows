#include "Island.hpp"

#include "AppFaces.hpp"
#include "EmbeddedUi.hpp"
#include "Glass.hpp"
#include "Personal.hpp"
#include "Pictures.hpp"
#include "PopupMenu.hpp"
#include "Prompt.hpp"
#include "ScreenWatch.hpp"
#include "SlintPlatform.hpp"
#include "WindowList.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/platform/Apps.hpp"

#include <windows.h>

#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wil/com.h>
#include <wil/resource.h>

#include <mmsystem.h>
#include <ole2.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cwctype>
#include <filesystem>
#include <format>
#include <random>
#include <utility>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Struct;
using slint::interpreter::Value;
using namespace std::chrono_literals;
using SteadyClock = std::chrono::steady_clock;

constexpr double kGap = 7.0;   // from the edge, or the bar over it; logical pixels
constexpr double kStrip = 5.0; // what is left of it behind the edge
constexpr double kStripWide = 116.0;
constexpr double kCorner = 26.0; // open
constexpr double kCoverSide = 118.0;
constexpr double kSmallCover = 22.0;
constexpr double kAppSide = 24.0;
constexpr double kFileSide = 48.0;
constexpr std::size_t kMaxFiles = 24;
constexpr std::size_t kMaxApps = 24;

struct TabKind
{
    std::string_view id, icon, pt, en;
};
constexpr std::array<TabKind, 5> kTabs = {{{"music", "music", "M\u00FAsica", "Music"},
                                           {"volume", "volume", "Volume", "Volume"},
                                           {"timer", "timer", "Timer", "Timer"},
                                           {"tasks", "tasks", "Tarefas", "Tasks"},
                                           {"files", "shelf", "Arquivos", "Files"}}};

// UI thread only.
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
bool g_wantsWindow = false;
IslandWindow* g_created = nullptr;
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

Value text(std::string_view words)
{
    return Value(slint::SharedString(words));
}

Value modelOf(std::vector<Value> rows)
{
    return Value(
        std::shared_ptr<slint::Model<Value>>(std::make_shared<slint::VectorModel<Value>>(std::move(rows))));
}

// "3:57", "1:02:03".
std::string lengthText(double seconds)
{
    const auto whole = static_cast<long long>(std::max(0.0, seconds));
    return whole >= 3600 ? std::format("{}:{:02}:{:02}", whole / 3600, whole / 60 % 60, whole % 60)
                         : std::format("{}:{:02}", whole / 60, whole % 60);
}

// The time as the person's Windows writes it.
std::string timeText()
{
    std::array<wchar_t, 32> buffer{};
    const int count = GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, nullptr, nullptr,
                                      buffer.data(), static_cast<int>(buffer.size()));
    return count > 1 ? utf16To8Lossy(std::wstring_view(buffer.data(), static_cast<std::size_t>(count - 1)))
                     : std::string();
}

const domain::Color* fixedColor(const std::optional<domain::ColorRef>& ref)
{
    return ref ? std::get_if<domain::Color>(&ref->value) : nullptr;
}

slint::Color colorOf(const domain::Color& color)
{
    return slint::Color::from_rgb_uint8(color.r, color.g, color.b);
}

std::vector<std::wstring> filesOf(IDataObject* data)
{
    std::vector<std::wstring> files;
    FORMATETC format{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    wil::unique_stg_medium medium;
    if (data == nullptr || FAILED(data->GetData(&format, &medium)))
    {
        return files;
    }
    const auto drop = static_cast<HDROP>(medium.hGlobal);
    const UINT count = DragQueryFileW(drop, 0xFFFFFFFFU, nullptr, 0);
    for (UINT i = 0; i < std::min<UINT>(count, static_cast<UINT>(kMaxFiles)); ++i)
    {
        std::wstring file(DragQueryFileW(drop, i, nullptr, 0), L'\0');
        if (!file.empty() && DragQueryFileW(drop, i, file.data(), static_cast<UINT>(file.size() + 1)) != 0)
        {
            files.push_back(std::move(file));
        }
    }
    return files;
}

// Says when what is dragged from the shelf is let go of, and keeps the worker's heart beating meanwhile: the
// drag runs a loop of its own.
class DragSource final : public IDropSource
{
public:
    DragSource() = default;
    virtual ~DragSource() = default;
    DragSource(const DragSource&) = delete;
    DragSource& operator=(const DragSource&) = delete;
    DragSource(DragSource&&) = delete;
    DragSource& operator=(DragSource&&) = delete;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override
    {
        if (object == nullptr)
        {
            return E_POINTER;
        }
        if (id == __uuidof(IUnknown) || id == __uuidof(IDropSource))
        {
            *object = static_cast<IDropSource*>(this);
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_references; }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG left = --m_references;
        if (left == 0)
        {
            delete this;
        }
        return left;
    }
    HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL escaped, DWORD keys) override
    {
        if (escaped != FALSE)
        {
            return DRAGDROP_S_CANCEL;
        }
        return (keys & MK_LBUTTON) == 0 ? DRAGDROP_S_DROP : S_OK;
    }
    HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }

private:
    std::atomic<ULONG> m_references{1};
};

void CALLBACK beatMeanwhile(HWND, UINT, UINT_PTR, DWORD)
{
    if (auto* loop = Win32Platform::current())
    {
        loop->turn();
    }
}

} // namespace

// What Windows tells of files dragged over the island.
class Island::DropTarget final : public IDropTarget
{
public:
    explicit DropTarget(Island* island)
        : m_island(island)
    {
    }
    virtual ~DropTarget() = default;
    DropTarget(const DropTarget&) = delete;
    DropTarget& operator=(const DropTarget&) = delete;
    DropTarget(DropTarget&&) = delete;
    DropTarget& operator=(DropTarget&&) = delete;

    void forget() noexcept { m_island = nullptr; }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override
    {
        if (object == nullptr)
        {
            return E_POINTER;
        }
        if (id == __uuidof(IUnknown) || id == __uuidof(IDropTarget))
        {
            *object = static_cast<IDropTarget*>(this);
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_references; }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG left = --m_references;
        if (left == 0)
        {
            delete this;
        }
        return left;
    }
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data, DWORD, POINTL, DWORD* effect) override
    {
        FORMATETC format{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        m_files = data != nullptr && data->QueryGetData(&format) == S_OK;
        return over(effect);
    }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL, DWORD* effect) override { return over(effect); }
    HRESULT STDMETHODCALLTYPE DragLeave() override
    {
        if (m_island != nullptr)
        {
            m_island->over(false);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Drop(IDataObject* data, DWORD, POINTL, DWORD* effect) override
    {
        const HRESULT result = over(effect);
        if (m_island != nullptr && m_files)
        {
            m_island->dropped(filesOf(data));
        }
        return result;
    }

private:
    HRESULT over(DWORD* effect)
    {
        const bool taken = m_files && m_island != nullptr && !m_island->m_dragging;
        if (effect != nullptr)
        {
            // The files stay where they are: the shelf only remembers them.
            *effect = taken ? ((*effect & DROPEFFECT_LINK) != 0 ? DROPEFFECT_LINK : DROPEFFECT_COPY)
                            : DROPEFFECT_NONE;
        }
        if (taken)
        {
            m_island->over(true);
        }
        return S_OK;
    }

    std::atomic<ULONG> m_references{1};
    Island* m_island;
    bool m_files = false;
};

bool Island::wantsWindow() noexcept
{
    return g_wantsWindow;
}

std::unique_ptr<slint::platform::WindowAdapter> Island::makeWindow()
{
    auto window = std::make_unique<IslandWindow>();
    g_created = window.get();
    return window;
}

Island::Island(Host host)
    : m_host(std::move(host))
{
    m_owner->island = this;
}

Island::~Island()
{
    {
        const std::scoped_lock lock(m_owner->mutex);
        m_owner->island = nullptr;
    }
    PopupMenu::instance().forget(this);
    Prompt::instance().forget(this);
    if (m_personal != 0)
    {
        Personal::instance().unsubscribe(m_personal);
    }
    if (m_faces != 0)
    {
        WindowTracker::instance().unsubscribe(m_faces);
    }
    if (m_target != nullptr)
    {
        RevokeDragDrop(static_cast<HWND>(m_window->hwnd()));
        auto* const target = static_cast<DropTarget*>(m_target);
        target->forget();
        target->Release();
    }
    if (m_window != nullptr)
    {
        m_window->setEvents({});
    }
    if (m_instance)
    {
        (*m_instance)->hide();
    }
    m_instance.reset();
    if (m_ole)
    {
        OleUninitialize();
    }
}

void Island::tellFrom(const std::shared_ptr<Owner>& owner, std::function<void(Island&)> what)
{
    slint::invoke_from_event_loop([owner, what = std::move(what)] {
        Island* island = nullptr;
        {
            const std::scoped_lock lock(owner->mutex);
            island = owner->island;
        }
        if (island != nullptr)
        {
            what(*island);
        }
    });
}

bool Island::ensure()
{
    if (m_instance)
    {
        return true;
    }
    slint::interpreter::ComponentCompiler compiler;
    const auto definition = compiler.build_from_source(std::string(uiSource("island")), "island.slint");
    if (!definition)
    {
        for (const auto& diagnostic : compiler.diagnostics())
        {
            log::error("island {}:{}: {}", diagnostic.line, diagnostic.column,
                       std::string_view(diagnostic.message));
        }
        return false;
    }
    g_wantsWindow = true;
    g_created = nullptr;
    Instance instance = definition->create();
    g_wantsWindow = false;
    m_window = std::exchange(g_created, nullptr);
    if (m_window == nullptr)
    {
        log::error("island: Slint asked for no window");
        return false;
    }
    m_instance = instance;
    useBarFont(m_window->window());

    const auto on = [&](const char* name, std::function<void(std::span<const Value>)> act) {
        instance->set_callback(name, [act = std::move(act)](std::span<const Value> arguments) {
            act(arguments);
            return Value();
        });
    };
    const auto word = [](std::span<const Value> arguments, std::size_t at) {
        const auto value = arguments.size() > at ? arguments[at].to_string() : std::nullopt;
        return value ? std::string(*value) : std::string();
    };
    const auto number = [](std::span<const Value> arguments, std::size_t at) {
        const auto value = arguments.size() > at ? arguments[at].to_number() : std::nullopt;
        return value.value_or(-1.0);
    };
    on("chosen", [this, word](auto arguments) {
        m_tab = word(arguments, 0);
        settle();
    });
    on("act", [this, word](auto arguments) { act(word(arguments, 0)); });
    on("set-level", [this, number](auto arguments) {
        const auto index = static_cast<int>(number(arguments, 0));
        const auto level = static_cast<float>(std::clamp(number(arguments, 1), 0.0, 1.0));
        if (!m_mixer)
        {
            return;
        }
        if (index < 0)
        {
            m_mixer->setLevel(level);
        }
        else if (static_cast<std::size_t>(index) < m_apps.size())
        {
            m_mixer->setLevel(m_apps[static_cast<std::size_t>(index)].identity, level);
        }
    });
    on("mute", [this, number](auto arguments) {
        const auto index = static_cast<int>(number(arguments, 0));
        if (!m_mixer)
        {
            return;
        }
        if (index < 0)
        {
            m_mixer->toggleMute();
        }
        else if (static_cast<std::size_t>(index) < m_apps.size())
        {
            m_mixer->toggleMute(m_apps[static_cast<std::size_t>(index)].identity);
        }
    });
    on("toggle-task", [number](auto arguments) {
        Personal::instance().change(
            [index = static_cast<std::size_t>(std::max(0.0, number(arguments, 0)))](PersonalData& data) {
                if (index < data.tasks.size())
                {
                    data.tasks[index].done = !data.tasks[index].done;
                }
            });
    });
    on("remove-task", [number](auto arguments) {
        Personal::instance().change(
            [index = static_cast<std::size_t>(std::max(0.0, number(arguments, 0)))](PersonalData& data) {
                if (index < data.tasks.size())
                {
                    data.tasks.erase(data.tasks.begin() + static_cast<std::ptrdiff_t>(index));
                }
            });
    });
    on("add-task", [this](auto) { addTask(); });
    on("open-file", [number](auto arguments) {
        const auto& shelf = Personal::instance().data().shelf;
        const auto index = static_cast<std::size_t>(std::max(0.0, number(arguments, 0)));
        if (index < shelf.size())
        {
            platform::openInBackground(utf8To16Lossy(shelf[index]), "island");
        }
    });
    on("remove-file", [number](auto arguments) {
        Personal::instance().change(
            [index = static_cast<std::size_t>(std::max(0.0, number(arguments, 0)))](PersonalData& data) {
                if (index < data.shelf.size())
                {
                    data.shelf.erase(data.shelf.begin() + static_cast<std::ptrdiff_t>(index));
                }
            });
    });
    on("drag-file", [this, number](auto arguments) {
        // Not inside the press Slint is still telling of: the drag runs a loop of its own.
        tellFrom(m_owner,
                 [index = static_cast<int>(number(arguments, 0))](Island& self) { self.drag(index); });
    });

    IslandWindow::Events events;
    events.opening = [this](double open) { (*m_instance)->set_property("open", Value(open)); };
    events.hovered = [this](bool over) { hovered(over); };
    events.pressed = [this] {
        if (!m_open)
        {
            open();
        }
    };
    events.context = [this] { menu(); };
    m_window->setEvents(std::move(events));

    const bool pt = portuguese();
    instance->set_property(
        "words", Value(Struct{{"tasks-empty", text(pt ? "Nada por fazer. Toque em + para anotar algo."
                                                      : "Nothing to do. Click + to write something down.")},
                              {"files-empty",
                               text(pt ? "Arraste arquivos para c\u00E1 e pegue de volta quando precisar"
                                       : "Drag files here, and take them back when you need them")},
                              {"files-drop", text(pt ? "Solte aqui" : "Drop here")},
                              {"start", text(pt ? "Come\u00E7ar" : "Start")},
                              {"pause", text(pt ? "Pausar" : "Pause")},
                              {"again", text(pt ? "De novo" : "Again")},
                              {"over", text(pt ? "Acabou o tempo!" : "Time is up!")},
                              {"all", text(pt ? "Tudo" : "Everything")}}));

    // Files dragged from anywhere are left on it.
    m_ole = SUCCEEDED(OleInitialize(nullptr));
    if (m_ole)
    {
        auto* const target = new DropTarget(this); // released in ~Island
        if (SUCCEEDED(RegisterDragDrop(static_cast<HWND>(m_window->hwnd()), target)))
        {
            m_target = target;
        }
        else
        {
            target->Release();
            log::warn("island: files cannot be dropped on it");
        }
    }
    m_personal = Personal::instance().subscribe([this] {
        tellTasks();
        tellFiles();
        tellClock();
    });
    m_faces = WindowTracker::instance().subscribe([this] {
        if (m_open && m_tab == "volume")
        {
            tellApps(); // a name or an icon came
        }
    });
    m_player = std::make_unique<providers::MediaWatcher>(
        [owner = m_owner](const providers::MediaState& state) {
            tellFrom(owner, [state](Island& self) { self.played(state); });
        },
        providers::MediaDetails::Large);
    instance->show(); // prepared, not shown
    m_beat.start(slint::TimerMode::Repeated, 1s, [this] { beat(); });
    return true;
}

void Island::show(const domain::IslandConfig& config, const Place& place)
{
    if (!ensure())
    {
        return;
    }
    const bool first = m_place.monitor == nullptr;
    m_config = config;
    m_place = place;
    auto& instance = *m_instance;
    const auto known = tabs();
    std::vector<Value> rows;
    for (const std::string_view id : known)
    {
        const auto kind = std::ranges::find(kTabs, id, &TabKind::id);
        if (kind != kTabs.end())
        {
            rows.emplace_back(Struct{{"id", text(kind->id)},
                                     {"icon", text(kind->icon)},
                                     {"name", text(portuguese() ? kind->pt : kind->en)}});
        }
    }
    instance->set_property("tabs", modelOf(std::move(rows)));
    if (std::ranges::find(known, m_tab) == known.end())
    {
        m_tab = known.empty() ? std::string() : std::string(known.front());
    }
    instance->set_property("tab", text(m_tab));
    dress();
    const auto width = instance->get_property("want-width");
    const auto height = instance->get_property("want-height");
    m_window->placeAt(place.middle, place.line, place.scale,
                      width ? width->to_number().value_or(476.0) : 476.0,
                      height ? height->to_number().value_or(200.0) : 200.0);
    m_coverOf.reset(); // made for another scale, maybe
    played(m_music);
    tellClock();
    tellTasks();
    m_pictures.clear();
    tellFiles();
    if (first)
    {
        log::info("island: at {},{}", place.middle, place.line);
    }
    beat();
}

void Island::dress()
{
    m_look = m_host.look();
    if (const auto* tint = fixedColor(m_config.tint))
    {
        m_look.tint = colorOf(*tint);
    }
    if (const auto* foreground = fixedColor(m_config.foreground))
    {
        m_look.foreground = colorOf(*foreground);
    }
    if (const auto* accent = fixedColor(m_config.accent))
    {
        m_look.accent = colorOf(*accent);
    }
    auto& instance = *m_instance;
    instance->set_property("tint", Value(slint::Brush(m_look.tint)));
    instance->set_property("foreground", Value(slint::Brush(m_look.foreground)));
    instance->set_property("accent", Value(slint::Brush(m_look.accent)));
    const domain::Color on = inkOver({m_look.accent.red(), m_look.accent.green(), m_look.accent.blue(), 255});
    instance->set_property("on", Value(slint::Brush(colorOf(on))));
}

std::vector<std::string_view> Island::tabs() const
{
    std::vector<std::string_view> known;
    for (const TabKind& kind : kTabs)
    {
        if (m_config.shows.empty())
        {
            known.push_back(kind.id);
        }
    }
    for (const std::string& id : m_config.shows)
    {
        known.push_back(id);
    }
    return known;
}

bool Island::covered() const
{
    // The first window from the front that lies where the pill would be, ours and what is no window of an app
    // aside.
    const auto pixels = [this](double length) {
        return static_cast<LONG>(std::lround(length * m_place.scale));
    };
    const RECT pill{m_place.middle - pixels(100.0), m_place.line, m_place.middle + pixels(100.0),
                    m_place.line + pixels(kGap + 30.0)};
    for (HWND hwnd = GetTopWindow(nullptr); hwnd != nullptr; hwnd = GetWindow(hwnd, GW_HWNDNEXT))
    {
        if (IsWindowVisible(hwnd) == FALSE || IsIconic(hwnd) != FALSE)
        {
            continue;
        }
        DWORD process = 0;
        GetWindowThreadProcessId(hwnd, &process);
        if (process == GetCurrentProcessId())
        {
            continue;
        }
        std::array<wchar_t, 64> name{};
        GetClassNameW(hwnd, name.data(), static_cast<int>(name.size()));
        const std::wstring_view kind(name.data());
        if (kind == L"Progman" || kind == L"WorkerW")
        {
            return false; // the desktop: nothing over it is here
        }
        const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        BOOL cloaked = FALSE;
        RECT rect{};
        RECT shared{};
        if ((style & (WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE)) != 0 ||
            (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) &&
             cloaked != FALSE) ||
            FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &rect, sizeof(rect))) ||
            IntersectRect(&shared, &rect, &pill) == FALSE)
        {
            continue;
        }
        return true;
    }
    return false;
}

void Island::lookAgain()
{
    if (m_instance)
    {
        beat();
    }
}

void Island::beat()
{
    if (m_place.monitor == nullptr)
    {
        return;
    }
    m_window->showUp(!fullscreenOn(m_place.monitor));
    if (m_clock == Clock::Running && SteadyClock::now() >= m_ends)
    {
        ring();
    }
    if (m_open)
    {
        (*m_instance)->set_property("now", text(timeText()));
        if (m_tab == "music")
        {
            tellMusic();
        }
    }
    if (m_clock == Clock::Running)
    {
        tellClock();
    }
    m_tucked = covered() && SteadyClock::now() >= m_news;
    settle();
}

void Island::settle()
{
    if (m_place.monitor == nullptr)
    {
        return;
    }
    auto& instance = *m_instance;
    const bool plays = m_music.session && m_music.playing;
    const std::string_view rest = m_filesOver                                           ? "drop"
                                  : m_clock == Clock::Running || m_clock == Clock::Held ? "timer"
                                  : plays                                               ? "music"
                                                                                        : "";
    instance->set_property("rest", text(rest));
    const auto length = [&](const char* property) {
        const auto value = instance->get_property(property);
        return value ? value->to_number().value_or(0.0) : 0.0;
    };
    const double width = length("rest-width");
    const double height = length("rest-height");
    IslandWindow::Shape shape;
    if (m_open)
    {
        shape = {length("want-width"), length("want-height"), kCorner, kGap, 1.0};
    }
    else if (m_tucked && !m_filesOver)
    {
        shape = {std::min(width, kStripWide), height, height / 2.0, kStrip - height, 0.0};
    }
    else
    {
        shape = {width, height, height / 2.0, kGap, 0.0};
    }
    m_window->shapeTo(shape);

    const bool eyes = !m_open && rest.empty() && !m_tucked;
    const bool dances = !m_open && rest == "music" && !m_tucked;
    if (eyes || dances)
    {
        if (!m_restless.running())
        {
            m_restless.start(slint::TimerMode::Repeated, 90ms, [this] { restless(); });
        }
    }
    else
    {
        m_restless.stop();
    }
    const bool mixes = m_open && m_tab == "volume";
    if (mixes && !m_mixer)
    {
        m_mixer = std::make_unique<providers::Mixer>([owner = m_owner](const providers::MixerState& state) {
            tellFrom(owner, [state](Island& self) { self.mixed(state); });
        });
    }
    if (m_mixer)
    {
        m_mixer->watch(mixes);
    }
}

void Island::open(std::string_view tab)
{
    if (!m_instance || m_place.monitor == nullptr)
    {
        return;
    }
    if (!tab.empty())
    {
        m_tab = std::string(tab);
        (*m_instance)->set_property("tab", text(m_tab));
    }
    m_hover.stop();
    if (!std::exchange(m_open, true))
    {
        SetWindowPos(static_cast<HWND>(m_window->hwnd()), HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        (*m_instance)->set_property("now", text(timeText()));
        tellMusic();
        tellClock();
    }
    settle();
}

void Island::close()
{
    m_leave.stop();
    if (std::exchange(m_open, false))
    {
        if (m_clock == Clock::Over)
        {
            m_clock = Clock::Set; // seen
            tellClock();
        }
        m_tucked = covered() && SteadyClock::now() >= m_news;
        settle();
    }
}

void Island::hovered(bool over)
{
    if (over)
    {
        m_leave.stop();
        if (!m_open)
        {
            // Not for a mouse on its way to somewhere else; behind the edge, less so.
            m_hover.start(slint::TimerMode::SingleShot, m_tucked ? 240ms : 110ms, [this] {
                if (m_window->over())
                {
                    open();
                }
            });
        }
        return;
    }
    m_hover.stop();
    leaving();
}

void Island::leaving()
{
    m_leave.start(slint::TimerMode::SingleShot, 380ms, [this] {
        if (m_window->over() || m_filesOver || m_dragging || SteadyClock::now() < m_news)
        {
            return;
        }
        if (PopupMenu::instance().openFor(this) || Prompt::instance().openFor(this))
        {
            leaving(); // something of it is open: it stays as long
            return;
        }
        close();
    });
}

void Island::restless()
{
    auto& instance = *m_instance;
    if (m_music.playing && m_clock != Clock::Running && m_clock != Clock::Held)
    {
        static std::minstd_rand random(2026);
        std::vector<Value> levels;
        for (int i = 0; i < 4; ++i)
        {
            levels.emplace_back(0.25 + ((static_cast<double>(random() % 1000) / 1000.0) * 0.75));
        }
        instance->set_property("levels", modelOf(std::move(levels)));
        return;
    }
    // The eyes follow the mouse, and blink now and then.
    POINT mouse{};
    GetCursorPos(&mouse);
    if (mouse.x != m_mouseX || mouse.y != m_mouseY)
    {
        m_mouseX = mouse.x;
        m_mouseY = mouse.y;
        const double dx = mouse.x - m_place.middle;
        const double dy = mouse.y - m_place.line - (kGap * m_place.scale);
        const double away = std::hypot(dx, dy) + (120.0 * m_place.scale);
        instance->set_property("look-x", Value(std::round(dx / away * 40.0) / 10.0));
        instance->set_property("look-y", Value(std::round(dy / away * 40.0) / 10.0));
    }
    m_wink = (m_wink + 1) % 47;
    if (m_wink == 0 || m_wink == 2)
    {
        instance->set_property("shut", Value(m_wink == 0));
    }
}

// ---- its menu
// ----------------------------------------------------------------------------------------------

void Island::menu()
{
    const bool pt = portuguese();
    std::vector<PopupRow> rows = {{.label = pt ? "Ilha" : "Island", .icon = "sparkles", .heading = true}};
    const auto known = tabs();
    for (const TabKind& kind : kTabs)
    {
        rows.push_back({.id = std::string(kind.id),
                        .label = std::string(pt ? kind.pt : kind.en),
                        .icon = kind.icon,
                        .checked = std::ranges::find(known, kind.id) != known.end()});
    }
    rows.emplace_back();
    rows.push_back({.id = "customize", .label = pt ? "Personalizar" : "Customize", .icon = "paint"});
    rows.push_back({.id = "remove",
                    .label = pt ? "Tirar a ilha" : "Remove the island",
                    .icon = "trash",
                    .danger = true});
    PanelLook look = m_look;
    PanelAnchor anchor = anchorAtMouse(look.edge);
    PopupMenu::instance().show(
        look, anchor, nullptr, std::move(rows),
        [this](std::string_view id) {
            if (id == "remove")
            {
                m_host.remove(); // this island goes with it
                return;
            }
            if (id == "customize")
            {
                m_host.customize();
                return;
            }
            std::vector<std::string> shows;
            const auto now = tabs();
            for (const TabKind& kind : kTabs)
            {
                const bool there = std::ranges::find(now, kind.id) != now.end();
                if (there != (kind.id == id))
                {
                    shows.emplace_back(kind.id);
                }
            }
            if (!shows.empty())
            {
                m_host.show(std::move(shows));
            }
        },
        this);
}

// ---- what is playing
// ---------------------------------------------------------------------------------------

void Island::played(const providers::MediaState& state)
{
    const bool other = state.title != m_music.title || state.artist != m_music.artist;
    const bool begins = state.playing && (other || !m_music.playing);
    m_music = state;
    const double drawn = m_place.scale * m_window->factor();
    const int side = static_cast<int>(std::lround(kCoverSide * drawn));
    if (state.cover != m_coverOf || side != m_coverSide)
    {
        m_coverOf = state.cover;
        m_coverSide = side;
        m_cover = {};
        m_smallCover = {};
        if (state.cover)
        {
            auto cover = cropped(*state.cover, side, side);
            roundCorners(cover, 18.0 * drawn);
            m_cover = imageFromPixels(cover);
            const int less = static_cast<int>(std::lround(kSmallCover * drawn));
            auto tiny = cropped(*state.cover, less, less);
            roundCorners(tiny, 7.0 * drawn);
            m_smallCover = imageFromPixels(tiny);
        }
    }
    tellMusic();
    if (begins && !state.title.empty())
    {
        m_news = SteadyClock::now() + 4s; // it comes out to say what plays
        m_tucked = false;
    }
    settle();
}

void Island::tellMusic()
{
    double position = m_music.positionSeconds;
    if (m_music.playing)
    {
        const std::chrono::duration<double> since = std::chrono::system_clock::now() - m_music.at;
        position += std::max(0.0, since.count());
    }
    const bool measured = m_music.lengthSeconds > 0.0;
    position = std::clamp(position, 0.0, std::max(m_music.lengthSeconds, 0.0));
    const bool pt = portuguese();
    const bool nothing = m_music.title.empty();
    auto& instance = *m_instance;
    instance->set_property(
        "music",
        Value(Struct{{"title", text(nothing ? m_music.artist : m_music.title)},
                     {"artist", text(nothing ? std::string_view(pt ? "Toque algo e ele aparece aqui"
                                                                   : "Play something and it shows here")
                                             : std::string_view(m_music.artist))},
                     {"has-cover", Value(m_cover.size().width > 0)},
                     {"cover", Value(m_cover)},
                     {"small", Value(m_smallCover)},
                     {"playing", Value(m_music.playing)},
                     {"progress", Value(measured ? position / m_music.lengthSeconds : 0.0)},
                     {"past", text(measured ? lengthText(position) : std::string())},
                     {"whole", text(measured ? lengthText(m_music.lengthSeconds) : std::string())},
                     {"empty", text(pt ? "Nada tocando" : "Nothing playing")}}));
    instance->set_property("rest-text", text(nothing ? m_music.artist : m_music.title));
}

// ---- the volume of each app
// --------------------------------------------------------------------------------

void Island::mixed(const providers::MixerState& state)
{
    m_mix = state;
    // The ones that were there keep their places: nothing moves under the mouse.
    std::vector<providers::MixerApp> next;
    for (const providers::MixerApp& app : m_apps)
    {
        const auto now = std::ranges::find(state.apps, app.identity, &providers::MixerApp::identity);
        if (now != state.apps.end())
        {
            next.push_back(*now);
        }
    }
    for (const bool playing : {true, false})
    {
        for (const providers::MixerApp& app : state.apps)
        {
            if (app.playing == playing && next.size() < kMaxApps &&
                std::ranges::find(next, app.identity, &providers::MixerApp::identity) == next.end())
            {
                next.push_back(app);
            }
        }
    }
    m_apps = std::move(next);
    tellApps();
}

void Island::tellApps()
{
    auto& instance = *m_instance;
    instance->set_property("has-volume", Value(m_mix.device));
    instance->set_property("level", Value(static_cast<double>(m_mix.level)));
    instance->set_property("muted", Value(m_mix.muted));
    const int side = static_cast<int>(std::lround(kAppSide * m_place.scale * m_window->factor()));
    std::vector<Value> rows;
    for (const providers::MixerApp& app : m_apps)
    {
        std::string name = portuguese() ? "Sons do Windows" : "Windows' sounds";
        slint::Image picture;
        if (!app.identity.empty())
        {
            const auto face = AppFaces::instance().of(app.identity, nullptr);
            name = face->name;
            picture = face->picture ? face->picture->at(side, false) : slint::Image();
        }
        rows.emplace_back(Struct{{"name", text(name)},
                                 {"picture", Value(picture)},
                                 {"has-picture", Value(picture.size().width > 0)},
                                 {"level", Value(static_cast<double>(app.level))},
                                 {"muted", Value(app.muted)}});
    }
    // The rows that stay keep their sliders, one of which may be in the hand.
    if (m_appRows && m_appRows->row_count() == rows.size())
    {
        for (std::size_t i = 0; i < rows.size(); ++i)
        {
            m_appRows->set_row_data(i, rows[i]);
        }
        return;
    }
    m_appRows = std::make_shared<slint::VectorModel<Value>>(std::move(rows));
    instance->set_property("apps", Value(std::shared_ptr<slint::Model<Value>>(m_appRows)));
}

// ---- the timer
// ----------------------------------------------------------------------------------------------

std::chrono::seconds Island::remaining() const
{
    switch (m_clock)
    {
    case Clock::Running:
        return std::max(0s, std::chrono::ceil<std::chrono::seconds>(m_ends - SteadyClock::now()));
    case Clock::Held:
        return m_left;
    case Clock::Over:
        return 0s;
    case Clock::Set:
        break;
    }
    return std::chrono::minutes(Personal::instance().data().timerMinutes);
}

void Island::tellClock()
{
    auto& instance = *m_instance;
    const int minutes = std::max(1, Personal::instance().data().timerMinutes);
    const auto left = remaining();
    instance->set_property("remaining", text(lengthText(static_cast<double>(left.count()))));
    instance->set_property("part", Value(static_cast<double>(left.count()) / (minutes * 60.0)));
    instance->set_property("timer-state", Value(static_cast<double>(static_cast<int>(m_clock))));
    instance->set_property("minutes", Value(static_cast<double>(minutes)));
}

void Island::act(std::string_view what)
{
    if (what == "toggle")
    {
        m_player->toggle();
    }
    else if (what == "next")
    {
        m_player->next();
    }
    else if (what == "previous")
    {
        m_player->previous();
    }
    else if (what == "start")
    {
        m_ends = SteadyClock::now() +
                 (m_clock == Clock::Over ? std::chrono::seconds(Personal::instance().data().timerMinutes * 60)
                                         : remaining());
        m_clock = Clock::Running;
    }
    else if (what == "pause")
    {
        m_left = remaining();
        m_clock = Clock::Held;
    }
    else if (what == "stop")
    {
        m_clock = Clock::Set;
    }
    else if (what.starts_with("set:"))
    {
        int minutes = 0;
        for (const char c : what.substr(4))
        {
            minutes = c >= '0' && c <= '9' && minutes < 1000 ? (minutes * 10) + (c - '0') : minutes;
        }
        m_clock = Clock::Set;
        Personal::instance().change(
            [minutes](PersonalData& data) { data.timerMinutes = std::clamp(minutes, 1, 600); });
    }
    tellClock();
    settle();
}

void Island::ring()
{
    m_clock = Clock::Over;
    tellClock();
    // Windows' own alarm, or else the sound of its notices (the look's, when it has one).
    if (PlaySoundW(L"Notification.Looping.Alarm", nullptr, SND_ALIAS | SND_ASYNC | SND_NODEFAULT) == FALSE)
    {
        PlaySoundW(L"Notification.Default", nullptr, SND_ALIAS | SND_ASYNC);
    }
    m_news = SteadyClock::now() + 12s;
    open("timer");
    m_leave.start(slint::TimerMode::SingleShot, 12'100ms, [this] {
        if (!m_window->over())
        {
            close();
        }
    });
    log::info("island: the timer is over");
}

// ---- tasks and files
// ------------------------------------------------------------------------------------------

void Island::tellTasks()
{
    std::vector<Value> rows;
    for (const TaskItem& task : Personal::instance().data().tasks)
    {
        rows.emplace_back(Struct{{"text", text(task.text)}, {"done", Value(task.done)}});
    }
    (*m_instance)->set_property("tasks", modelOf(std::move(rows)));
}

void Island::addTask()
{
    const bool pt = portuguese();
    Prompt::Ask ask;
    ask.heading = pt ? "Nova tarefa" : "New task";
    ask.icon = "tasks";
    ask.label1 = pt ? "O que falta fazer" : "What is left to do";
    ask.placeholder1 = pt ? "Comprar caf\u00E9" : "Buy coffee";
    ask.accept = [pt](const std::string& words, const std::string&) -> std::string {
        if (words.empty())
        {
            return pt ? "Escreva a tarefa." : "Write the task.";
        }
        Personal::instance().change([&](PersonalData& data) { data.tasks.push_back({words, false}); });
        return {};
    };
    PanelLook look = m_look;
    look.edge = domain::BarPosition::Top;
    PanelAnchor anchor;
    anchor.bar = m_window->rect();
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(static_cast<HMONITOR>(m_place.monitor), &info);
    anchor.work = {info.rcWork.left, info.rcWork.top, info.rcWork.right, info.rcWork.bottom};
    anchor.scale = m_place.scale;
    anchor.x = m_place.middle;
    anchor.y = anchor.bar.bottom;
    Prompt::instance().open(look, anchor, std::move(ask), this);
}

void Island::tellFiles()
{
    const int side = static_cast<int>(std::lround(kFileSide * m_place.scale * m_window->factor()));
    std::vector<Value> rows;
    for (const std::string& file : Personal::instance().data().shelf)
    {
        const std::filesystem::path path(utf8To16Lossy(file));
        auto known = m_pictures.find(file);
        if (known == m_pictures.end())
        {
            known = m_pictures.emplace(file, slint::Image()).first;
            std::wstring type = path.extension().native();
            std::ranges::transform(type, type.begin(),
                                   [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
            constexpr std::array<std::wstring_view, 6> kPictures = {L".jpg", L".jpeg", L".png",
                                                                    L".bmp", L".webp", L".gif"};
            if (std::ranges::find(kPictures, type) != kPictures.end())
            {
                loadPicture(path.native(), side, side,
                            [owner = m_owner, file, side](providers::IconPixels pixels) {
                                tellFrom(owner, [file, side, pixels = std::move(pixels)](Island& self) {
                                    if (pixels.empty())
                                    {
                                        return;
                                    }
                                    auto round = pixels;
                                    roundCorners(round, side * 0.18);
                                    self.m_pictures[file] = imageFromPixels(round);
                                    self.tellFiles();
                                });
                            });
            }
        }
        slint::Image picture = known->second;
        if (picture.size().width == 0)
        {
            // Its own icon, as Explorer shows it.
            const auto face = AppFaces::instance().of(path.native(), nullptr);
            picture = face->picture ? face->picture->at(side, false) : slint::Image();
        }
        rows.emplace_back(Struct{{"name", text(utf16To8Lossy(path.filename().native()))},
                                 {"picture", Value(picture)},
                                 {"has-picture", Value(picture.size().width > 0)}});
    }
    (*m_instance)->set_property("files", modelOf(std::move(rows)));
}

void Island::over(bool files)
{
    if (files == m_filesOver)
    {
        return;
    }
    m_filesOver = files;
    (*m_instance)->set_property("files-over", Value(files));
    if (files)
    {
        const auto known = tabs();
        if (std::ranges::find(known, "files") != known.end())
        {
            open("files");
        }
        return;
    }
    settle();
    leaving();
}

void Island::dropped(const std::vector<std::wstring>& files)
{
    Personal::instance().change([&](PersonalData& data) {
        for (const std::wstring& file : files)
        {
            const std::string name = utf16To8Lossy(file);
            std::erase(data.shelf, name);
            data.shelf.insert(data.shelf.begin(), name);
        }
        if (data.shelf.size() > kMaxFiles)
        {
            data.shelf.resize(kMaxFiles);
        }
    });
    over(false);
    log::info("island: {} file(s) left on it", files.size());
}

void Island::drag(int index)
{
    const auto& shelf = Personal::instance().data().shelf;
    if (index < 0 || static_cast<std::size_t>(index) >= shelf.size() || !m_ole || m_dragging)
    {
        return;
    }
    const std::string file = shelf[static_cast<std::size_t>(index)];
    const std::wstring path = utf8To16Lossy(file);
    wil::com_ptr<IShellItem> item;
    wil::com_ptr<IDataObject> data;
    if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(item.put()))) ||
        FAILED(item->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(data.put()))))
    {
        // It is not there anymore.
        Personal::instance().change([&](PersonalData& all) { std::erase(all.shelf, file); });
        return;
    }
    wil::com_ptr<IDropSource> source;
    source.attach(new DragSource());
    m_dragging = true;
    const UINT_PTR beating = SetTimer(nullptr, 0, 400, &beatMeanwhile);
    DWORD effect = DROPEFFECT_NONE;
    const HRESULT result = SHDoDragDrop(static_cast<HWND>(m_window->hwnd()), data.get(), source.get(),
                                        DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK, &effect);
    KillTimer(nullptr, beating);
    m_dragging = false;
    m_window->window().dispatch_pointer_exit_event(); // the button went up elsewhere
    std::error_code ec;
    if (result == DRAGDROP_S_DROP && (effect == DROPEFFECT_MOVE || !std::filesystem::exists(path, ec)))
    {
        Personal::instance().change([&](PersonalData& all) { std::erase(all.shelf, file); });
    }
    leaving();
}

} // namespace rmw::barapp

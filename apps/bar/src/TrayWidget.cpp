#include "TrayWidget.hpp"

#include "AppLook.hpp"
#include "BarWindow.hpp"
#include "Tooltip.hpp"
#include "TrayHost.hpp"
#include "TrayPanel.hpp"
#include "WorkspacesWidget.hpp"

#include "rmw/base/Log.hpp"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Value;
namespace tray = bar::tray;

// RmwTray's act(id, kind).
enum ActKind : std::uint8_t
{
    kLeft = 0,
    kRight = 1,
    kDouble = 2,
    kHoverStart = 3,
    kHoverEnd = 4,
    kMiddle = 5,
};

enum class Show : std::uint8_t
{
    Panel,
    Promoted,
    All,
};

Show showOf(const domain::BarItem& item)
{
    const std::string show = settingString(item, "show", "panel");
    return show == "all" ? Show::All : show == "promoted" ? Show::Promoted : Show::Panel;
}

constexpr double kIconSide = 16.0; // logical pixels: what apps draw

// What the panel calls an icon: the first line of its tip ("OneDrive"), or its program ("Discord").
std::string nameOf(const TrayHost::IconView& view)
{
    const std::string_view tip(view.tip);
    const std::string_view first = tip.substr(0, tip.find_first_of("\r\n"));
    return first.empty() ? tidyAppName(view.app) : std::string(first);
}

class TrayProvider final : public Provider
{
public:
    TrayProvider(const bar::Slot& slot, const Instance& instance)
        : m_prefix(slot.prefix)
        , m_instance(instance)
        , m_show(showOf(*slot.item))
    {
        const auto edge = instance->get_property("bar-edge");
        const std::string where = edge && edge->to_string() ? std::string(*edge->to_string()) : std::string();
        // Where the panel opens: away from the bar's edge.
        instance->set_property(m_prefix + "-arrow", Value(slint::SharedString(where == "top"     ? "down"
                                                                              : where == "left"  ? "right"
                                                                              : where == "right" ? "left"
                                                                                                 : "up")));
        instance->set_callback(m_prefix + "-act", [this](std::span<const Value> arguments) {
            if (arguments.size() == 2)
            {
                const auto index = arguments[0].to_number();
                const auto kind = arguments[1].to_number();
                if (index && kind)
                {
                    act(m_inBar, static_cast<int>(*index), static_cast<int>(*kind));
                }
            }
            return Value();
        });
        instance->set_callback(m_prefix + "-toggle", [this](std::span<const Value>) {
            togglePanel();
            return Value();
        });
        instance->set_property(m_prefix + "-icons",
                               Value(std::shared_ptr<slint::Model<Value>>(m_inBar.model)));
        m_subscription = TrayHost::instance().subscribe([this] { update(); });
        update();
        // Compiled a while after the bar shows, not at the first click, which then seemed to do nothing.
        m_ahead.start(slint::TimerMode::SingleShot, std::chrono::seconds(3),
                      [this] { static_cast<void>(makePanel()); });
    }

    ~TrayProvider() override
    {
        Tooltip::instance().hide();
        TrayHost::instance().unsubscribe(m_subscription);
    }
    TrayProvider(const TrayProvider&) = delete;
    TrayProvider& operator=(const TrayProvider&) = delete;
    TrayProvider(TrayProvider&&) = delete;
    TrayProvider& operator=(TrayProvider&&) = delete;

private:
    struct Cached
    {
        std::uint64_t revision = 0;
        int side = 0;
        slint::Image image;
        slint::Image shape; // of an icon in one tone
        slint::Image rest;  // and what it has in color
        bool mixed = false;
        providers::IconTone tone = providers::IconTone::Colored;
    };
    // The icons of one place, in order. The rows are changed in place (syncRows): the buttons stay (and so
    // does the mouse's hover on one of them) when an app only changes its icon or tip.
    struct Place
    {
        std::shared_ptr<slint::VectorModel<Value>> model = std::make_shared<slint::VectorModel<Value>>();
        std::vector<std::uint64_t> numbers; // index in the model -> icon number
    };

    void update()
    {
        std::vector<std::uint64_t> inBar;
        std::vector<std::uint64_t> inPanel;
        std::vector<Value> barRows;
        std::vector<Value> panelRows;
        std::map<std::uint64_t, Cached> images;
        const auto shown = m_instance.lock();
        // The very pixels it is drawn with: Slint scales pictures by the nearest one.
        const int side =
            static_cast<int>(std::lround(kIconSide * (shown ? (*shown)->window().scale_factor() : 1.0F)));
        for (const auto& view : TrayHost::instance().icons())
        {
            if (view.icon.hidden)
            {
                continue;
            }
            const bool onBar = m_show == Show::All || (m_show == Show::Promoted && view.promoted);
            Cached& cached = images[view.icon.number];
            if (const auto known = m_images.find(view.icon.number); known != m_images.end() &&
                                                                    known->second.revision == view.revision &&
                                                                    known->second.side == side)
            {
                cached = known->second;
            }
            else
            {
                const providers::IconPixels fitted = providers::fitPixels(view.pixels, side);
                const providers::IconInk ink = providers::inkOf(fitted);
                cached = {view.revision, side, imageFromPixels(fitted), {}, {}, !ink.rest.empty(), ink.tone};
                if (cached.tone != providers::IconTone::Colored)
                {
                    cached.shape = imageFromPixels(ink.shape);
                }
                if (cached.mixed)
                {
                    cached.rest = imageFromPixels(ink.rest);
                }
            }
            auto& numbers = onBar ? inBar : inPanel;
            (onBar ? barRows : panelRows)
                .emplace_back(slint::interpreter::Struct{{"id", Value(static_cast<double>(numbers.size()))},
                                                         {"icon", Value(cached.image)},
                                                         {"shape", Value(cached.shape)},
                                                         {"rest", Value(cached.rest)},
                                                         {"mixed", Value(cached.mixed)},
                                                         {"tone", Value(static_cast<double>(cached.tone))},
                                                         {"name", Value(slint::SharedString(nameOf(view)))}});
            numbers.push_back(view.icon.number);
        }
        m_images = std::move(images);
        if (inBar != m_inBar.numbers || inPanel.size() != m_inPanel.numbers.size() || !m_told)
        {
            // Which icon is where (the system tests click by it); numbers only, no tips.
            log::info("tray: {} shows icons [{}], {} in the overflow", m_prefix, listOf(inBar),
                      inPanel.size());
            m_told = true;
        }
        const double overflow = static_cast<double>(inPanel.size());
        syncRows(*m_inBar.model, m_inBar.numbers, std::move(inBar), barRows);
        syncRows(*m_inPanel.model, m_inPanel.numbers, std::move(inPanel), panelRows);
        if (shown)
        {
            (*shown)->set_property(m_prefix + "-hidden-count", Value(overflow));
        }
        if (m_hovered != 0 && std::ranges::find(m_inBar.numbers, m_hovered) == m_inBar.numbers.end() &&
            std::ranges::find(m_inPanel.numbers, m_hovered) == m_inPanel.numbers.end())
        {
            m_hovered = 0; // it went away under the mouse: its tip would stay for ever
            Tooltip::instance().hide();
        }
        if (m_panel && m_panel->shown())
        {
            if (m_inPanel.numbers.empty())
            {
                m_panel->hide();
            }
            else
            {
                m_panel->refit();
                logPanel();
            }
        }
    }

    static std::string listOf(const std::vector<std::uint64_t>& numbers)
    {
        std::string list;
        for (const std::uint64_t number : numbers)
        {
            list += (list.empty() ? "" : ", ") + std::to_string(number);
        }
        return list;
    }

    void togglePanel()
    {
        Tooltip::instance().hide();
        const auto instance = m_instance.lock();
        if (!instance)
        {
            return;
        }
        if (!makePanel())
        {
            return;
        }
        m_panel->toggle(**instance, barWindowOf(*instance));
        if (m_panel->shown())
        {
            logPanel();
        }
    }

    bool makePanel()
    {
        if (!m_panel)
        {
            m_panel = TrayPanel::create({[this](int index, int kind) { act(m_inPanel, index, kind); },
                                         [this](bool open) {
                                             Tooltip::instance().hide();
                                             if (auto shown = m_instance.lock())
                                             {
                                                 (*shown)->set_property(m_prefix + "-expanded", Value(open));
                                             }
                                             if (!open)
                                             {
                                                 m_panelLine.clear();
                                                 log::info("tray: {} panel closed", m_prefix);
                                             }
                                         }});
            if (!m_panel)
            {
                return false;
            }
            m_panel->setIcons(Value(std::shared_ptr<slint::Model<Value>>(m_inPanel.model)));
        }
        return true;
    }

    void logPanel()
    {
        const bar::Rect rect = m_panel->rect();
        std::string line =
            std::format("tray: {} panel shows icons [{}] at {},{} {}x{}", m_prefix, listOf(m_inPanel.numbers),
                        rect.left, rect.top, rect.width(), rect.height());
        if (line != m_panelLine)
        {
            log::info("{}", line);
        }
        m_panelLine = std::move(line);
    }

    void act(const Place& place, int index, int kind)
    {
        if (index < 0 || static_cast<std::size_t>(index) >= place.numbers.size())
        {
            return;
        }
        const std::uint64_t number = place.numbers[static_cast<std::size_t>(index)];
        POINT cursor{};
        GetCursorPos(&cursor);
        auto& host = TrayHost::instance();
        switch (kind)
        {
        case kLeft: {
            Tooltip::instance().hide();
            // The second click of a double click is one (Explorer sends down, up, double, up — not two clicks
            // and a double). Told apart here alone, by Windows' own time for it: Slint has another one, and
            // between the two a click was lost.
            const auto now = std::chrono::steady_clock::now();
            const bool second = m_lastClick == number &&
                                now - m_lastClickAt < std::chrono::milliseconds(GetDoubleClickTime());
            m_lastClick = second ? 0 : number;
            m_lastClickAt = now;
            host.gesture(number, second ? tray::Gesture::DoubleClick : tray::Gesture::LeftClick, cursor.x,
                         cursor.y);
            break;
        }
        case kRight:
            BarWindow::contextTaken(); // the app's menu, not the bar's
            Tooltip::instance().hide();
            host.gesture(number, tray::Gesture::RightClick, cursor.x, cursor.y);
            break;
        case kDouble:
            break; // kLeft came for it too
        case kMiddle:
            host.gesture(number, tray::Gesture::MiddleClick, cursor.x, cursor.y);
            break;
        case kHoverStart:
            if (m_hovered == number)
            {
                break; // the same hover, told again
            }
            m_hovered = number;
            host.gesture(number, tray::Gesture::HoverStart, cursor.x, cursor.y);
            Tooltip::instance().rest(
                [number, inPanel = &place == &m_inPanel] { return tipOf(number, inPanel); },
                [number] { log::info("tray: tip shown for icon {}", number); });
            break;
        case kHoverEnd:
            if (m_hovered == number)
            {
                m_hovered = 0;
                Tooltip::instance().hide();
            }
            host.gesture(number, tray::Gesture::HoverEnd, cursor.x, cursor.y);
            break;
        default:
            break;
        }
    }

    // The app's own words. The panel already shows their first line.
    static std::string tipOf(std::uint64_t number, bool inPanel)
    {
        const auto* view = TrayHost::instance().find(number);
        if (view == nullptr || !tray::barShowsTip(view->icon))
        {
            return {}; // a version-4 icon without NIF_SHOWTIP shows its own popup
        }
        return inPanel && view->tip.find('\n') == std::string::npos ? std::string() : view->tip;
    }

    std::string m_prefix;
    slint::ComponentWeakHandle<slint::interpreter::ComponentInstance> m_instance;
    Show m_show = Show::Panel;
    std::size_t m_subscription = 0;
    Place m_inBar;
    Place m_inPanel;
    bool m_told = false;
    std::string m_panelLine;
    std::map<std::uint64_t, Cached> m_images;
    std::uint64_t m_hovered = 0;
    std::uint64_t m_lastClick = 0;
    std::chrono::steady_clock::time_point m_lastClickAt;
    slint::Timer m_ahead;
    std::unique_ptr<TrayPanel> m_panel; // last: it goes before what it calls
};

} // namespace

std::unique_ptr<Provider> makeTrayProvider(const bar::Slot& slot, const Instance& instance)
{
    return std::make_unique<TrayProvider>(slot, instance);
}

} // namespace rmw::barapp

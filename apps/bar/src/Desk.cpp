#include "Desk.hpp"

#include "Backdrop.hpp"
#include "DeskCard.hpp"
#include "Prompt.hpp"

#include "rmw/base/Log.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <utility>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Value;

// UI thread only.
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
bool g_wantsWindow = false;
DeskWindow* g_created = nullptr;
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

slint::Color colorOf(const domain::Color& color)
{
    return slint::Color::from_rgb_uint8(color.r, color.g, color.b);
}

// The size a new one of that kind comes in.
domain::DeskSize firstSize(std::string_view kind) noexcept
{
    constexpr std::array<std::string_view, 4> kSmall = {"water", "moon", "eyes", "system"};
    return std::ranges::find(kSmall, kind) != kSmall.end() ? domain::DeskSize::Small
                                                           : domain::DeskSize::Medium;
}

} // namespace

Desk::Desk(Host host)
    : m_host(std::move(host))
{
    m_glass = Backdrop::instance().subscribe([this] {
        for (const auto& card : m_cards)
        {
            dress(*card);
        }
    });
}

Desk::~Desk()
{
    Backdrop::instance().unsubscribe(m_glass);
    clear();
}

bool Desk::wantsWindow() noexcept
{
    return g_wantsWindow;
}

std::unique_ptr<slint::platform::WindowAdapter> Desk::makeWindow()
{
    auto window = std::make_unique<DeskWindow>();
    g_created = window.get();
    return window;
}

bool Desk::settleAll()
{
    bool there = true;
    for (const auto& card : m_cards)
    {
        there = card->window->settle() && there;
    }
    return there;
}

// Explorer may bring the desktop up between one widget and the next, and leave the first ones under it:
// after a look that had to move any, they are looked at again.
void Desk::settleUntilStill(std::uint64_t turn, int left)
{
    using namespace std::chrono_literals;
    if (settleAll() || left <= 0)
    {
        return;
    }
    slint::Timer::single_shot(120ms, [this, turn, left, alive = std::weak_ptr<int>(m_alive)] {
        if (!alive.expired() && turn == m_settling)
        {
            settleUntilStill(turn, left - 1);
        }
    });
}

void Desk::settle()
{
    using namespace std::chrono_literals;
    constexpr int kLooks = 5;
    settleAll();
    const std::uint64_t turn = ++m_settling;
    for (const auto later : {90ms, 350ms, 1000ms, 2500ms})
    {
        slint::Timer::single_shot(later, [this, turn, alive = std::weak_ptr<int>(m_alive)] {
            if (!alive.expired() && turn == m_settling)
            {
                settleUntilStill(turn, kLooks);
            }
        });
    }
    // With the desktop in front already, Win+D changes what is over what and no window comes forward: nobody is told.
    // While it is there they are looked at now and then (a few questions to Windows), and not a moment longer.
    if (!m_cards.empty() && DeskWindow::desktopInFront() && !m_watch.running())
    {
        m_watch.start(slint::TimerMode::Repeated, 600ms, [this] {
            if (m_cards.empty() || !DeskWindow::desktopInFront())
            {
                m_watch.stop();
                return;
            }
            settleAll();
        });
    }
}

void Desk::clear()
{
    while (!m_cards.empty())
    {
        auto card = std::move(m_cards.back());
        m_cards.pop_back();
        drop(std::move(card));
    }
    m_absent.clear();
}

void Desk::drop(std::unique_ptr<Card> card)
{
    if (card)
    {
        PopupMenu::instance().forget(card.get());
        Prompt::instance().forget(card.get());
        card->feed.reset();
        card->instance->hide();
    }
}

std::string Desk::keyOf(const domain::DeskWidget& widget, std::size_t screen) const
{
    bar::Plan alone;
    alone.widgets.push_back(widget);
    const DeskScreen& at = m_screens[screen];
    return std::format("{}|{}|{}|{}", bar::toJson(alone), at.facts.identityKey, at.scale, m_language);
}

std::size_t Desk::indexOf(const Card* card) const
{
    return static_cast<std::size_t>(std::ranges::find(m_cards, card, &std::unique_ptr<Card>::get) -
                                    m_cards.begin());
}

std::vector<domain::DeskWidget> Desk::widgets() const
{
    std::vector<std::pair<std::size_t, domain::DeskWidget>> all = m_absent;
    for (const auto& card : m_cards)
    {
        all.emplace_back(card->index, card->widget);
    }
    std::ranges::sort(all, {}, &std::pair<std::size_t, domain::DeskWidget>::first);
    std::vector<domain::DeskWidget> out;
    for (auto& [index, widget] : all)
    {
        out.push_back(std::move(widget));
    }
    return out;
}

void Desk::number()
{
    for (std::size_t i = 0; i < m_cards.size(); ++i)
    {
        int before = 0;
        for (std::size_t j = 0; j < i; ++j)
        {
            before += m_cards[j]->widget.kind == m_cards[i]->widget.kind ? 1 : 0;
        }
        m_cards[i]->number = before;
    }
}

void Desk::show(const bar::Plan& plan, std::vector<DeskScreen> screens, bool again)
{
    if (again)
    {
        clear();
    }
    m_screens = std::move(screens);
    m_language = plan.start.language;
    const auto accent = std::ranges::find(plan.palette, "accent", &domain::PaletteEntry::name);
    const auto accentBefore =
        std::exchange(m_accent, accent != plan.palette.end() ? std::optional(accent->color) : std::nullopt);
    m_absent.clear();
    if (m_screens.empty())
    {
        clear();
        return;
    }
    std::vector<domain::MonitorFacts> facts;
    for (const DeskScreen& screen : m_screens)
    {
        facts.push_back(screen.facts);
    }
    std::vector<std::unique_ptr<Card>> old = std::exchange(m_cards, {});
    std::size_t made = 0;
    for (std::size_t index = 0; index < plan.widgets.size(); ++index)
    {
        const domain::DeskWidget& widget = plan.widgets[index];
        // One monitor each: a widget is in one place ("all" is the main one).
        std::size_t screen = 0;
        for (std::size_t i = 0; i < m_screens.size(); ++i)
        {
            screen = m_screens[i].facts.primary ? i : screen;
        }
        if (widget.monitor.kind != domain::MonitorSelector::Kind::All)
        {
            const std::array<domain::MonitorSelector, 1> selector{widget.monitor};
            const auto owners = domain::resolveMonitorRules(selector, facts);
            const auto owner = std::ranges::find(owners, 0);
            if (owner == owners.end())
            {
                m_absent.emplace_back(index, widget); // its monitor is away: so is it
                continue;
            }
            screen = static_cast<std::size_t>(owner - owners.begin());
        }
        const auto before = static_cast<int>(std::ranges::count_if(
            m_cards, [&](const auto& card) { return card->widget.kind == widget.kind; }));
        const std::string key = keyOf(widget, screen);
        const auto same = std::ranges::find_if(old, [&](const auto& card) {
            return card && card->key == key && card->number == before && card->window->hwnd() != nullptr;
        });
        if (same != old.end())
        {
            Card& card = **same;
            card.screen = screen;
            card.index = index;
            // The room may be another now (a bar came, went or moved): it moves along, as it is. Made again,
            // all of them went and came back when the bar alone was switched off.
            const bar::Rect at = bar::deskRect(widget, m_screens[screen].work, m_screens[screen].scale);
            const bool moves = at != card.window->rect() && !card.window->inHand();
            if (moves)
            {
                place(card, at);
            }
            if (moves || accentBefore != m_accent)
            {
                dress(card); // what is behind it now, and the look's accent
            }
            m_cards.push_back(std::move(*same));
            continue;
        }
        if (auto card = make(widget, screen, before))
        {
            card->key = key;
            card->index = index;
            m_cards.push_back(std::move(card));
            ++made;
        }
    }
    const auto gone = std::ranges::count_if(old, [](const auto& card) { return card != nullptr; });
    for (auto& card : old)
    {
        drop(std::move(card));
    }
    if (made > 0 || gone > 0)
    {
        log::info("desk: {} widget(s), {} of them new", m_cards.size(), made);
    }
    settle();
}

std::unique_ptr<Desk::Card> Desk::make(const domain::DeskWidget& widget, std::size_t screen, int number)
{
    auto card = std::make_unique<Card>();
    card->widget = widget;
    card->screen = screen;
    card->number = number;
    g_wantsWindow = true;
    g_created = nullptr;
    card->instance = makeUi("desk");
    g_wantsWindow = false;
    card->window = std::exchange(g_created, nullptr);
    if (card->window == nullptr)
    {
        return nullptr;
    }
    useBarFont(card->window->window());
    Card* const self = card.get();
    card->window->setEvents({
        .moving =
            [this, self](const bar::Rect& rect) {
                const bar::Rect to = moving(*self, rect);
                self->instance->set_property("card-x", Value((to.left + to.right) / 2.0));
                self->instance->set_property("card-y", Value((to.top + to.bottom) / 2.0));
                return to;
            },
        .moved = [this, self](const bar::Rect& rect) { moved(*self, rect); },
        .held = [self](bool held) { self->instance->set_property("held", Value(held)); },
        .touched =
            [self](unsigned edges) {
                self->instance->set_property("edges", Value(static_cast<double>(edges)));
            },
        .stretching = [this, self](const bar::Rect& from, unsigned edges, std::int32_t dx,
                                   std::int32_t dy) { stretching(*self, from, edges, dx, dy); },
        .stretched = [this, self] { stretched(*self); },
        .classic = [this, self] { resize(*self, self->before.value_or(self->widget.size)); },
        .keeps =
            [self] {
                const auto keeps = self->instance->get_property("keeps");
                return keeps && keeps->to_bool().value_or(false);
            },
        .context = [this, self] { menu(*self); },
        .lost = {},
    });
    const Ui& instance = card->instance;
    setKind(instance, widget);
    card->window->setScrolls(bar::deskIsList(widget.kind));
    instance->set_callback("act", [self](std::span<const Value> arguments) {
        const auto what = arguments.empty() ? std::nullopt : arguments[0].to_string();
        if (what && self->feed)
        {
            self->feed->act(std::string_view(*what));
        }
        return Value();
    });
    instance->set_callback("toggle", [self](std::span<const Value> arguments) {
        const auto index = arguments.empty() ? std::nullopt : arguments[0].to_number();
        if (index && self->feed)
        {
            self->feed->toggle(static_cast<int>(*index));
        }
        return Value();
    });
    instance->show(); // prepared: showUp() brings it in
    place(*card, bar::deskRect(widget, m_screens[screen].work, m_screens[screen].scale));
    domain::DeskWidget laid = widget;
    laid.size = card->fit.layout;
    card->feed = makeDeskFeed(
        {.widget = std::move(laid),
         .extent = card->extent,
         .number = number,
         .instance = instance,
         .scale = card->window->drawnScale(),
         .edit = [this, self](const std::function<void(domain::DeskWidget&)>& how) { change(*self, how); },
         .ask = [this, self](int what) { ask(*self, what); }});
    dress(*card);
    card->window->showUp(true);
    return card;
}

void Desk::place(Card& card, const bar::Rect& rect, bool rests)
{
    const DeskScreen& screen = m_screens[card.screen];
    const bar::DeskExtent extent{std::round(rect.width() / screen.scale),
                                 std::round(rect.height() / screen.scale)};
    const bool other = extent != card.extent;
    if (other)
    {
        card.extent = extent;
        card.fit = bar::deskFit(card.widget.kind, extent);
        setFit(card.instance, card.fit);
    }
    const std::weak_ptr<BuiltUi> weak = card.instance;
    card.window->placeAt(
        rect, screen.scale, kCardRadius, card.widget.style == domain::DeskStyle::Clear, card.fit.zoom,
        [weak](bool white) {
            if (auto strong = weak.lock())
            {
                strong->set_property("matte",
                                     Value(slint::Brush(white ? slint::Color::from_rgb_uint8(255, 255, 255)
                                                              : slint::Color::from_rgb_uint8(0, 0, 0))));
            }
        });
    card.instance->set_property("card-x", Value((rect.left + rect.right) / 2.0));
    card.instance->set_property("card-y", Value((rect.top + rect.bottom) / 2.0));
    if (card.feed)
    {
        card.feed->resize(extent, card.fit.layout, card.window->drawnScale(), rests);
    }
}

void Desk::glaze(Card& card, bool rests)
{
    if (!card.finish)
    {
        return;
    }
    const bar::Rect& rect = card.window->rect();
    // In the hand it is made for every frame, and has no more pixels than there is time for.
    constexpr double kInAFrame = 300'000.0;
    const double whole = card.window->density() / card.window->scale();
    const double drawn =
        rests ? whole
              : std::min(1.0, std::sqrt(kInAFrame / (static_cast<double>(rect.width()) * rect.height())));
    Finish finish = *card.finish;
    finish.radius *= drawn / whole;
    finish.scale *= drawn / whole;
    const slint::Image ground =
        Backdrop::instance().ground(rect, static_cast<int>(std::lround(rect.width() * drawn)),
                                    static_cast<int>(std::lround(rect.height() * drawn)), finish);
    card.instance->set_property("ground", Value(ground));
}

void Desk::dress(Card& card)
{
    const domain::Color behind =
        Backdrop::instance().colorBehind(card.window->rect()).value_or(domain::Color{0x2A, 0x2C, 0x38, 255});
    const CardColors colors = cardColors(card.widget, behind, m_accent, card.window->density());
    card.finish = colors.finish;
    setColors(card.instance, colors);
    // Its menu and its form: the same colors, on a ground that nothing shows through.
    card.look.tint =
        colorOf(card.finish && showsThrough(card.finish->material) ? blend(colors.ground, colors.tint, 0.6)
                                                                   : colors.ground);
    card.look.foreground = colorOf(colors.ink);
    card.look.accent = colorOf(colors.accent);
    card.look.radius = 14.0;
    glaze(card);
    if (card.feed)
    {
        card.feed->dressed(colors.ink, colors.accent);
    }
}

std::size_t Desk::screenAt(const bar::Rect& rect) const
{
    const std::int32_t x = (rect.left + rect.right) / 2;
    const std::int32_t y = (rect.top + rect.bottom) / 2;
    for (std::size_t i = 0; i < m_screens.size(); ++i)
    {
        const auto& at = m_screens[i].facts;
        if (x >= at.left && x < at.right && y >= at.top && y < at.bottom)
        {
            return i;
        }
    }
    return 0;
}

std::vector<bar::Rect> Desk::othersThan(const Card* card) const
{
    std::vector<bar::Rect> out;
    for (const auto& other : m_cards)
    {
        if (other.get() != card)
        {
            out.push_back(other->window->rect());
        }
    }
    return out;
}

bar::Rect Desk::moving(const Card& card, const bar::Rect& rect) const
{
    const DeskScreen& screen = m_screens[screenAt(rect)];
    const auto others = othersThan(&card);
    return bar::snapped(rect, others, screen.work, screen.scale);
}

void Desk::moved(Card& card, const bar::Rect& rect)
{
    const std::size_t screen = screenAt(rect);
    const bool sameScale = m_screens[screen].scale == m_screens[card.screen].scale;
    card.screen = screen;
    const auto& facts = m_screens[screen].facts;
    const bar::DeskPlace at = bar::deskPlaceOf(rect, m_screens[screen].work, m_screens[screen].scale);
    change(card, [&](domain::DeskWidget& widget) {
        widget.monitor =
            facts.primary ? domain::MonitorSelector{domain::MonitorSelector::Kind::Primary, {}}
                          : domain::MonitorSelector{domain::MonitorSelector::Kind::Edid, facts.identityKey};
        widget.anchor = at.anchor;
        widget.x = at.x;
        widget.y = at.y;
    });
    if (!sameScale)
    {
        // On a monitor of another scale everything in it has other sizes: made again, once its window is done
        // telling us it was let go of.
        slint::invoke_from_event_loop([this, alive = std::weak_ptr<int>(m_alive), raw = &card] {
            if (!alive.expired())
            {
                if (const std::size_t at = indexOf(raw); at < m_cards.size())
                {
                    remake(*m_cards[at]);
                }
            }
        });
        return;
    }
    place(card, bar::deskRect(card.widget, m_screens[screen].work, m_screens[screen].scale));
    dress(card);
}

void Desk::stretching(Card& card, const bar::Rect& from, unsigned edges, std::int32_t dx, std::int32_t dy)
{
    const DeskScreen& screen = m_screens[card.screen];
    const auto others = othersThan(&card);
    const bar::Rect to =
        bar::stretched(from, edges, dx, dy, card.widget.kind, others, screen.work, screen.scale);
    if (to != card.window->rect())
    {
        place(card, to, false);
        glaze(card, false);
    }
}

void Desk::stretched(Card& card)
{
    const DeskScreen& screen = m_screens[card.screen];
    const bar::Rect rect = card.window->rect();
    const bar::DeskPlace at = bar::deskPlaceOf(rect, screen.work, screen.scale);
    if (!card.widget.width && !card.widget.height)
    {
        card.before = card.widget.size;
    }
    change(card, [&](domain::DeskWidget& widget) {
        widget.anchor = at.anchor;
        widget.x = at.x;
        widget.y = at.y;
        bar::setDeskExtent(widget, rect, screen.scale);
    });
    place(card, bar::deskRect(card.widget, screen.work, screen.scale));
    dress(card);
    log::info("desk: the {} is {}x{} now", card.widget.kind, card.extent.width, card.extent.height);
}

void Desk::resize(Card& card, domain::DeskSize size)
{
    if (size == card.widget.size && !card.widget.width && !card.widget.height)
    {
        return;
    }
    change(card, [&](domain::DeskWidget& widget) {
        widget.size = size;
        widget.width.reset();
        widget.height.reset();
    });
    const DeskScreen& screen = m_screens[card.screen];
    place(card, bar::deskRect(card.widget, screen.work, screen.scale));
    dress(card);
}

void Desk::change(Card& card, const std::function<void(domain::DeskWidget&)>& how)
{
    auto before = widgets();
    how(card.widget);
    card.key = keyOf(card.widget, card.screen);
    if (m_host.edit)
    {
        // The same change, on the rice's own: its colors may be names of its palette.
        const domain::DeskWidget now = card.widget;
        m_host.edit(std::move(before), [index = card.index, now](std::vector<domain::DeskWidget>& theirs) {
            if (index < theirs.size() && theirs[index].kind == now.kind)
            {
                domain::DeskWidget& widget = theirs[index];
                widget.monitor = now.monitor;
                widget.anchor = now.anchor;
                widget.x = now.x;
                widget.y = now.y;
                widget.size = now.size;
                widget.width = now.width;
                widget.height = now.height;
                widget.style = now.style;
                widget.settings = now.settings;
            }
        });
    }
}

void Desk::remake(Card& card)
{
    const std::size_t at = indexOf(&card);
    auto fresh = make(card.widget, card.screen, card.number);
    if (!fresh || at >= m_cards.size())
    {
        return;
    }
    fresh->key = card.key;
    fresh->index = card.index;
    drop(std::exchange(m_cards[at], std::move(fresh)));
}

void Desk::remove(Card& card)
{
    const std::size_t at = indexOf(&card);
    if (at >= m_cards.size())
    {
        return;
    }
    const std::size_t index = card.index;
    if (m_host.edit)
    {
        m_host.edit(widgets(), [index, kind = card.widget.kind](std::vector<domain::DeskWidget>& theirs) {
            if (index < theirs.size() && theirs[index].kind == kind)
            {
                theirs.erase(theirs.begin() + static_cast<std::ptrdiff_t>(index));
            }
        });
    }
    auto old = std::move(m_cards[at]);
    m_cards.erase(m_cards.begin() + static_cast<std::ptrdiff_t>(at));
    drop(std::move(old));
    for (const auto& other : m_cards)
    {
        other->index -= other->index > index ? 1 : 0;
    }
    for (auto& [absent, widget] : m_absent)
    {
        absent -= absent > index ? 1 : 0;
    }
    number();
}

void Desk::add(std::string_view kind)
{
    if (m_screens.empty() ||
        std::ranges::find(domain::deskWidgetKinds(), kind) == domain::deskWidgetKinds().end())
    {
        return;
    }
    std::size_t screen = 0;
    for (std::size_t i = 0; i < m_screens.size(); ++i)
    {
        screen = m_screens[i].facts.primary ? i : screen;
    }
    domain::DeskWidget widget;
    widget.kind = std::string(kind);
    widget.size = firstSize(kind);
    // As the others look.
    if (!m_cards.empty())
    {
        const domain::DeskWidget& like = m_cards.back()->widget;
        widget.style = like.style;
        widget.tint = like.tint;
        widget.foreground = like.foreground;
        widget.accent = like.accent;
    }
    const DeskScreen& at = m_screens[screen];
    const bar::DeskPlace place = bar::deskPlaceOf(
        bar::freeDeskRect(widget.size, othersThan(nullptr), at.work, at.scale), at.work, at.scale);
    widget.anchor = place.anchor;
    widget.x = place.x;
    widget.y = place.y;
    auto before = widgets();
    const auto alike = static_cast<int>(
        std::ranges::count_if(m_cards, [&](const auto& card) { return card->widget.kind == widget.kind; }));
    auto card = make(widget, screen, alike);
    if (!card)
    {
        return;
    }
    card->key = keyOf(widget, screen);
    card->index = before.size();
    m_cards.push_back(std::move(card));
    if (m_host.edit)
    {
        m_host.edit(std::move(before),
                    [widget](std::vector<domain::DeskWidget>& theirs) { theirs.push_back(widget); });
    }
    log::info("desk: a {} was added", kind);
}

void Desk::menu(Card& card)
{
    const bool pt = portuguese();
    using domain::DeskSize;
    using domain::DeskStyle;
    std::vector<PopupRow> rows = {{.label = std::string(deskName(card.widget.kind, pt)),
                                   .icon = deskIcon(card.widget.kind),
                                   .heading = true}};
    if (card.feed)
    {
        auto own = card.feed->rows();
        if (!own.empty())
        {
            for (PopupRow& row : own)
            {
                if (!row.id.empty())
                {
                    row.id = "own:" + row.id;
                }
                rows.push_back(std::move(row));
            }
            rows.emplace_back();
        }
    }
    const auto size = [&](const char* id, const char* label, DeskSize which) {
        rows.push_back({.id = id,
                        .label = label,
                        .icon = "corner",
                        .checked = card.widget.size == which && !card.widget.width && !card.widget.height});
    };
    size("size:small", pt ? "Pequeno" : "Small", DeskSize::Small);
    size("size:medium", pt ? "M\u00E9dio" : "Medium", DeskSize::Medium);
    size("size:large", pt ? "Grande" : "Large", DeskSize::Large);
    rows.emplace_back();
    const auto style = [&](const char* id, const char* label, DeskStyle which) {
        rows.push_back({.id = id, .label = label, .icon = "drophalf", .checked = card.widget.style == which});
    };
    style("style:glass", pt ? "Vidro" : "Glass", DeskStyle::Glass);
    style("style:crystal", pt ? "Cristal" : "Crystal", DeskStyle::Crystal);
    style("style:smoke", pt ? "Fum\u00EA" : "Smoke", DeskStyle::Smoke);
    style("style:metal", "Metal", DeskStyle::Metal);
    style("style:pearl", pt ? "P\u00E9rola" : "Pearl", DeskStyle::Pearl);
    style("style:aero", "Aero", DeskStyle::Aero);
    style("style:solid", pt ? "Cor cheia" : "Solid", DeskStyle::Solid);
    // Photos without a card are prints on the desktop.
    style("style:clear",
          card.widget.kind == "photos" ? "Polaroid"
          : pt                         ? "Sem fundo"
                                       : "No ground",
          DeskStyle::Clear);
    rows.emplace_back();
    rows.push_back(
        {.id = "more", .label = pt ? "Adicionar outro widget" : "Add another widget", .icon = "plus"});
    rows.push_back({.id = "remove", .label = pt ? "Tirar daqui" : "Remove", .icon = "trash", .danger = true});
    PanelLook look = card.look;
    const PanelAnchor anchor = anchorAtMouse(look.edge);
    PopupMenu::instance().show(
        look, anchor, nullptr, std::move(rows), [this, raw = &card](std::string_view id) { chosen(raw, id); },
        &card);
}

void Desk::chosen(const Card* raw, std::string_view id)
{
    const std::size_t at = indexOf(raw);
    if (at >= m_cards.size())
    {
        return; // gone meanwhile
    }
    Card& card = *m_cards[at];
    if (id.starts_with("own:"))
    {
        if (card.feed)
        {
            card.feed->chosen(id.substr(4));
        }
    }
    else if (id.starts_with("size:"))
    {
        if (const auto size = domain::deskSizeFromName(id.substr(5)); size)
        {
            resize(card, *size);
        }
    }
    else if (id.starts_with("style:"))
    {
        if (const auto style = domain::deskStyleFromName(id.substr(6)); style && *style != card.widget.style)
        {
            change(card, [&](domain::DeskWidget& widget) { widget.style = *style; });
            remake(card);
        }
    }
    else if (id == "more")
    {
        if (m_host.addMore)
        {
            m_host.addMore();
        }
    }
    else if (id == "remove")
    {
        remove(card);
    }
}

void Desk::ask(Card& card, int what)
{
    if (!card.feed)
    {
        return;
    }
    DeskForm form = card.feed->form(what);
    if (!form.accept)
    {
        return;
    }
    const DeskScreen& screen = m_screens[card.screen];
    PanelAnchor beside;
    beside.bar = card.window->rect();
    beside.work = screen.work;
    beside.scale = screen.scale;
    beside.x = (beside.bar.left + beside.bar.right) / 2;
    beside.y = (beside.bar.top + beside.bar.bottom) / 2;
    PanelLook look = card.look;
    look.edge = beside.y > (beside.work.top + beside.work.bottom) / 2 ? domain::BarPosition::Bottom
                                                                      : domain::BarPosition::Top;
    Prompt::Ask question;
    question.heading = std::move(form.heading);
    question.icon = form.icon;
    question.label1 = std::move(form.label1);
    question.placeholder1 = std::move(form.placeholder1);
    question.value1 = std::move(form.value1);
    question.label2 = std::move(form.label2);
    question.placeholder2 = std::move(form.placeholder2);
    question.value2 = std::move(form.value2);
    question.accept = std::move(form.accept);
    question.choose = std::move(form.choose);
    Prompt::instance().open(look, beside, std::move(question), &card);
}

} // namespace rmw::barapp

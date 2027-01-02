#include "Customizer.hpp"

#include "Backdrop.hpp"
#include "DeskFeeds.hpp"
#include "DockWidget.hpp"
#include "Glass.hpp"
#include "Offscreen.hpp"
#include "Pet.hpp"
#include "PetFriend.hpp"
#include "PopupMenu.hpp"

#include "rmw/base/Limits.hpp"
#include "rmw/base/Log.hpp"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <iterator>
#include <ranges>
#include <utility>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Struct;
using slint::interpreter::Value;

constexpr double kGap = 12.0; // from the bar, logical pixels
constexpr double kRadius = 22.0;
constexpr double kEdgeReach = 7.0;  // of the bar's inner edge
constexpr double kEndReach = 9.0;   // of its two ends
constexpr double kHandRoom = 16.0;  // more at each end of one that is as long as its pieces: to carry it by
constexpr double kFarthest = 40.0;  // from the screen's edge, carried a little away from it
constexpr double kDockGap = 6.0;    // between two apps of a dock (RmwDock)
constexpr double kPullOut = 34.0;   // away from the bar, a widget is out of it
constexpr double kCarry = 48.0;     // and the bar itself is on its way elsewhere
constexpr double kNewPiece = 46.0;  // how long one from the panel is taken to be
constexpr double kShortest = 160.0; // a bar that is as long as what it shows, with nothing on it
constexpr double kThinnest = 28.0;
constexpr double kThickest = 84.0;
constexpr double kRoundest = 32.0;
constexpr double kWidest = 28.0; // margin
constexpr std::size_t kMaxUndo = 60;

struct Kind
{
    std::string_view id, icon, pt, en;
};

constexpr std::array<Kind, 16> kKinds = {{{"start", "eye", "Iniciar", "Start"},
                                          {"dock", "layers", "Apps", "Apps"},
                                          {"windows", "window", "Janelas", "Windows"},
                                          {"clock", "clock", "Hora", "Clock"},
                                          {"tray", "up", "Bandeja", "Tray"},
                                          {"volume", "volume", "Volume", "Volume"},
                                          {"network", "wifi", "Rede", "Network"},
                                          {"battery", "battery", "Bateria", "Battery"},
                                          {"media", "music", "M\u00FAsica", "Music"},
                                          {"desktops", "grip", "\u00C1reas", "Desktops"},
                                          {"cpu", "cpu", "Processador", "Processor"},
                                          {"memory", "memory", "Mem\u00F3ria", "Memory"},
                                          {"notifications", "bell", "Avisos", "Alerts"},
                                          {"separator", "line", "Linha", "Line"},
                                          {"spacer", "space", "Espa\u00E7o", "Space"},
                                          {"text", "text", "Texto", "Text"}}};
// The ones the panel offers: two rows of seven.
constexpr std::size_t kOffered = 15;

const Kind* kindOf(std::string_view id) noexcept
{
    const auto known = std::ranges::find(kKinds, id, &Kind::id);
    return known != kKinds.end() ? &*known : nullptr;
}

std::string nameOf(std::string_view id)
{
    const Kind* kind = kindOf(id);
    return kind == nullptr ? std::string(id.substr(id.rfind('.') + 1))
                           : std::string(portuguese() ? kind->pt : kind->en);
}

Value text(std::string_view words)
{
    return Value(slint::SharedString(words));
}

Value modelOf(std::vector<Value> rows)
{
    return Value(
        std::shared_ptr<slint::Model<Value>>(std::make_shared<slint::VectorModel<Value>>(std::move(rows))));
}

Value pieceValue(std::string_view id, std::string_view name, std::string_view icon, bool there)
{
    return Value(
        Struct{{"id", text(id)}, {"name", text(name)}, {"icon", text(icon)}, {"there", Value(there)}});
}

slint::Color colorOf(const domain::Color& color)
{
    return slint::Color::from_rgb_uint8(color.r, color.g, color.b);
}

std::string_view edgeName(domain::BarPosition edge) noexcept
{
    return domain::toString(edge);
}

double numberOf(const Instance& instance, const std::string& property)
{
    const auto value = instance->get_property(property);
    return value ? value->to_number().value_or(0.0) : 0.0;
}

std::vector<domain::BarItem>& zoneOf(domain::BarConfig& bar, std::size_t zone)
{
    return zone == 0 ? bar.left : zone == 1 ? bar.center : bar.right;
}

const std::vector<domain::BarItem>& zoneOf(const domain::BarConfig& bar, std::size_t zone)
{
    return zone == 0 ? bar.left : zone == 1 ? bar.center : bar.right;
}

const domain::Color* fixedColor(const std::optional<domain::ColorRef>& ref)
{
    return ref ? std::get_if<domain::Color>(&ref->value) : nullptr;
}

// The words of the panel, in the app's language.
Value wordsValue(bool pt)
{
    const auto say = [pt](std::string_view ours, std::string_view english) {
        return text(pt ? ours : english);
    };
    return Value(Struct{
        {"done", say("Pronto", "Done")},
        {"undo", say("Desfazer", "Undo")},
        {"pieces", say("Pe\u00E7as", "Pieces")},
        {"style", say("Estilo", "Style")},
        {"colors", say("Cores", "Colors")},
        {"place", say("Lugar", "Place")},
        {"desk", say("\u00C1rea de trabalho", "Desktop")},
        {"friends", say("Pet e ilha", "Pet and island")},
        {"pieces-hint", say("Arraste pe\u00E7as e \u00EDcones; puxe as pontas para esticar a barra.",
                            "Drag pieces and icons; pull the bar's ends to stretch it.")},
        {"desk-hint", say("Um clique p\u00F5e o widget na tela. Depois \u00E9 s\u00F3 arrastar.",
                          "A click puts it on the screen. Then drag it wherever you like.")},
        {"thickness", say("Tamanho", "Size")},
        {"corners", say("Cantos", "Corners")},
        {"margin", say("Espa\u00E7o em volta", "Space around")},
        {"clear", say("Transpar\u00EAncia", "See-through")},
        {"ground", say("Fundo da barra", "The bar's color")},
        {"letters", say("Letras e \u00EDcones", "Text and icons")},
        {"line-icons", say("\u00CDcones desenhados", "Drawn icons")},
        {"line-icons-note", say("Todos na cor da barra", "All in the bar's color")},
        {"names", say("Nome do app na frente", "The app's name")},
        {"names-note", say("Ao lado do \u00EDcone dele", "Beside the icon in front")},
        {"reserve", say("Janelas param na barra", "Windows stop at the bar")},
        {"reserve-note", say("Maximizadas, n\u00E3o passam por baixo", "Maximized, they do not go under it")},
        {"hide", say("Esconder sozinha", "Hide by itself")},
        {"hide-note", say("Volta quando o mouse chega na borda", "Back when the mouse reaches the edge")},
        {"fit", say("S\u00F3 do tamanho dela", "Only as long as it needs")},
        {"fit-note", say("Em vez de ir de ponta a ponta", "Instead of from end to end")},
        {"pet", say("Pet", "Pet")},
        {"no-pet", say("Nenhum", "None")},
        {"island", say("Ilha no topo da tela", "Island at the top of the screen")},
        {"island-note",
         say("M\u00FAsica, volume e tarefas sob o mouse", "Music, volume and tasks under the mouse")},
        {"cats", say("Gatos", "Cats")},
        {"simple", say("Gatos simples", "Simple cats")},
        {"creatures", say("Bichinhos", "Creatures")},
        {"pet-size", say("Tamanho do pet", "The pet's size")}});
}

} // namespace

Customizer::Customizer(Host host)
    : m_host(std::move(host))
{
}

Customizer::~Customizer()
{
    m_host.closed = {};
    close();
    if (m_instance)
    {
        m_instance->hide();
    }
}

bool Customizer::ensure()
{
    if (m_instance)
    {
        return true;
    }
    Menu made = makeMenu("customize");
    if (made.window == nullptr)
    {
        return false;
    }
    m_instance = std::move(made.instance);
    m_window = made.window;
    m_window->setStaysOverOurs(true); // the bar is what it works on: a press on it does not close it
    m_window->setOnHidden([this] {
        // Not inside whatever closed it: the bar is made again when it is let go of.
        slint::invoke_from_event_loop([this, alive = std::weak_ptr<int>(m_alive)] {
            if (!alive.expired() && !m_window->shown()) // opened again meanwhile
            {
                close();
            }
        });
    });
    const Ui& instance = m_instance;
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
    on("done", [this](auto) { m_window->hide(); });
    on("undo", [this](auto) { undo(); });
    on("piece", [this, word](auto arguments) { add(word(arguments, 0)); });
    on("piece-dragged", [this, word](auto arguments) {
        POINT at{};
        GetCursorPos(&at);
        if (m_hold != Hold::Piece)
        {
            const std::string id = word(arguments, 0);
            const Kind* kind = kindOf(id);
            Piece piece;
            piece.item.id = id;
            piece.rest = id == "dock"; // the open apps
            piece.length = kNewPiece;
            piece.icon = kind != nullptr ? kind->icon : std::string_view("window");
            lift(std::move(piece), at.x, at.y);
        }
        drag(at.x, at.y);
    });
    on("piece-dropped", [this](auto) {
        POINT at{};
        GetCursorPos(&at);
        drop(at.x, at.y);
    });
    on("desk-piece", [this, word](auto arguments) {
        if (m_host.addToDesk)
        {
            m_host.addToDesk(word(arguments, 0));
            tell();
        }
    });
    on("style", [this, word](auto arguments) {
        for (const auto style : {domain::BarStyle::Windows, domain::BarStyle::Dock, domain::BarStyle::Island,
                                 domain::BarStyle::Status, domain::BarStyle::Side})
        {
            if (domain::toString(style) == word(arguments, 0) && m_target)
            {
                m_undo.push_back(m_target->config);
                m_host.wearStyle(style);
            }
        }
    });
    on("slide", [this, word](auto arguments) {
        const auto value = arguments.size() > 1 ? arguments[1].to_number() : std::nullopt;
        if (value)
        {
            slide(word(arguments, 0), *value);
        }
    });
    on("slid", [this](auto) {
        if (std::exchange(m_sliding, false) && m_target)
        {
            // What "undo" goes back to was kept when the slider was taken.
            const domain::BarConfig config = m_target->config;
            m_host.keep(config, {"thickness", "radius", "margin", "background"});
            m_host.show(config);
        }
    });
    on("paint", [this, word](auto arguments) { paint(word(arguments, 0), word(arguments, 1)); });
    on("flip", [this, word](auto arguments) { flip(word(arguments, 0)); });
    on("move", [this, word](auto arguments) {
        for (const auto edge : {domain::BarPosition::Top, domain::BarPosition::Bottom,
                                domain::BarPosition::Left, domain::BarPosition::Right})
        {
            if (edgeName(edge) == word(arguments, 0))
            {
                moveTo(edge);
                return;
            }
        }
    });
    on("pet", [this, word](auto arguments) {
        const std::string id = word(arguments, 0);
        std::optional<domain::PetConfig> pet;
        if (!id.empty())
        {
            pet = m_host.plan().pet.value_or(domain::PetConfig{});
            const auto colon = id.find(':');
            pet->kind = id.substr(0, colon);
            pet->coat = colon == std::string::npos ? std::string() : id.substr(colon + 1);
        }
        m_host.pet(std::move(pet));
        tell();
    });
    instance->show(); // prepared, not shown
    return true;
}

void Customizer::open(Tab tab)
{
    if (!ensure())
    {
        return;
    }
    const bool opening = !std::exchange(m_open, true);
    if (opening)
    {
        m_undo.clear();
        docksTogether(true);
        takeUp();
        picture();
        // The colors of the wallpaper come a moment later the first time.
        m_colors = Backdrop::instance().subscribe([this] {
            if (m_open && !m_sliding)
            {
                tell();
            }
        });
    }
    const bool bar = m_target.has_value();
    const Ui& instance = m_instance;
    instance->set_property(
        "tab", Value(static_cast<double>(static_cast<int>(!bar && tab < Tab::Desk ? Tab::Desk : tab))));
    instance->set_property("words", wordsValue(portuguese()));
    tell();
    if (opening || !m_window->shown())
    {
        placePanel(true);
        log::info("customize: open");
    }
}

void Customizer::placePanel(bool opening)
{
    const Ui& instance = m_instance;
    PanelAnchor anchor;
    void* bar = nullptr;
    if (m_target)
    {
        m_look = lookOf(*m_target->instance);
        bar = m_target->window->hwnd();
        anchor = anchorOf(bar);
        anchor.bar = m_target->window->rect(); // where it goes, not where it slides
    }
    else
    {
        m_look = m_host.look();
        anchor = anchorAtMouse(m_look.edge);
        m_look.edge = domain::BarPosition::Bottom;
        anchor.bar = {anchor.work.left, anchor.work.bottom, anchor.work.right, anchor.work.bottom};
    }
    wear(*instance, m_look, kRadius);
    const domain::Color on = inkOver({m_look.accent.red(), m_look.accent.green(), m_look.accent.blue(), 255});
    instance->set_property("on", Value(slint::Brush(colorOf(on))));
    MenuPlace place;
    place.scale = anchor.scale;
    place.from = m_look.edge;
    place.radius = kRadius;
    place.rect =
        panelRect(m_look.edge, anchor.bar, anchor.work, (anchor.bar.left + anchor.bar.right) / 2,
                  (anchor.bar.top + anchor.bar.bottom) / 2, pixelsOf(*instance, "want-width", anchor.scale),
                  pixelsOf(*instance, "want-height", anchor.scale),
                  static_cast<std::int32_t>(std::lround(kGap * anchor.scale)));
    if (opening)
    {
        m_window->showAt(place, bar);
    }
    else
    {
        m_window->attachTo(bar);
        m_window->moveTo(place.rect);
    }
}

void Customizer::close()
{
    if (!std::exchange(m_open, false))
    {
        return;
    }
    if (m_window != nullptr)
    {
        m_window->hide();
    }
    PopupMenu::instance().forget(this);
    Backdrop::instance().unsubscribe(m_colors);
    m_retake.stop();
    m_held.reset();
    m_gap.reset();
    m_hold = Hold::Nothing;
    m_ghost.reset();
    m_hint.reset();
    docksTogether(false);
    letGo();
    m_target.reset();
    m_undo.clear();
    log::info("customize: closed");
    if (m_host.closed)
    {
        m_host.closed();
    }
}

void Customizer::barChanged()
{
    if (!m_open || m_hold != Hold::Nothing || m_sliding)
    {
        return;
    }
    const auto now = m_host.target();
    if (now && m_target && now->window == m_target->window)
    {
        // The bar that was there stays; with its apps in another order, its pieces too.
        const auto same = [&](std::size_t zone) {
            return std::ranges::equal(zoneOf(std::as_const(now->config), zone),
                                      zoneOf(std::as_const(m_target->config), zone),
                                      [](const domain::BarItem& a, const domain::BarItem& b) {
                                          return a.id == b.id && a.config == b.config;
                                      });
        };
        if (same(0) && same(1) && same(2))
        {
            m_target->config = now->config;
            tell();
            return;
        }
        takeUp();
    }
    else
    {
        takeUp();
    }
    if (m_target)
    {
        m_target->window->settleLength(); // as long as the one that was there
        placePanel(false);                // the bar may be somewhere else now, or thicker
    }
    tell();
    // The new bar's widgets take their pictures once they have everything they show.
    m_retake.start(slint::TimerMode::SingleShot, std::chrono::milliseconds(450), [this] {
        if (m_open && m_hold == Hold::Nothing && !m_pressed && !m_sliding)
        {
            picture();
        }
    });
}

// ---- the bar in the hand
// -----------------------------------------------------------------------------------

void Customizer::takeUp()
{
    letGo();
    m_target = m_host.target();
    if (!m_target)
    {
        return;
    }
    // Its widgets, with the pictures they have from the bar before.
    std::vector<Piece> known;
    for (auto& zone : m_zones)
    {
        std::ranges::move(zone, std::back_inserter(known));
        zone.clear();
    }
    const Instance& instance = m_target->instance;
    BarWindow& window = *m_target->window;
    const bool flat = bar::isHorizontal(m_target->config.position);
    const double tile = std::clamp(
        ((flat ? window.rect().height() : window.rect().width()) / window.scale()) - 10.0, 20.0, 40.0);
    const bar::Tiles tiles = bar::tilesOf(m_target->config);
    for (std::size_t zone = 0; zone < m_zones.size(); ++zone)
    {
        // Which widget of the bar each tile is, or is a part of.
        const auto& items = zoneOf(std::as_const(m_target->config), zone);
        std::size_t widget = 0;
        std::optional<std::size_t> dock;
        for (const bar::Tile& one : tiles[zone])
        {
            if (one.item.id != "dock" || dock != one.dock)
            {
                const auto bare = [](const domain::BarItem& item) {
                    domain::BarConfig alone;
                    alone.center = {item};
                    return bar::tilesOf(alone)[1].empty(); // a dock of its own app, unpinned since
                };
                while (widget < items.size() && (items[widget].id != one.item.id || bare(items[widget])))
                {
                    ++widget;
                }
                dock = one.item.id == "dock" ? std::optional(one.dock) : std::nullopt;
                ++widget;
            }
            Piece piece;
            static_cast<bar::Tile&>(piece) = one;
            if (widget > 0 && widget - 1 < m_target->slots[zone].size())
            {
                piece.prefix = m_target->slots[zone][widget - 1];
            }
            piece.length = tile * 0.9; // its icon stands for it until its picture is taken
            const Kind* kind = kindOf(one.item.id);
            piece.icon = !one.app.empty() || kind == nullptr ? std::string_view("window") : kind->icon;
            const auto same =
                std::ranges::find_if(known, [&](const Piece& other) { return samePiece(other, piece); });
            if (same != known.end())
            {
                piece.length = same->length;
                piece.picture = same->picture;
                piece.pixels = std::move(same->pixels);
                known.erase(same);
            }
            m_zones[zone].push_back(std::move(piece));
        }
    }
    m_strip = std::make_shared<slint::VectorModel<Value>>();
    m_hot = -1;
    m_grip = -1;
    lay(false);
    instance->set_property("edit-items", Value(std::shared_ptr<slint::Model<Value>>(m_strip)));
    instance->set_property("edit-hot", Value(-1.0));
    instance->set_property("edit-grip", Value(-1.0));
    instance->set_property("editing", Value(true));
    window.setPointerTaker([this](const BarWindow::Pointer& pointer) { onBar(pointer); });
}

void Customizer::picture()
{
    if (!m_target)
    {
        return;
    }
    const Instance& instance = m_target->instance;
    BarWindow& window = *m_target->window;
    // The bar as it is when nobody edits it, with nothing behind its widgets.
    const BarPicture whole = window.pictureOf([&](bool bare) {
        instance->set_property("editing", Value(!bare));
        instance->set_property("bar-bare", Value(bare));
    });
    const bool flat = bar::isHorizontal(m_target->config.position);
    const double scale = window.scale();
    const int factor = std::max(1, static_cast<int>(std::lround(window.window().scale_factor() / scale)));
    const double tile =
        std::clamp(((flat ? window.rect().height() : window.rect().width()) / scale) - 10.0, 20.0, 40.0);
    for (std::size_t zone = 0; zone < m_zones.size(); ++zone)
    {
        for (std::size_t i = 0; i < m_zones[zone].size(); ++i)
        {
            Piece& piece = m_zones[zone][i];
            const std::string& prefix = piece.prefix;
            double at = prefix.empty() ? 0.0 : numberOf(instance, prefix + "-at");
            double length = prefix.empty() ? 0.0 : numberOf(instance, prefix + "-long");
            if (piece.item.id == "dock" && length >= 3.0)
            {
                // Its part of the dock: every app a square, the one in front with its name beside it.
                const DockShows shows = dockShows(instance, prefix);
                const std::size_t count = shows.pinned.size() + shows.others;
                const double side = numberOf(instance, "bar-size");
                const double step = side + kDockGap;
                const double name =
                    shows.current >= 0
                        ? std::max(0.0, length - ((static_cast<double>(count) * step) - kDockGap))
                        : 0.0;
                const auto startOf = [&](std::size_t app) {
                    return (static_cast<double>(app) * step) +
                           (std::cmp_greater(app, shows.current) ? name : 0.0);
                };
                const auto pin = static_cast<std::size_t>(std::ranges::find(shows.pinned, piece.app) -
                                                          shows.pinned.begin());
                const bool there = piece.rest || pin < shows.pinned.size();
                const std::size_t first = piece.rest           ? shows.before
                                          : pin < shows.before ? pin
                                                               : pin + shows.others;
                const std::size_t end = piece.rest ? first + shows.others : there ? first + 1 : first;
                const double from = startOf(first);
                length = first < end ? startOf(end) - kDockGap - from : 0.0;
                at += from;
            }
            piece.picture = {};
            piece.pixels = {};
            if (length < 3.0)
            {
                piece.length =
                    tile * 0.9; // it shows nothing now (no music, no battery): its icon stands for it
                continue;
            }
            piece.length = length;
            const auto px = [scale](double logical) {
                return static_cast<int>(std::lround(logical * scale));
            };
            piece.pixels = flat ? whole.cut(px(at), 0, px(length), window.rect().height())
                                : whole.cut(0, px(at), window.rect().width(), px(length));
            // As large as Slint draws the bar.
            piece.picture = imageFromPixels(providers::fitPixels(
                piece.pixels, std::max(piece.pixels.width, piece.pixels.height) * factor));
        }
    }
    lay(false);
}

void Customizer::letGo()
{
    if (!m_target)
    {
        return;
    }
    // Only if it is still there: it may have been made again meanwhile.
    if (const auto now = m_host.target(); now && now->window == m_target->window)
    {
        m_target->window->setPointerTaker({});
        m_target->instance->set_property("editing", Value(false));
    }
}

double Customizer::inset() const
{
    return ownInset() + (m_target && m_target->config.length.fit ? kHandRoom : 0.0);
}

double Customizer::ownInset() const
{
    return m_target ? numberOf(m_target->instance, "bar-inset") : 8.0;
}

double Customizer::lengthNow() const
{
    const bar::Rect& rect = m_target->window->rect();
    return (bar::isHorizontal(m_target->config.position) ? rect.width() : rect.height()) /
           m_target->window->scale();
}

bar::ZoneLengths Customizer::lengths() const
{
    bar::ZoneLengths out;
    for (std::size_t zone = 0; zone < m_zones.size(); ++zone)
    {
        for (const Piece& piece : m_zones[zone])
        {
            out[zone].push_back(piece.length);
        }
    }
    return out;
}

void Customizer::lay(bool withGap)
{
    if (!m_target || !m_strip)
    {
        return;
    }
    bar::ZoneLengths room = lengths();
    if (withGap && m_gap && m_held)
    {
        auto& zone = room[m_gap->zone];
        zone.insert(zone.begin() + static_cast<std::ptrdiff_t>(std::min(m_gap->index, zone.size())),
                    m_held->length);
    }
    const bool follows = m_target->config.length.fit;
    if (follows)
    {
        // As long as its pieces: one that shows nothing now (a battery on a desktop PC) has a tile here and
        // no place on the bar itself, and they ran past its ends. It makes room for what is in the hand, and
        // takes none back before that is let go of. Never too short to drop something on.
        const double needed = std::max(bar::stripLength(room, inset()), kShortest);
        m_long = m_held ? std::max(m_long, needed) : needed;
        m_target->instance->set_property("edit-length", Value(m_long));
    }
    else
    {
        m_long = 0.0;
        m_target->instance->set_property("edit-length", Value(0.0));
    }
    const bar::StripLayout layout = bar::layoutStrip(room, stripLong(), inset());
    std::size_t row = 0;
    for (std::size_t zone = 0; zone < m_zones.size(); ++zone)
    {
        std::size_t at = 0;
        for (const Piece& piece : m_zones[zone])
        {
            if (withGap && m_gap && m_gap->zone == zone && m_gap->index == at)
            {
                ++at; // over the gap
            }
            const Value value(Struct{{"at", Value(layout.at[zone][at])},
                                     {"long", Value(piece.length)},
                                     {"picture", Value(piece.picture)},
                                     {"icon", text(piece.icon)},
                                     {"gone", Value(false)}});
            if (row < m_strip->row_count())
            {
                m_strip->set_row_data(row, value);
            }
            else
            {
                m_strip->push_back(value);
            }
            ++row;
            ++at;
        }
    }
    while (m_strip->row_count() > row)
    {
        m_strip->erase(m_strip->row_count() - 1);
    }
}

double Customizer::along(std::int32_t x, std::int32_t y) const
{
    const bar::Rect& rect = m_target->window->rect();
    // On the strip of pieces, which is in the middle of the bar.
    const double onBar = (bar::isHorizontal(m_target->config.position) ? x - rect.left : y - rect.top) /
                         m_target->window->scale();
    return onBar + ((stripLong() - lengthNow()) / 2.0);
}

double Customizer::stripLong() const
{
    return m_target->config.length.fit && m_long > 0.0 ? m_long : lengthNow();
}

bool Customizer::overBar(std::int32_t x, std::int32_t y, double around) const
{
    const bar::Rect& rect = m_target->window->rect();
    const auto more = static_cast<std::int32_t>(std::lround(around * m_target->window->scale()));
    return x >= rect.left - more && x < rect.right + more && y >= rect.top - more && y < rect.bottom + more;
}

std::optional<std::pair<std::size_t, std::size_t>> Customizer::pieceAt(double at) const
{
    const bar::StripLayout layout = bar::layoutStrip(lengths(), stripLong(), inset());
    for (std::size_t zone = 0; zone < m_zones.size(); ++zone)
    {
        for (std::size_t i = 0; i < m_zones[zone].size(); ++i)
        {
            if (at >= layout.at[zone][i] - 2.0 && at < layout.at[zone][i] + m_zones[zone][i].length + 2.0)
            {
                return std::pair(zone, i);
            }
        }
    }
    return std::nullopt;
}

void Customizer::onBar(const BarWindow::Pointer& pointer)
{
    if (!m_target)
    {
        return;
    }
    switch (pointer.kind)
    {
    case BarWindow::Pointer::Kind::Down:
        press(pointer.x, pointer.y);
        break;
    case BarWindow::Pointer::Kind::Up:
        if (m_hold != Hold::Nothing || m_pressed)
        {
            const auto pressed = m_pressed;
            const bool moved = m_moved;
            drop(pointer.x, pointer.y);
            if (pressed && !moved)
            {
                pieceMenu(pressed->first, pressed->second);
            }
        }
        break;
    case BarWindow::Pointer::Kind::Move: {
        if (m_hold != Hold::Nothing || m_pressed)
        {
            drag(pointer.x, pointer.y);
            break;
        }
        // What is under the mouse lights up; the inner edge has the arrows that pull it.
        const auto under = pieceAt(along(pointer.x, pointer.y));
        int hot = -1;
        if (under)
        {
            hot = static_cast<int>(under->second);
            for (std::size_t zone = 0; zone < under->first; ++zone)
            {
                hot += static_cast<int>(m_zones[zone].size());
            }
        }
        if (hot != m_hot)
        {
            m_hot = hot;
            m_target->instance->set_property("edit-hot", Value(static_cast<double>(hot)));
        }
        break;
    }
    case BarWindow::Pointer::Kind::Leave:
        if (m_hold == Hold::Nothing && m_hot != -1)
        {
            m_hot = -1;
            m_target->instance->set_property("edit-hot", Value(-1.0));
        }
        break;
    }
    if (!m_target)
    {
        return; // what was let go of left no bar
    }
    // The pointer says what a press there would do.
    const bool flat = bar::isHorizontal(m_target->config.position);
    const Hold handle = m_hold != Hold::Nothing || m_pressed              ? m_hold
                        : pointer.kind == BarWindow::Pointer::Kind::Leave ? Hold::Nothing
                                                                          : handleAt(pointer.x, pointer.y);
    lightHandle(handle);
    const bool over = pieceAt(along(pointer.x, pointer.y)).has_value(); // between them, the bar itself
    const bool end = handle == Hold::Start || handle == Hold::End;
    SetCursor(LoadCursorW(nullptr, handle == Hold::Edge ? (flat ? IDC_SIZENS : IDC_SIZEWE)
                                   : end                ? (flat ? IDC_SIZEWE : IDC_SIZENS)
                                   : m_hold != Hold::Nothing || (!m_pressed && !over) ? IDC_SIZEALL
                                                                                      : IDC_HAND));
}

Customizer::Hold Customizer::handleAt(std::int32_t x, std::int32_t y) const
{
    const bar::Rect& rect = m_target->window->rect();
    const double scale = m_target->window->scale();
    const auto position = m_target->config.position;
    const std::int32_t inner = position == domain::BarPosition::Bottom ? y - rect.top
                               : position == domain::BarPosition::Top  ? rect.bottom - y
                               : position == domain::BarPosition::Left ? rect.right - x
                                                                       : x - rect.left;
    const bool flat = bar::isHorizontal(position);
    const std::int32_t fromStart = flat ? x - rect.left : y - rect.top;
    const std::int32_t fromEnd = flat ? rect.right - 1 - x : rect.bottom - 1 - y;
    // In a corner, the end: the inner edge is long enough without it.
    return fromStart < kEndReach * scale ? Hold::Start
           : fromEnd < kEndReach * scale ? Hold::End
           : inner < kEdgeReach * scale  ? Hold::Edge
                                         : Hold::Nothing;
}

void Customizer::lightHandle(Hold hold)
{
    const int grip = hold == Hold::Edge ? 0 : hold == Hold::Start ? 1 : hold == Hold::End ? 2 : -1;
    if (grip != m_grip)
    {
        m_grip = grip;
        m_target->instance->set_property("edit-grip", Value(static_cast<double>(grip)));
    }
}

void Customizer::press(std::int32_t x, std::int32_t y)
{
    m_moved = false;
    m_pressX = x;
    m_pressY = y;
    m_pressed.reset();
    m_before = m_target->config;
    m_pressBar = m_target->window->rect();
    if (const Hold handle = handleAt(x, y); handle != Hold::Nothing)
    {
        m_hold = handle;
        return;
    }
    m_pressed = pieceAt(along(x, y));
    if (!m_pressed)
    {
        m_hold = Hold::Bar;
    }
}

void Customizer::lift(Piece piece, std::int32_t x, std::int32_t y)
{
    m_hold = Hold::Piece;
    m_moved = true;
    m_lifted = true;
    m_held = std::move(piece);
    const double scale = m_target ? m_target->window->scale() : 1.0;
    const bool flat = !m_target || bar::isHorizontal(m_target->config.position);
    const auto px = [scale](double length) { return static_cast<int>(std::lround(length * scale)); };
    providers::IconPixels picture = m_held->pixels;
    const int side = px(44.0);
    const int width = picture.empty() ? side
                      : flat          ? picture.width + px(12.0)
                                      : std::max(side, picture.width);
    const int height = picture.empty() ? side
                       : flat          ? std::max(side, std::min(picture.height, px(52.0)))
                                       : picture.height + px(12.0);
    if (picture.empty())
    {
        picture = lineIconPixels(
            m_held->icon, px(22.0),
            {m_look.foreground.red(), m_look.foreground.green(), m_look.foreground.blue(), 255});
    }
    if (!m_ghost)
    {
        m_ghost = std::make_unique<GhostWindow>();
    }
    m_ghost->draw(width, height, px(13.0), {m_look.tint.red(), m_look.tint.green(), m_look.tint.blue(), 255},
                  0.96, picture);
    m_ghost->moveTo(x, y);
}

void Customizer::drag(std::int32_t x, std::int32_t y)
{
    if (!m_target)
    {
        if (m_hold == Hold::Piece && m_ghost)
        {
            m_ghost->moveTo(x, y);
        }
        return;
    }
    const double scale = m_target->window->scale();
    if (!m_moved)
    {
        if (std::hypot(x - m_pressX, y - m_pressY) < 5.0 * scale)
        {
            return;
        }
        m_moved = true;
    }
    if (m_pressed && m_hold == Hold::Nothing)
    {
        // The widget comes off the bar, into the hand.
        const auto [zone, index] = *m_pressed;
        Piece piece = std::move(m_zones[zone][index]);
        m_zones[zone].erase(m_zones[zone].begin() + static_cast<std::ptrdiff_t>(index));
        lift(std::move(piece), x, y);
    }
    if (m_hold == Hold::Piece)
    {
        m_ghost->moveTo(x, y);
        const auto before = m_gap;
        m_gap =
            overBar(x, y, kPullOut)
                ? std::optional(bar::dropPlace(lengths(), stripLong(), inset(), m_held->length, along(x, y)))
                : std::nullopt;
        if (m_gap != before || std::exchange(m_lifted, false))
        {
            lay(m_gap.has_value());
        }
    }
    else if (m_hold == Hold::Edge)
    {
        const auto position = m_before.position;
        const double pulled = (position == domain::BarPosition::Bottom ? m_pressY - y
                               : position == domain::BarPosition::Top  ? y - m_pressY
                               : position == domain::BarPosition::Left ? x - m_pressX
                                                                       : m_pressX - x) /
                              scale;
        domain::BarConfig config = m_target->config;
        config.thickness = static_cast<std::uint32_t>(
            std::lround(std::clamp(static_cast<double>(m_before.thickness) + pulled, kThinnest, kThickest)));
        if (config.thickness != m_target->config.thickness)
        {
            m_target->config = config;
            m_target->instance->set_property("editing", Value(false)); // the bar itself, as thick as it gets
            m_target->window->restyle(config);
        }
    }
    else if (m_hold == Hold::Start || m_hold == Hold::End || m_hold == Hold::Bar)
    {
        // A little way: along its edge, or off it. Farther: to another edge.
        const auto away = static_cast<std::int32_t>(std::lround(kCarry * scale));
        const bool flat = bar::isHorizontal(m_before.position);
        const bool stays = flat ? y >= m_pressBar.top - away && y < m_pressBar.bottom + away
                                : x >= m_pressBar.left - away && x < m_pressBar.right + away;
        if (stays)
        {
            stretch(x, y);
        }
        else if (m_hold != Hold::Bar)
        {
            // Taken by an end, but not along the edge: it is the bar that goes, as it was.
            m_hold = Hold::Bar;
            m_target->config = m_before;
            m_target->window->restyle(m_before);
            lay(false);
        }
        const std::optional<domain::BarPosition> edge =
            stays ? std::nullopt : std::optional(nearestEdge(x, y));
        if (edge != m_edge)
        {
            m_edge = edge;
            if (!m_edge)
            {
                if (m_hint)
                {
                    m_hint->hide();
                }
                return;
            }
            if (!m_hint)
            {
                m_hint = std::make_unique<GhostWindow>();
            }
            const bar::Rect strip = stripAt(*m_edge);
            m_hint->draw(strip.width(), strip.height(), std::min(16.0, m_target->config.radius + 6.0) * scale,
                         {m_look.accent.red(), m_look.accent.green(), m_look.accent.blue(), 255}, 0.55);
            m_hint->cover(strip);
        }
    }
}

void Customizer::stretch(std::int32_t x, std::int32_t y)
{
    BarWindow& window = *m_target->window;
    const double scale = window.scale();
    const bool flat = bar::isHorizontal(m_before.position);
    const auto& margin = m_before.margin; // top, right, bottom, left
    const bar::Rect& area = window.area();
    const double low = (flat ? area.left : area.top) + ((flat ? margin[3] : margin[0]) * scale);
    const double high = (flat ? area.right : area.bottom) - ((flat ? margin[1] : margin[2]) * scale);
    const double edge = flat ? area.width() : area.height();
    const bar::Span was =
        flat ? bar::Span{static_cast<double>(m_pressBar.left), static_cast<double>(m_pressBar.right)}
             : bar::Span{static_cast<double>(m_pressBar.top), static_cast<double>(m_pressBar.bottom)};
    const double by = flat ? x - m_pressX : y - m_pressY;
    const bar::Grip grip = m_hold == Hold::Start ? bar::Grip::Start
                           : m_hold == Hold::End ? bar::Grip::End
                                                 : bar::Grip::Whole;
    const bar::Stretch now =
        bar::stretched(grip, was, low, high, edge, by, bar::stripLength(lengths(), ownInset()) * scale,
                       kShortest * scale, scale);
    domain::BarConfig config = m_target->config;
    if (grip == bar::Grip::Whole)
    {
        config.place = was.to - was.from < high - low - 1.0 ? now.place : m_before.place;
        // Off its edge, or back to it.
        const auto position = m_before.position;
        const std::size_t side = position == domain::BarPosition::Top      ? 0
                                 : position == domain::BarPosition::Right  ? 1
                                 : position == domain::BarPosition::Bottom ? 2
                                                                           : 3;
        const double off = (position == domain::BarPosition::Bottom ? m_pressY - y
                            : position == domain::BarPosition::Top  ? y - m_pressY
                            : position == domain::BarPosition::Left ? x - m_pressX
                                                                    : m_pressX - x) /
                           scale;
        config.margin = m_before.margin;
        if (std::abs(off) >= 6.0) // only along the edge: as far from it as it was
        {
            const double before = m_before.margin[side];
            const double gap = std::clamp(before + off, 0.0, std::max(kFarthest, before));
            config.margin[side] = gap < 4.0 ? 0U : static_cast<std::uint32_t>(std::lround(gap));
        }
    }
    else
    {
        config.length = now.length;
        config.place = now.place;
    }
    if (config.length.fit == m_target->config.length.fit &&
        config.length.value == m_target->config.length.value && config.place == m_target->config.place &&
        config.margin == m_target->config.margin)
    {
        return;
    }
    m_target->config = config;
    lay(false); // as long as what it shows, or not any more
    window.restyle(config);
    lay(false); // and the pieces where they stand on it now
}

void Customizer::drop(std::int32_t x, std::int32_t y)
{
    const Hold hold = std::exchange(m_hold, Hold::Nothing);
    m_pressed.reset();
    if (m_ghost)
    {
        m_ghost->hide();
    }
    if (m_hint)
    {
        m_hint->hide();
    }
    if (!m_target)
    {
        m_held.reset();
        return;
    }
    if (hold == Hold::Piece && m_held)
    {
        drag(x, y);
        m_hold = Hold::Nothing;
        Piece piece = std::move(*m_held);
        m_held.reset();
        const auto gap = std::exchange(m_gap, std::nullopt);
        if (gap)
        {
            auto& zone = m_zones[gap->zone];
            zone.insert(zone.begin() + static_cast<std::ptrdiff_t>(std::min(gap->index, zone.size())),
                        std::move(piece));
            if (const auto bar = gathered(); zoneOf(bar, gap->zone).size() > limits::kBarMaxItemsPerZone)
            {
                takeUp(); // no room for one more there: back where it was
                return;
            }
        }
        commitZones();
    }
    else if (hold == Hold::Edge)
    {
        if (m_target->config.thickness != m_before.thickness)
        {
            const domain::BarConfig config = m_target->config;
            m_target->config = m_before; // what "undo" goes back to
            commit(config, {"thickness"});
        }
    }
    else if (hold == Hold::Bar && m_edge)
    {
        m_target->config = m_before; // it only passed by
        moveTo(*std::exchange(m_edge, std::nullopt));
        if (m_target && m_target->config.position == m_before.position)
        {
            m_target->window->restyle(m_target->config);
        }
    }
    else if (hold == Hold::Start || hold == Hold::End || hold == Hold::Bar)
    {
        const domain::BarConfig config = m_target->config;
        std::vector<std::string> keys;
        if (config.length.fit != m_before.length.fit || config.length.value != m_before.length.value)
        {
            keys.emplace_back("length");
        }
        if (config.place != m_before.place)
        {
            keys.emplace_back("place");
        }
        if (config.margin != m_before.margin)
        {
            keys.emplace_back("margin");
        }
        if (!keys.empty())
        {
            m_target->config = m_before; // what "undo" goes back to
            commit(config, std::move(keys));
        }
    }
}

void Customizer::pieceMenu(std::size_t zone, std::size_t index)
{
    if (!m_target || zone >= m_zones.size() || index >= m_zones[zone].size())
    {
        return;
    }
    const bool pt = portuguese();
    const Piece& piece = m_zones[zone][index];
    std::string name = !piece.app.empty() ? dockAppName(piece.app)
                       : piece.rest       ? std::string(pt ? "Outros apps abertos" : "Other open apps")
                                          : nameOf(piece.item.id);
    if (name.empty())
    {
        name = "App";
    }
    std::vector<PopupRow> rows = {{.label = std::move(name), .icon = piece.icon, .heading = true}};
    const bool apps = piece.item.id == "dock" || piece.item.id == "windows";
    if (apps)
    {
        rows.push_back({.id = "names",
                        .label = pt ? "Nome do app na frente" : "The name of the app in front",
                        .icon = "text",
                        .checked = settingBool(piece.item, "labels", piece.item.id == "windows")});
        rows.push_back({.id = "lines",
                        .label = pt ? "\u00CDcones desenhados" : "Drawn icons",
                        .icon = "palette",
                        .checked = settingString(piece.item, "icons", "color") == "line"});
        rows.emplace_back();
    }
    const auto place = [&](const char* id, const char* label, const char* icon, std::size_t which) {
        rows.push_back({.id = id, .label = label, .icon = icon, .checked = zone == which});
    };
    place("zone:0", pt ? "No come\u00E7o" : "At the start", "left", 0);
    place("zone:1", pt ? "No meio" : "In the middle", "grip", 1);
    place("zone:2", pt ? "No fim" : "At the end", "right", 2);
    rows.emplace_back();
    rows.push_back({.id = "remove",
                    .label = pt ? "Tirar da barra" : "Take it off the bar",
                    .icon = "trash",
                    .danger = true});
    PopupMenu::instance().show(
        *m_target->instance, m_target->window->hwnd(), std::move(rows),
        [this, zone, index](std::string_view id) {
            if (zone >= m_zones.size() || index >= m_zones[zone].size())
            {
                return;
            }
            if (id == "remove")
            {
                m_zones[zone].erase(m_zones[zone].begin() + static_cast<std::ptrdiff_t>(index));
            }
            else if (id.starts_with("zone:"))
            {
                const auto to = static_cast<std::size_t>(id[5] - '0');
                if (to == zone || to > 2)
                {
                    return;
                }
                Piece piece = std::move(m_zones[zone][index]);
                m_zones[zone].erase(m_zones[zone].begin() + static_cast<std::ptrdiff_t>(index));
                m_zones[to].push_back(std::move(piece));
                if (const auto bar = gathered(); zoneOf(bar, to).size() > limits::kBarMaxItemsPerZone)
                {
                    takeUp();
                    return;
                }
            }
            else
            {
                // The whole dock's, whatever the app that was clicked.
                const Piece told = m_zones[zone][index];
                const bool names = settingBool(told.item, "labels", told.item.id == "windows");
                const bool lines = settingString(told.item, "icons", "color") == "line";
                for (Piece& one : m_zones | std::views::join)
                {
                    if (one.item.id != told.item.id || one.dock != told.dock)
                    {
                        continue;
                    }
                    if (id == "names")
                    {
                        setSetting(one.item, "labels", domain::Value{!names});
                    }
                    else if (id == "lines")
                    {
                        setSetting(one.item, "icons", domain::Value{std::string(lines ? "color" : "line")});
                    }
                }
            }
            commitZones();
        },
        this);
}

// ---- what changes
// ------------------------------------------------------------------------------------------

void Customizer::commit(const domain::BarConfig& config, std::vector<std::string> keys)
{
    if (!m_target)
    {
        return;
    }
    m_undo.push_back(m_target->config);
    if (m_undo.size() > kMaxUndo)
    {
        m_undo.erase(m_undo.begin());
    }
    m_host.keep(config, std::move(keys));
    m_host.show(config); // it calls barChanged(): the bar is taken up again
}

bool Customizer::samePiece(const Piece& one, const Piece& other)
{
    return one.item.id == other.item.id && one.app == other.app && one.rest == other.rest;
}

domain::BarConfig Customizer::gathered() const
{
    bar::Tiles tiles;
    for (std::size_t zone = 0; zone < m_zones.size(); ++zone)
    {
        for (const Piece& piece : m_zones[zone])
        {
            tiles[zone].push_back(static_cast<const bar::Tile&>(piece));
        }
    }
    domain::BarConfig config = m_target->config;
    bar::gather(config, tiles);
    return config;
}

void Customizer::commitZones()
{
    if (!m_target)
    {
        return;
    }
    const domain::BarConfig config = gathered();
    const auto same = [&](std::size_t zone) {
        const auto& now = zoneOf(std::as_const(config), zone);
        const auto& was = zoneOf(std::as_const(m_target->config), zone);
        return std::ranges::equal(now, was, [](const domain::BarItem& a, const domain::BarItem& b) {
            return a.id == b.id && a.config == b.config;
        });
    };
    std::vector<std::string> keys;
    for (const auto& [zone, key] : {std::pair{std::size_t{0}, "left"}, std::pair{std::size_t{1}, "center"},
                                    std::pair{std::size_t{2}, "right"}})
    {
        if (!same(zone))
        {
            keys.emplace_back(key);
        }
    }
    if (keys.empty())
    {
        takeUp(); // nothing of the bar changes: its pieces as they are on it
        return;
    }
    commit(config, std::move(keys));
}

void Customizer::undo()
{
    if (m_undo.empty() || !m_target)
    {
        return;
    }
    const domain::BarConfig config = std::move(m_undo.back());
    m_undo.pop_back();
    m_host.keep(config, {"position", "mode", "thickness", "length", "place", "margin", "radius", "background",
                         "foreground", "autohide", "left", "center", "right"});
    m_host.show(config);
}

void Customizer::add(std::string_view id)
{
    if (!m_target)
    {
        return;
    }
    // At the end of the bar's last zone in use, before the time when it ends with it.
    const std::size_t zone = !m_zones[2].empty() ? 2 : !m_zones[1].empty() ? 1 : 0;
    Piece piece;
    piece.item.id = std::string(id);
    piece.rest = id == "dock"; // the open apps
    auto& items = m_zones[zone];
    if (const auto bar = gathered(); zoneOf(bar, zone).size() >= limits::kBarMaxItemsPerZone)
    {
        return;
    }
    const bool endsWithTime = !items.empty() && items.back().item.id == "clock";
    items.insert(endsWithTime ? items.end() - 1 : items.end(), std::move(piece));
    commitZones();
}

void Customizer::slide(std::string_view what, double value)
{
    if (what == "pet-size")
    {
        // Three of them: the nearest.
        const domain::DeskSize size = value < 0.25   ? domain::DeskSize::Small
                                      : value < 0.75 ? domain::DeskSize::Medium
                                                     : domain::DeskSize::Large;
        if (auto pet = m_host.plan().pet; pet && pet->size != size)
        {
            pet->size = size;
            m_host.pet(std::move(pet));
            tell();
        }
        return;
    }
    if (!m_target)
    {
        return;
    }
    domain::BarConfig config = m_target->config;
    if (!m_sliding)
    {
        m_sliding = true;
        m_undo.push_back(m_target->config);
        m_target->instance->set_property("editing", Value(false)); // the bar itself, while it changes
    }
    const auto step = [&](double most) {
        return static_cast<std::uint32_t>(std::lround(std::clamp(value, 0.0, 1.0) * most));
    };
    if (what == "thickness")
    {
        config.thickness = static_cast<std::uint32_t>(
            std::lround(kThinnest + (std::clamp(value, 0.0, 1.0) * (kThickest - kThinnest))));
    }
    else if (what == "corners")
    {
        config.radius = std::min(step(kRoundest), config.thickness / 2);
    }
    else if (what == "margin")
    {
        const std::uint32_t around = step(kWidest);
        const std::uint32_t ends = config.length.fit ? 0 : around;
        config.margin = bar::marginsOn({0, ends, around, ends}, domain::BarPosition::Bottom, config.position);
    }
    else if (what == "clear")
    {
        config.background.opacity = std::round((1.0 - (std::clamp(value, 0.0, 1.0) * 0.9)) * 100.0) / 100.0;
    }
    m_target->config = config;
    m_target->window->restyle(config);
    m_target->instance->set_property("bar-radius", Value(static_cast<double>(config.radius)));
    if (what == "clear")
    {
        const auto ground = m_target->instance->get_property("bar-background");
        const auto brush = ground ? ground->to_brush() : std::nullopt;
        // Over a ground of ours the bar draws none (its color is quite clear): that one is made again.
        if (brush && brush->color().alpha() > 0)
        {
            m_target->instance->set_property(
                "bar-background", Value(slint::Brush(brush->color().with_alpha(
                                      static_cast<float>(config.background.opacity.value_or(1.0))))));
        }
    }
    tellSliders();
}

void Customizer::tellSliders()
{
    const Ui& panel = m_instance;
    const domain::BarConfig& bar = m_target->config;
    panel->set_property("thickness", Value((bar.thickness - kThinnest) / (kThickest - kThinnest)));
    panel->set_property("corners", Value(bar.radius / kRoundest));
    panel->set_property("margin", Value(*std::ranges::max_element(bar.margin) / kWidest));
    panel->set_property("clear", Value((1.0 - bar.background.opacity.value_or(1.0)) / 0.9));
    const auto kind = bar.background.kind;
    panel->set_property("clears", Value(kind != domain::BarBackground::Kind::Crystal &&
                                        kind != domain::BarBackground::Kind::Smoke &&
                                        kind != domain::BarBackground::Kind::Metal &&
                                        kind != domain::BarBackground::Kind::Pearl));
}

void Customizer::paint(std::string_view what, std::string_view id)
{
    if (!m_target)
    {
        return;
    }
    domain::BarConfig config = m_target->config;
    std::optional<domain::ColorRef> chosen;
    if (!id.empty())
    {
        if (auto color = domain::Color::parse(id))
        {
            chosen = domain::ColorRef{*color};
        }
    }
    if (what == "ground")
    {
        config.background.tint = chosen;
        // Letters that would not be read on it change along.
        const domain::Color* letters = fixedColor(config.foreground);
        const domain::Color* ground = fixedColor(config.background.tint);
        std::vector<std::string> keys = {"background"};
        if (ground != nullptr && (letters == nullptr || contrastOf(*letters, *ground) < 3.0))
        {
            config.foreground = domain::ColorRef{inkOver(*ground)};
            keys.emplace_back("foreground");
        }
        commit(config, std::move(keys));
        return;
    }
    config.foreground = chosen;
    commit(config, {"foreground"});
}

void Customizer::flip(std::string_view what)
{
    if (what == "island")
    {
        m_host.island(!m_host.plan().island.has_value());
        tell();
        return;
    }
    if (what.starts_with("pets:"))
    {
        m_petGroup = what.ends_with('1') ? 1 : what.ends_with('2') ? 2 : 0;
        if (auto pet = m_host.plan().pet; pet && m_petGroup < 2 && (pet->kind == "cat" || pet->kind == "mini"))
        {
            pet->kind = m_petGroup == 1 ? "mini" : "cat";
            m_host.pet(std::move(pet));
        }
        tell();
        return;
    }
    if (!m_target)
    {
        return;
    }
    if (what == "line-icons" || what == "names")
    {
        for (auto& zone : m_zones)
        {
            for (Piece& piece : zone)
            {
                if (piece.item.id != "dock" && piece.item.id != "windows")
                {
                    continue;
                }
                if (what == "names")
                {
                    setSetting(piece.item, "labels",
                               domain::Value{!settingBool(piece.item, "labels", piece.item.id == "windows")});
                }
                else
                {
                    const bool lines = settingString(piece.item, "icons", "color") == "line";
                    setSetting(piece.item, "icons", domain::Value{std::string(lines ? "color" : "line")});
                }
            }
        }
        commitZones();
        return;
    }
    domain::BarConfig config = m_target->config;
    if (what == "reserve")
    {
        config.mode =
            config.mode == domain::BarMode::Reserve ? domain::BarMode::Float : domain::BarMode::Reserve;
        commit(config, {"mode"});
    }
    else if (what == "hide")
    {
        config.autohide = !config.autohide;
        commit(config, {"autohide"});
    }
    else if (what == "fit")
    {
        config.length.fit = !config.length.fit;
        config.length.percent = true;
        config.length.value = 100.0;
        commit(config, {"length"});
    }
}

void Customizer::moveTo(domain::BarPosition edge)
{
    if (!m_target || edge == m_target->config.position)
    {
        return;
    }
    domain::BarConfig config = m_target->config;
    config.margin = bar::marginsOn(config.margin, config.position, edge);
    config.position = edge;
    if (!bar::isHorizontal(edge))
    {
        config.thickness = std::max(config.thickness, 48U); // the time stands in it, a part a line
    }
    commit(config, {"position", "margin", "thickness"});
}

domain::BarPosition Customizer::nearestEdge(std::int32_t x, std::int32_t y) const
{
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(static_cast<HMONITOR>(m_target->window->monitor()), &info);
    const RECT& screen = info.rcMonitor;
    const std::array<std::pair<long, domain::BarPosition>, 4> away = {
        {{std::abs(y - screen.top), domain::BarPosition::Top},
         {std::abs(screen.bottom - y), domain::BarPosition::Bottom},
         {std::abs(x - screen.left), domain::BarPosition::Left},
         {std::abs(screen.right - x), domain::BarPosition::Right}}};
    return std::ranges::min_element(away, {}, &std::pair<long, domain::BarPosition>::first)->second;
}

bar::Rect Customizer::stripAt(domain::BarPosition edge) const
{
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(static_cast<HMONITOR>(m_target->window->monitor()), &info);
    domain::BarConfig config = m_target->config;
    config.margin = bar::marginsOn(config.margin, config.position, edge);
    config.position = edge;
    return bar::windowRect(
        config, {info.rcMonitor.left, info.rcMonitor.top, info.rcMonitor.right, info.rcMonitor.bottom},
        m_target->window->scale(), bar::stripLength(lengths(), ownInset()));
}

// ---- the panel says how things are
// ---------------------------------------------------------------------------

void Customizer::tell()
{
    if (!m_instance)
    {
        return;
    }
    const Ui& panel = m_instance;
    const bool pt = portuguese();
    const bar::Plan& plan = m_host.plan();
    panel->set_property("can-undo", Value(!m_undo.empty()));
    panel->set_property("has-bar", Value(m_target.has_value()));

    std::vector<Value> desk;
    for (const std::string_view kind : domain::deskWidgetKinds())
    {
        const bool there =
            std::ranges::any_of(plan.widgets, [&](const auto& widget) { return widget.kind == kind; });
        desk.push_back(pieceValue(kind, deskName(kind, pt), deskIcon(kind), there));
    }
    panel->set_property("desk", modelOf(std::move(desk)));

    if (plan.pet && m_petSeen != plan.pet->kind)
    {
        m_petSeen = plan.pet->kind; // (the person may look at the others meanwhile)
        m_petGroup = friendOf(plan.pet->kind) ? 2 : plan.pet->kind == "mini" ? 1 : plan.pet->kind == "cat" ? 0 : m_petGroup;
    }
    const std::string cat = m_petGroup == 1 ? "mini" : "cat";
    panel->set_property("pet-group", Value(static_cast<double>(m_petGroup)));
    panel->set_property("pet-size", Value(!plan.pet                                    ? -1.0
                                          : plan.pet->size == domain::DeskSize::Small  ? 0.0
                                          : plan.pet->size == domain::DeskSize::Medium ? 0.5
                                                                                       : 1.0));
    std::vector<Value> pets = {pieceValue("", pt ? "Nenhum" : "None", "", !plan.pet)};
    std::vector<Value> pictures = {Value(slint::Image())};
    const double drawn = m_target ? static_cast<double>(m_target->instance->window().scale_factor()) : 2.0;
    const int side = static_cast<int>(std::lround(56.0 * drawn));
    for (const std::string_view kind : domain::petKinds())
    {
        if (const auto animal = friendOf(kind); animal && m_petGroup == 2)
        {
            const bool there = plan.pet && plan.pet->kind == kind;
            pets.push_back(pieceValue(std::string(kind), friendName(*animal, pt), "", there));
            pictures.emplace_back(imageFromPixels(petPortrait(kind, there ? plan.pet->coat : std::string(), side)));
        }
    }
    for (const std::string_view coat : m_petGroup == 2 ? std::span<const std::string_view>() : domain::petCoats())
    {
        const bool there =
            plan.pet && plan.pet->kind == cat &&
            (plan.pet->coat == coat || (plan.pet->coat.empty() && coat == domain::petCoats().front()));
        pets.push_back(pieceValue(std::format("{}:{}", cat, coat), petName(coat, pt), "", there));
        pictures.emplace_back(
            imageFromPixels(petPortrait(cat, coat, side)));
    }
    pets.push_back(pieceValue("eyes", pt ? "Olhinhos" : "Eyes", "", plan.pet && plan.pet->kind == "eyes"));
    pictures.emplace_back(
        imageFromPixels(petPortrait("eyes", "", side)));
    panel->set_property("pets", modelOf(std::move(pets)));
    panel->set_property("pet-pictures", modelOf(std::move(pictures)));
    panel->set_property("island", Value(plan.island.has_value()));
    if (!m_target)
    {
        return;
    }

    const domain::BarConfig& bar = m_target->config;
    std::vector<Value> pieces;
    for (std::size_t i = 0; i < kOffered; ++i)
    {
        const Kind& kind = kKinds[i];
        if (kind.id == "windows")
        {
            continue; // the apps are its better half
        }
        bool there = false;
        for (std::size_t zone = 0; zone < 3; ++zone)
        {
            there = there || std::ranges::any_of(zoneOf(bar, zone), [&](const auto& item) {
                        return (item.id == kind.id && (kind.id != "dock" || bar::showsOthers(item))) ||
                               (kind.id == "dock" && item.id == "windows");
                    });
        }
        pieces.push_back(pieceValue(kind.id, pt ? kind.pt : kind.en, kind.icon, there));
    }
    panel->set_property("pieces", modelOf(std::move(pieces)));

    std::vector<Value> styles;
    const auto styleName = [pt](domain::BarStyle style) -> std::string_view {
        switch (style)
        {
        case domain::BarStyle::Windows:
            return "Windows";
        case domain::BarStyle::Dock:
            return "Dock";
        case domain::BarStyle::Island:
            return pt ? "Ilha" : "Island";
        case domain::BarStyle::Status:
            return pt ? "Fininha" : "Thin";
        case domain::BarStyle::Side:
            break;
        }
        return pt ? "Lateral" : "Side";
    };
    for (const auto style : {domain::BarStyle::Windows, domain::BarStyle::Dock, domain::BarStyle::Island,
                             domain::BarStyle::Status, domain::BarStyle::Side})
    {
        const domain::BarConfig ready = domain::barStyle(style);
        const bool like = ready.position == bar.position && ready.length.fit == bar.length.fit &&
                          (ready.thickness > 35) == (bar.thickness > 35);
        styles.push_back(pieceValue(domain::toString(style), styleName(style), "", like));
    }
    panel->set_property("styles", modelOf(std::move(styles)));

    tellSliders();

    // The rice's colors, the wallpaper's, and the two that always work.
    std::vector<domain::Color> offered;
    const auto offer = [&](const domain::Color& color) {
        const auto alike = [&](const domain::Color& other) {
            return std::abs(other.r - color.r) + std::abs(other.g - color.g) + std::abs(other.b - color.b) <
                   24;
        };
        if (std::ranges::none_of(offered, alike) && offered.size() < 14)
        {
            offered.push_back(color);
        }
    };
    for (const auto& entry : plan.palette)
    {
        offer(entry.color);
    }
    for (const domain::Color& color : Backdrop::instance().colors())
    {
        offer(color);
    }
    offer({0, 0, 0, 255});
    offer({255, 255, 255, 255});
    const domain::Color* tint = fixedColor(bar.background.tint);
    const domain::Color* letters = fixedColor(bar.foreground);
    const auto swatches = [&](const domain::Color* chosen) {
        std::vector<domain::Color> all = offered;
        if (chosen != nullptr && std::ranges::find(all, *chosen) == all.end())
        {
            all.insert(all.begin(), *chosen);
        }
        std::vector<Value> rows = {Value(Struct{{"id", text("")},
                                                {"name", text(pt ? "Autom\u00E1tica" : "Automatic")},
                                                {"color", Value(slint::Brush(m_look.tint))}})};
        for (const domain::Color& color : all)
        {
            rows.emplace_back(Struct{{"id", text(color.toHex())},
                                     {"name", text(color.toHex())},
                                     {"color", Value(slint::Brush(colorOf(color)))}});
        }
        return modelOf(std::move(rows));
    };
    panel->set_property("grounds", swatches(tint));
    panel->set_property("letters", swatches(letters));
    panel->set_property("ground", text(tint != nullptr ? tint->toHex() : std::string()));
    panel->set_property("letter", text(letters != nullptr ? letters->toHex() : std::string()));
    bool lines = false;
    bool names = false;
    for (std::size_t zone = 0; zone < 3; ++zone)
    {
        for (const domain::BarItem& item : zoneOf(bar, zone))
        {
            if (item.id == "dock" || item.id == "windows")
            {
                lines = lines || settingString(item, "icons", "color") == "line";
                names = names || settingBool(item, "labels", item.id == "windows");
            }
        }
    }
    panel->set_property("line-icons", Value(lines));
    panel->set_property("names", Value(names));
    panel->set_property("edge", text(edgeName(bar.position)));
    panel->set_property("reserve", Value(bar.mode == domain::BarMode::Reserve));
    panel->set_property("hides", Value(bar.autohide));
    panel->set_property("fits", Value(bar.length.fit));
}

} // namespace rmw::barapp

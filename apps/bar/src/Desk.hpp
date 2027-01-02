#pragma once

#include "BuiltUi.hpp"
#include "DeskFeeds.hpp"
#include "DeskWindow.hpp"
#include "Material.hpp"

#include "rmw/bar/Desk.hpp"
#include "rmw/bar/Plan.hpp"
#include "rmw/domain/MonitorSelector.hpp"

#include <slint-interpreter.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmw::barapp
{

// A monitor, for the widgets.
struct DeskScreen
{
    domain::MonitorFacts facts;
    bar::Rect work;
    double scale = 1.0;
};

// The widgets of the desktop: a card each (apps/bar/ui/desk.slint), over glass, where the rice puts them.
// They are changed right there: dragged to another place, stretched by their edges, restyled by a right click;
// each change goes to the rice's file.
class Desk
{
public:
    struct Host
    {
        // Changes the applied rice's widgets, `shown` being the ones on the screen now.
        std::function<void(std::vector<domain::DeskWidget> shown,
                           std::function<void(std::vector<domain::DeskWidget>&)> how)>
            edit;
        std::function<void()> addMore; // opens the panel with the widgets to add
    };

    explicit Desk(Host host);
    ~Desk();
    Desk(const Desk&) = delete;
    Desk& operator=(const Desk&) = delete;
    Desk(Desk&&) = delete;
    Desk& operator=(Desk&&) = delete;

    // The ones the plan has; those that are there as they should be stay. `again`: all of them anew.
    void show(const bar::Plan& plan, std::vector<DeskScreen> screens, bool again);
    // A new one of that kind, in the first free place.
    void add(std::string_view kind);
    void clear();
    [[nodiscard]] std::size_t count() const noexcept { return m_cards.size(); }

    // The widgets, each right over the desktop's icons: again when another window comes forward (Win+D brings
    // the desktop itself), now and while Explorer finishes with it.
    void settle();
    // While a card's component is being made, the window Slint asks for is its.
    [[nodiscard]] static bool wantsWindow() noexcept;
    [[nodiscard]] static std::unique_ptr<slint::platform::WindowAdapter> makeWindow();

private:
    struct Card
    {
        domain::DeskWidget widget;
        std::string key;       // what it was made from: another text, another card
        std::size_t index = 0; // in the plan's list, the ones of absent monitors counted
        int number = 0;        // among those of its kind
        std::size_t screen = 0;
        Ui instance;
        DeskWindow* window = nullptr;   // Slint owns it
        std::optional<Finish> finish;   // what its ground is made of; none: it has none
        PanelLook look;                 // its menu's and form's
        bar::DeskExtent extent;         // its room now, logical pixels
        bar::DeskFit fit;               // and how it is laid out there
        std::optional<domain::DeskSize> before; // the size it was stretched from, to go back to
        std::unique_ptr<DeskFeed> feed; // last: it goes before what it feeds
    };

    [[nodiscard]] std::unique_ptr<Card> make(const domain::DeskWidget& widget, std::size_t screen,
                                             int number);
    // `rests`: no; it is in the hand, and what takes its time to draw waits until it is let go of.
    void place(Card& card, const bar::Rect& rect, bool rests = true);
    void dress(Card& card); // its colors, by what is behind it
    void glaze(Card& card, bool rests = true); // the glass alone
    void moved(Card& card, const bar::Rect& rect);
    [[nodiscard]] bar::Rect moving(const Card& card, const bar::Rect& rect) const;
    void stretching(Card& card, const bar::Rect& from, unsigned edges, std::int32_t dx, std::int32_t dy);
    void stretched(Card& card);
    void resize(Card& card, domain::DeskSize size); // one of the three
    void menu(Card& card);
    void chosen(const Card* card, std::string_view id);
    void ask(Card& card, int what);
    void change(Card& card, const std::function<void(domain::DeskWidget&)>& how);
    void remake(Card& card);
    void remove(Card& card);
    [[nodiscard]] std::string keyOf(const domain::DeskWidget& widget, std::size_t screen) const;
    [[nodiscard]] std::size_t indexOf(const Card* card) const; // m_cards.size(): not there (anymore)
    void drop(std::unique_ptr<Card> card);
    [[nodiscard]] std::size_t screenAt(const bar::Rect& rect) const;
    [[nodiscard]] std::vector<bar::Rect> othersThan(const Card* card) const;
    [[nodiscard]] std::vector<domain::DeskWidget> widgets() const;
    void number();
    bool settleAll(); // whether they all were where they belong
    void settleUntilStill(std::uint64_t turn, int left);

    Host m_host;
    std::vector<DeskScreen> m_screens;
    std::vector<std::unique_ptr<Card>> m_cards;                       // in the plan's order
    std::vector<std::pair<std::size_t, domain::DeskWidget>> m_absent; // of monitors that are not there now
    std::optional<domain::Color> m_accent;                            // the rice's
    std::size_t m_glass = 0;                                          // Backdrop's subscription
    std::string m_language;
    std::uint64_t m_settling = 0;
    slint::Timer m_watch; // while the desktop is in front
    std::shared_ptr<int> m_alive = std::make_shared<int>(0); // what was put off asks for it
};

} // namespace rmw::barapp

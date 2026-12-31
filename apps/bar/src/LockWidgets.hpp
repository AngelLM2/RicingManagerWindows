#pragma once

#include "DeskFeeds.hpp"
#include "Glass.hpp"
#include "Offscreen.hpp"

#include "rmw/bar/Lock.hpp"
#include "rmw/bar/Plan.hpp"

#include <slint-interpreter.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace rmw::barapp
{

// The widgets of the lock screen (ADR-0032). Nothing of ours runs there: they are drawn here, off the screen,
// into the picture Windows shows, and the core puts it on. Drawn again when the look, the day, the person's
// photos, city or countdown, the monitor, or the weather change; the weather is looked at once an hour. The
// cards are there only while a picture is being made. UI thread.
class LockWidgets
{
public:
    // The main monitor.
    struct Screen
    {
        bar::LockCanvas canvas;
        void* monitor = nullptr; // HMONITOR
    };

    explicit LockWidgets(std::filesystem::path dataDirectory);
    ~LockWidgets();
    LockWidgets(const LockWidgets&) = delete;
    LockWidgets& operator=(const LockWidgets&) = delete;
    LockWidgets(LockWidgets&&) = delete;
    LockWidgets& operator=(LockWidgets&&) = delete;

    // What the plan has of them; the same as before does nothing.
    void show(const bar::LockPlan& plan, const Screen& screen, const std::string& language);

private:
    // What they are drawn on: a picture file, or one color.
    struct Ground
    {
        std::wstring file;
        domain::Color color{0, 0, 0, 255};
        SmallPicture tiny; // it, a few pixels: for the glass
    };
    struct Card
    {
        domain::DeskWidget widget;
        bar::Rect rect; // in the picture
        std::uint32_t factor = 1;
        std::unique_ptr<OffscreenView> view;
        std::unique_ptr<DeskFeed> feed; // last: it goes before what it feeds
    };
    // A card as it was drawn, with the shadow around it (premultiplied, 0xAARRGGBB).
    struct Shot
    {
        std::int32_t left = 0;
        std::int32_t top = 0;
        std::int32_t width = 0;
        std::vector<std::uint32_t> pixels;
    };

    void soon(std::chrono::milliseconds after); // drawn again whatever it shows now
    void look();                                // whether there is something to draw
    void begin();
    void layOut(); // the cards, each in its place
    void wait();   // for what they show
    [[nodiscard]] Shot shoot(Card& card) const;
    void finish(std::vector<Shot> shots);
    void drawn(bool worked);
    void letGo(); // the cards, and what is being drawn
    void later(); // when to look again
    // Drawn today, and not too long ago for what the weather says.
    [[nodiscard]] bool fresh() const;
    [[nodiscard]] bool hasWeather() const;
    [[nodiscard]] std::string gist() const;
    [[nodiscard]] static std::string personalOf(const bar::LockPlan& plan);

    std::filesystem::path m_data;
    std::optional<bar::LockPlan> m_plan;
    std::string m_key; // the plan, the monitor and the language it was last asked for
    Screen m_screen;
    std::string m_personal; // what they show of the person's own
    std::shared_ptr<const slint::interpreter::ComponentDefinition> m_definition;

    bool m_asked = false; // something changed: drawn whatever it shows
    std::uint64_t m_job = 0;
    std::vector<domain::DeskWidget> m_widgets; // the ones with something to show, as far as is known
    std::optional<Ground> m_ground;
    GlassPicture m_glass;
    std::vector<Card> m_cards;
    std::chrono::steady_clock::time_point m_since; // the cards are there
    int m_warm = 0;         // drawn that many times, for what moves in them to come to rest
    bool m_missing = false; // the weather did not come

    std::string m_drawnDay;
    std::string m_drawnGist;
    std::chrono::steady_clock::time_point m_drawnAt;

    std::size_t m_subscription = 0; // Personal's
    slint::Timer m_next;
    slint::Timer m_waiting;
    std::shared_ptr<int> m_alive = std::make_shared<int>(0); // what comes back from other threads asks for it
};

} // namespace rmw::barapp

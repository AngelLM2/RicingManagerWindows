// A widget of the desktop, stretched by its edges.

#include "rmw/bar/Desk.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace
{

using rmw::bar::DeskExtent;
using rmw::bar::Rect;
using rmw::bar::stretched;
using rmw::domain::DeskSize;
using rmw::domain::DeskWidget;

constexpr unsigned kLeft = rmw::bar::DeskEdgeLeft;
constexpr unsigned kTop = rmw::bar::DeskEdgeTop;
constexpr unsigned kRight = rmw::bar::DeskEdgeRight;
constexpr unsigned kBottom = rmw::bar::DeskEdgeBottom;
const Rect kWork{0, 0, 1920, 1032};

TEST(DeskStretch, TheEdgesCanBeTaken)
{
    const Rect rect{100, 100, 428, 256};
    const auto at = [&](std::int32_t x, std::int32_t y) { return rmw::bar::deskEdgesAt(rect, x, y, 1.0); };
    EXPECT_EQ(at(264, 178), 0U) << "its middle moves it";
    EXPECT_EQ(at(103, 178), kLeft);
    EXPECT_EQ(at(425, 178), kRight);
    EXPECT_EQ(at(264, 101), kTop);
    EXPECT_EQ(at(264, 254), kBottom);
    EXPECT_EQ(at(264, 240), 0U) << "past the band";
    EXPECT_EQ(at(414, 244), kRight | kBottom) << "a corner is larger";
    EXPECT_EQ(at(112, 112), kLeft | kTop);
    EXPECT_EQ(at(99, 178), 0U) << "outside";
    EXPECT_EQ(at(428, 178), 0U);
    EXPECT_EQ(rmw::bar::deskEdgesAt(rect, 417, 178, 1.5), kRight) << "as wide to the hand at 150%";
}

TEST(DeskStretch, TheOppositeEdgeStaysPut)
{
    const Rect from{600, 400, 928, 556};
    EXPECT_EQ(stretched(from, kRight, 90, 50, "tasks", {}, kWork, 1.0), (Rect{600, 400, 1018, 556}));
    EXPECT_EQ(stretched(from, kLeft, -90, 50, "tasks", {}, kWork, 1.0), (Rect{510, 400, 928, 556}));
    EXPECT_EQ(stretched(from, kTop, 50, -70, "tasks", {}, kWork, 1.0), (Rect{600, 330, 928, 556}));
    EXPECT_EQ(stretched(from, kBottom | kRight, 40, 60, "tasks", {}, kWork, 1.0), (Rect{600, 400, 968, 616}));
    // No further than the kind and the screen allow.
    EXPECT_EQ(stretched(from, kLeft, 400, 0, "tasks", {}, kWork, 1.0), (Rect{772, 400, 928, 556}));
    EXPECT_EQ(stretched(from, kRight, 900, 0, "tasks", {}, kWork, 1.0).width(), 656);
    EXPECT_EQ(stretched(from, kBottom, 0, 4'000, "tasks", {}, kWork, 1.0).bottom, 1032);
    for (const std::string_view kind : {"clock", "study"})
    {
        EXPECT_EQ(stretched(from, kBottom, 0, 4'000, kind, {}, kWork, 1.0).height(), 500) << kind;
    }
}

TEST(DeskStretch, StopsAtTheSizesAndAtTheOthers)
{
    const Rect from{600, 400, 928, 556};
    EXPECT_EQ(stretched(from, kBottom, 0, 165, "tasks", {}, kWork, 1.0).height(), 328) << "the large one's";
    EXPECT_EQ(stretched(from, kBottom, 0, 150, "tasks", {}, kWork, 1.0).height(), 306) << "not from that far";
    const std::array<Rect, 1> beside{Rect{1000, 380, 1156, 600}};
    EXPECT_EQ(stretched(from, kRight, 60, 0, "tasks", beside, kWork, 1.0).right, 984)
        << "the space between two";
    EXPECT_EQ(stretched(from, kBottom, 0, 39, "tasks", beside, kWork, 1.0).bottom, 600) << "as low as it";
    const std::array<Rect, 1> far{Rect{1600, 900, 1756, 1000}};
    EXPECT_EQ(stretched(from, kRight, 60, 0, "tasks", far, kWork, 1.0).right, 988);
}

TEST(DeskStretch, ASquareStaysOne)
{
    const Rect from{600, 400, 756, 556};
    const Rect wide = stretched(from, kRight, 60, 0, "water", {}, kWork, 1.0);
    EXPECT_EQ(wide, (Rect{600, 400, 816, 616}));
    const Rect corner = stretched(from, kLeft | kTop, -20, -80, "moon", {}, kWork, 1.0);
    EXPECT_EQ(corner, (Rect{520, 320, 756, 556}));
    EXPECT_EQ(stretched(from, kRight, 900, 0, "eyes", {}, kWork, 1.0).width(), 328);
    // At the bottom of the screen it grows upward instead of out of it.
    const Rect low = stretched({600, 860, 756, 1016}, kRight, 100, 0, "water", {}, kWork, 1.0);
    EXPECT_EQ(low.bottom, 1032);
    EXPECT_EQ(low.width(), low.height());
}

TEST(DeskStretch, IsTheSameWhenItComesBackFromTheFile)
{
    for (const double scale : {1.0, 1.25, 1.5, 1.75, 2.0})
    {
        const auto px = [scale](double length) { return static_cast<std::int32_t>((length * scale) + 0.5); };
        const Rect from{px(100), px(80), px(100) + px(328), px(80) + px(156)};
        for (const std::int32_t by : {17, 33, 61, 97, 140, 203})
        {
            const Rect to = stretched(from, kRight | kBottom, by, by / 2, "tasks", {}, kWork, scale);
            DeskWidget widget;
            widget.kind = "tasks";
            rmw::bar::setDeskExtent(widget, to, scale);
            widget.x = 100;
            widget.y = 80;
            EXPECT_EQ(rmw::bar::deskRect(widget, kWork, scale), to) << scale << ' ' << by;
        }
    }
}

TEST(DeskStretch, SaysTheNearestSizeToo)
{
    DeskWidget widget;
    widget.kind = "tasks";
    rmw::bar::setDeskExtent(widget, {0, 0, 340, 700}, 1.0);
    EXPECT_EQ(widget.size, DeskSize::Large);
    EXPECT_EQ(widget.width, 340);
    EXPECT_EQ(widget.height, 700);
    rmw::bar::setDeskExtent(widget, {0, 0, 170, 180}, 1.0);
    EXPECT_EQ(widget.size, DeskSize::Small);
    // One of the three exactly is that one, and nothing else is written.
    rmw::bar::setDeskExtent(widget, {0, 0, 492, 234}, 1.5);
    EXPECT_EQ(widget.size, DeskSize::Medium);
    EXPECT_FALSE(widget.width.has_value() || widget.height.has_value());
    // What a hand wrote is kept within what the kind allows, and within the screen.
    widget.width = 9'000;
    widget.height = 3;
    EXPECT_EQ(rmw::bar::deskExtent(widget), (DeskExtent{656.0, 156.0}));
    widget.height = 3'000;
    EXPECT_EQ(rmw::bar::deskRect(widget, {0, 0, 1366, 728}, 1.0).height(), 728);
    widget.kind = "moon";
    widget.width = 300;
    widget.height = 200;
    EXPECT_EQ(rmw::bar::deskExtent(widget), (DeskExtent{200.0, 200.0}));
}

TEST(DeskStretch, OnlyWhatIsNoListGrowsItsWords)
{
    for (const std::string_view kind : {"tasks", "habits", "note", "photos"})
    {
        EXPECT_EQ(rmw::bar::deskFit(kind, {600.0, 700.0}).zoom, 1.0) << kind;
    }
    // The three sizes are what they always were.
    for (const std::string_view kind : {"clock", "weather", "water", "tasks"})
    {
        for (const auto size : {DeskSize::Small, DeskSize::Medium, DeskSize::Large})
        {
            const auto fit = rmw::bar::deskFit(kind, rmw::bar::deskExtent(size));
            EXPECT_EQ(fit.layout, size);
            EXPECT_EQ(fit.zoom, 1.0);
        }
    }
    const auto large = rmw::bar::deskFit("clock", {492.0, 492.0});
    EXPECT_EQ(large.layout, DeskSize::Large);
    EXPECT_NEAR(large.zoom, 1.5, 1e-9);
    EXPECT_EQ(rmw::bar::deskFit("clock", {500.0, 156.0}).zoom, 1.0) << "no higher: no larger";
    EXPECT_EQ(rmw::bar::deskFit("water", {220.0, 220.0}).layout, DeskSize::Small);
}

} // namespace

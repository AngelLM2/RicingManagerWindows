#include "rmw/domain/RiceParser.hpp"
#include "rmw/domain/RiceWriter.hpp"
#include "rmw/tiling/Desktop.hpp"
#include "rmw/tiling/Layout.hpp"
#include "rmw/tiling/Plan.hpp"
#include "rmw/tiling/Workspace.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

namespace
{

using namespace rmw::tiling;
using rmw::domain::TilingCommand;

const Rect kArea{0, 0, 1920, 1040};
const LayoutOptions kNoGaps{0, 0, 0.5};

bool overlap(const Rect& a, const Rect& b)
{
    return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}

bool has(const std::vector<WindowId>& list, WindowId window)
{
    return std::ranges::find(list, window) != list.end();
}

TEST(TilingLayout, DwindleHalvesAndTurns)
{
    const auto one = arrange(LayoutKind::Dwindle, kArea, 1, kNoGaps);
    EXPECT_EQ(one, (std::vector<Rect>{kArea}));
    const auto three = arrange(LayoutKind::Dwindle, kArea, 3, kNoGaps);
    ASSERT_EQ(three.size(), 3u);
    EXPECT_EQ(three[0], (Rect{0, 0, 960, 1040}));   // the left half
    EXPECT_EQ(three[1], (Rect{960, 0, 1920, 520})); // the right half, cut across
    EXPECT_EQ(three[2], (Rect{960, 520, 1920, 1040}));
}

TEST(TilingLayout, GapsAtTheEdgesAndBetween)
{
    const LayoutOptions gaps{10, 6, 0.5};
    const auto two = arrange(LayoutKind::Columns, kArea, 2, gaps);
    ASSERT_EQ(two.size(), 2u);
    EXPECT_EQ(two[0].left, 10);
    EXPECT_EQ(two[0].top, 10);
    EXPECT_EQ(two[1].right, 1910);
    EXPECT_EQ(two[1].bottom, 1030);
    EXPECT_EQ(two[1].left - two[0].right, 6);
    EXPECT_EQ(two[0].width() + two[1].width(), 1900 - 6); // the room, shared to the pixel
}

TEST(TilingLayout, MasterStackAndColumnsAndMonocle)
{
    const LayoutOptions options{0, 0, 0.6};
    const auto stack = arrange(LayoutKind::MasterStack, kArea, 4, options);
    ASSERT_EQ(stack.size(), 4u);
    EXPECT_EQ(stack[0], (Rect{0, 0, 1152, 1040})); // 60%
    EXPECT_EQ(stack[1].left, 1152);
    EXPECT_EQ(stack[3].bottom, 1040);
    EXPECT_EQ(stack[1].height() + stack[2].height() + stack[3].height(), 1040);

    const auto columns = arrange(LayoutKind::Columns, kArea, 3, kNoGaps);
    EXPECT_EQ(columns[0].width() + columns[1].width() + columns[2].width(), 1920);

    const auto monocle = arrange(LayoutKind::Monocle, kArea, 3, kNoGaps);
    EXPECT_TRUE(std::ranges::all_of(monocle, [](const Rect& r) { return r == kArea; }));
    EXPECT_TRUE(arrange(LayoutKind::Floating, kArea, 3, kNoGaps).empty());
    EXPECT_TRUE(arrange(LayoutKind::Dwindle, kArea, 0, kNoGaps).empty());
    EXPECT_TRUE(arrange(LayoutKind::Dwindle, Rect{5, 5, 5, 900}, 2, kNoGaps).empty()); // no room at all
}

TEST(TilingLayout, ManyWindowsNeverOverlapNorLeaveTheArea)
{
    const LayoutOptions gaps{8, 8, 0.55};
    for (const auto layout :
         {LayoutKind::Dwindle, LayoutKind::MasterStack, LayoutKind::Columns, LayoutKind::Grid,
          LayoutKind::Rows, LayoutKind::Center, LayoutKind::Top, LayoutKind::Accordion, LayoutKind::Own})
    {
        for (std::size_t count = 1; count <= 40; ++count)
        {
            const auto rects = arrange(layout, kArea, count, gaps);
            ASSERT_EQ(rects.size(), count);
            for (std::size_t i = 0; i < count; ++i)
            {
                const std::string where{rmw::domain::toString(layout)};
                EXPECT_FALSE(rects[i].empty()) << where << " " << count;
                EXPECT_GE(rects[i].left, kArea.left);
                EXPECT_LE(rects[i].right, kArea.right);
                EXPECT_GE(rects[i].top, kArea.top);
                EXPECT_LE(rects[i].bottom, kArea.bottom);
                for (std::size_t j = i + 1; j < count; ++j)
                {
                    EXPECT_FALSE(overlap(rects[i], rects[j]))
                        << where << " " << count << ": " << i << " " << j;
                }
            }
        }
    }
    // A tiny area: still something for everyone.
    EXPECT_EQ(arrange(LayoutKind::Dwindle, Rect{0, 0, 10, 10}, 6, gaps).size(), 6u);
}

TEST(TilingLayout, WindowsThatKeepAMinimumGetRoom)
{
    // Columns: the middle one keeps 1000 px, the others share the rest.
    const std::vector<Size> middle = {{}, {1000, 0}, {}};
    const auto columns = arrange(LayoutKind::Columns, kArea, 3, kNoGaps, middle);
    ASSERT_EQ(columns.size(), 3u);
    EXPECT_EQ(columns[1].width(), 1000);
    EXPECT_EQ(columns[0].width(), 460);
    EXPECT_EQ(columns[2].right, 1920);

    // Master and stack: a stack that needs 1200 px narrows the master (60% would leave it 768).
    const std::vector<Size> wideStack = {{}, {1200, 0}, {}};
    const auto stack = arrange(LayoutKind::MasterStack, kArea, 3, LayoutOptions{0, 0, 0.6}, wideStack);
    ASSERT_EQ(stack.size(), 3u);
    EXPECT_EQ(stack[0].width(), 720);
    EXPECT_EQ(stack[1].width(), 1200);

    // Dwindle: the last one needs 700 px of height; the one above it gives them up.
    const std::vector<Size> tall = {{}, {}, {0, 700}};
    const auto dwindle = arrange(LayoutKind::Dwindle, kArea, 3, kNoGaps, tall);
    ASSERT_EQ(dwindle.size(), 3u);
    EXPECT_EQ(dwindle[2].height(), 700);
    EXPECT_EQ(dwindle[1].height(), 340);
    EXPECT_FALSE(overlap(dwindle[1], dwindle[2]));

    // Two that cannot both fit: shared in proportion, never more than the room, never overlapping.
    const std::vector<Size> both = {{1200, 0}, {1200, 0}};
    const auto shared = arrange(LayoutKind::Columns, kArea, 2, kNoGaps, both);
    ASSERT_EQ(shared.size(), 2u);
    EXPECT_EQ(shared[0].width(), 960);
    EXPECT_EQ(shared[1].right, 1920);

    // No minimum known: exactly as before.
    EXPECT_EQ(arrange(LayoutKind::Dwindle, kArea, 5, kNoGaps, std::vector<Size>(5)),
              arrange(LayoutKind::Dwindle, kArea, 5, kNoGaps));
}

TEST(TilingLayout, AWindowLargerThanItsSlotStaysOnTheScreen)
{
    // It grows from its slot, and back inside the area when that passes the edge.
    EXPECT_EQ(fitted(Rect{1500, 600, 1900, 1000}, Size{600, 500}, kArea), (Rect{1320, 540, 1920, 1040}));
    EXPECT_EQ(fitted(Rect{10, 10, 400, 300}, Size{200, 100}, kArea), (Rect{10, 10, 400, 300})); // it fits
    EXPECT_EQ(fitted(Rect{100, 100, 500, 500}, Size{2500, 0}, kArea).left, 0); // wider than the screen
}

TEST(TilingLayout, AWindowSlidesIntoPlace)
{
    const Rect from{2000, 0, 2960, 1040}; // off to the right: a workspace coming in
    const Rect to{960, 0, 1920, 1040};
    EXPECT_EQ(slideFrame(from, to, 0.0), from);
    EXPECT_EQ(slideFrame(from, to, 1.0), to);
    EXPECT_EQ(slideFrame(from, to, 7.5), to);
    // Fast first, then slowing: well past the middle at half the time (ease-out).
    const Rect half = slideFrame(from, to, 0.5);
    EXPECT_LT(half.left, (from.left + to.left) / 2);
    EXPECT_GT(half.left, to.left);
    EXPECT_EQ(half.width(), 960);
    // Its size too, a little at every step: it never goes small first and grows with a jump at the end.
    int before = 400;
    for (double t = 0.1; t < 0.8; t += 0.1)
    {
        const int width = slideFrame(Rect{0, 0, 400, 300}, Rect{100, 0, 1100, 800}, t).width();
        EXPECT_GT(width, before);
        before = width;
    }
    // Two side by side keep the space between them all the way.
    for (double t = 0.0; t <= 1.0; t += 0.05)
    {
        const Rect left = slideFrame(Rect{0, 0, 1000, 800}, Rect{0, 0, 500, 800}, t);
        const Rect right = slideFrame(Rect{1010, 0, 1920, 800}, Rect{510, 0, 1920, 800}, t);
        EXPECT_NEAR(right.left - left.right, 10, 1);
    }
}

TEST(TilingLayout, NeighborsByDirection)
{
    // The three of DwindleHalvesAndTurns: left half, top right, bottom right.
    const auto rects = arrange(LayoutKind::Dwindle, kArea, 3, kNoGaps);
    EXPECT_EQ(neighbor(rects, 0, Direction::Right), 1u); // the nearer across
    EXPECT_EQ(neighbor(rects, 1, Direction::Down), 2u);
    EXPECT_EQ(neighbor(rects, 2, Direction::Up), 1u);
    EXPECT_EQ(neighbor(rects, 2, Direction::Left), 0u);
    EXPECT_FALSE(neighbor(rects, 0, Direction::Left).has_value());
    EXPECT_FALSE(neighbor(rects, 1, Direction::Up).has_value());
    EXPECT_FALSE(neighbor(rects, 9, Direction::Up).has_value());
}

TEST(TilingLayout, TheNextLayoutSkipsFloating)
{
    // All of them once, and around again.
    std::vector<LayoutKind> seen;
    for (LayoutKind now = LayoutKind::Dwindle; std::ranges::find(seen, now) == seen.end();
         now = nextLayout(now))
    {
        seen.push_back(now);
    }
    EXPECT_EQ(seen.size(), static_cast<std::size_t>(rmw::domain::kTilingLayoutCount - 1));
    EXPECT_EQ(nextLayout(seen.back()), LayoutKind::Dwindle);
    EXPECT_EQ(nextLayout(LayoutKind::Floating), LayoutKind::Dwindle);
}

TEST(TilingWorkspace, WindowsComeGoFloatAndTradePlaces)
{
    Workspace workspace;
    workspace.add(1);
    workspace.add(2);
    workspace.add(3);
    EXPECT_EQ(workspace.focused(), 3u);
    EXPECT_EQ(workspace.tiled(), (std::vector<WindowId>{1, 2, 3}));
    // Floating: out of the layout, still known.
    workspace.toggleFloating(2);
    EXPECT_EQ(workspace.tiled(), (std::vector<WindowId>{1, 3}));
    EXPECT_EQ(workspace.windows().size(), 3u);
    EXPECT_EQ(workspace.placements(kArea, kNoGaps).size(), 2u);
    workspace.toggleFloating(2);
    // The first window and its right neighbor trade places.
    EXPECT_TRUE(workspace.exchange(1, Direction::Right, kArea, kNoGaps));
    EXPECT_EQ(workspace.tiled().front(), 2u);
    EXPECT_FALSE(workspace.exchange(2, Direction::Left, kArea, kNoGaps));
    EXPECT_TRUE(workspace.exchange(2, 3)); // dragged onto another
    EXPECT_EQ(workspace.tiled().front(), 3u);
    EXPECT_FALSE(workspace.exchange(3, 99));
    workspace.promote(2);
    EXPECT_EQ(workspace.tiled().front(), 2u);
    // A closed window: the newest left gets the focus.
    workspace.focus(3);
    EXPECT_TRUE(workspace.remove(3));
    EXPECT_FALSE(workspace.remove(3));
    EXPECT_EQ(workspace.focused(), workspace.tiled().back());
    EXPECT_FALSE(workspace.contains(3));
}

TEST(TilingWorkspace, MonocleGoesBackToWhatItWas)
{
    Workspace workspace(LayoutKind::MasterStack);
    workspace.add(1);
    workspace.add(2);
    workspace.toggleMonocle();
    EXPECT_EQ(workspace.layout(), LayoutKind::Monocle);
    // In monocle, left and right go through the windows in order.
    EXPECT_EQ(workspace.neighborOf(1, Direction::Right, kArea, kNoGaps), 2u);
    EXPECT_FALSE(workspace.neighborOf(1, Direction::Left, kArea, kNoGaps).has_value());
    workspace.toggleMonocle();
    EXPECT_EQ(workspace.layout(), LayoutKind::MasterStack);
    workspace.cycleLayout();
    EXPECT_EQ(workspace.layout(), nextLayout(LayoutKind::MasterStack));
}

TEST(TilingLayout, TheGridGivesEveryWindowTheSameSize)
{
    const LayoutOptions gaps{8, 8, 0.55};
    for (const Rect area : {kArea, Rect{0, 0, 1080, 1880}, Rect{0, 0, 3440, 1400}})
    {
        for (std::size_t count = 1; count <= 16; ++count)
        {
            const auto rects = arrange(LayoutKind::Grid, area, count, gaps);
            ASSERT_EQ(rects.size(), count);
            for (const Rect& rect : rects)
            {
                EXPECT_NEAR(rect.width(), rects[0].width(), 2) << count;
                EXPECT_NEAR(rect.height(), rects[0].height(), 2) << count;
            }
        }
    }
    // Four: two by two. Five: the last row in the middle.
    const auto four = arrange(LayoutKind::Grid, kArea, 4, kNoGaps);
    EXPECT_EQ(four[3], (Rect{960, 520, 1920, 1040}));
    const auto five = arrange(LayoutKind::Grid, kArea, 5, kNoGaps);
    EXPECT_NEAR(five[3].left, 1920 - five[4].right, 1);
}

TEST(TilingLayout, TheOtherShapes)
{
    const auto rows = arrange(LayoutKind::Rows, kArea, 2, kNoGaps);
    EXPECT_EQ(rows[1], (Rect{0, 520, 1920, 1040}));
    // The first in the middle, the next ones at its left and its right.
    const auto center = arrange(LayoutKind::Center, kArea, 4, kNoGaps);
    EXPECT_EQ(center[0], (Rect{480, 0, 1440, 1040}));
    EXPECT_EQ(center[1].left, 0);
    EXPECT_EQ(center[2].right, 1920);
    EXPECT_EQ(center[3].bottom, 1040);
    const auto top = arrange(LayoutKind::Top, kArea, 3, kNoGaps);
    EXPECT_EQ(top[0], (Rect{0, 0, 1920, 520}));
    EXPECT_EQ(top[2], (Rect{960, 520, 1920, 1040}));
    // The one in focus wide open.
    LayoutOptions options{0, 0, 0.6};
    options.focused = 1;
    const auto open = arrange(LayoutKind::Accordion, kArea, 3, options);
    EXPECT_EQ(open[1].width(), 1152);
    EXPECT_EQ(open[0].width(), open[2].width());
}

TEST(TilingLayout, ThePlacesThePersonDrew)
{
    const auto drawn = rmw::domain::splitsFromText("20 | 60 | 20(50 - 50)");
    ASSERT_TRUE(drawn.has_value()) << drawn.error().toString();
    LayoutOptions options{0, 0, 0.5};
    options.own = &*drawn;
    const auto four = arrange(LayoutKind::Own, kArea, 4, options);
    EXPECT_EQ(four[1], (Rect{384, 0, 1536, 1040}));
    EXPECT_EQ(four[3], (Rect{1536, 520, 1920, 1040}));
    // Fewer windows: the first places, which share all of the screen. More: the largest is cut.
    const auto two = arrange(LayoutKind::Own, kArea, 2, options);
    EXPECT_EQ(two[0], (Rect{0, 0, 480, 1040}));
    EXPECT_EQ(two[1], (Rect{480, 0, 1920, 1040}));
    const auto five = arrange(LayoutKind::Own, kArea, 5, options);
    EXPECT_EQ(five[4].width(), 576);

    // Drawing them: the lines between, and a place cut in two.
    const auto cuts = cutsOf(*drawn, kArea);
    ASSERT_EQ(cuts.size(), 3u);
    EXPECT_EQ(cuts[1].line, (Rect{1536, 0, 1536, 1040}));
    EXPECT_EQ(cuts[1].place, 1u);
    EXPECT_FALSE(cuts[2].sideBySide);
    auto changed = *drawn;
    EXPECT_TRUE(pull(changed, kArea, kNoGaps, {}, cuts[1].place, Direction::Right, -192));
    EXPECT_TRUE(cutPlace(changed, 0, false));
    EXPECT_EQ(rmw::domain::toString(changed), "20(50 - 50) | 50 | 30(50 - 50)");

    EXPECT_EQ(rmw::domain::toString(*drawn), "20 | 60 | 20(50 - 50)");
    EXPECT_EQ(rmw::domain::toString(*rmw::domain::splitsFromText(" 3|1 ")), "75 | 25");
    EXPECT_EQ(rmw::domain::toString(*rmw::domain::splitsFromText("100")), "100");
    for (const char* bad :
         {"", "50 |", "50 | 50 - 50", "0 | 100", "50(50 | 50", "a | b", "50 50", "nan | 1", "50 | 50)",
          "1(1(1(1(1(1(1(1(1(1(1|1))))))))))", "1|1|1|1|1|1|1|1|1|1|1|1|1|1|1|1|1"})
    {
        EXPECT_FALSE(rmw::domain::splitsFromText(bad).has_value()) << bad;
    }
}

TEST(TilingWorkspace, PulledEdgesStayWhereThePersonPutThem)
{
    Workspace workspace(LayoutKind::Dwindle);
    for (const WindowId id : {1, 2, 3})
    {
        workspace.add(id);
    }
    // The left half, top right, bottom right. The first one's right edge goes 200 further.
    const Rect half{0, 0, 960, 1040};
    ASSERT_TRUE(workspace.resize(1, half, {0, 0, 1160, 1040}, kArea, kNoGaps));
    auto at = workspace.placements(kArea, kNoGaps);
    EXPECT_EQ(at[0].second, (Rect{0, 0, 1160, 1040}));
    EXPECT_EQ(at[1].second, (Rect{1160, 0, 1920, 520}));
    // A corner: both edges at once.
    ASSERT_TRUE(workspace.resize(3, {1160, 520, 1920, 1040}, {1060, 420, 1920, 1040}, kArea, kNoGaps));
    at = workspace.placements(kArea, kNoGaps);
    EXPECT_EQ(at[0].second.right, 1060);
    EXPECT_EQ(at[1].second, (Rect{1060, 0, 1920, 420}));
    // The screen's edge does not move; nor does one past what the other can give.
    EXPECT_FALSE(workspace.resize(1, {0, 0, 1060, 1040}, {50, 0, 1060, 1040}, kArea, kNoGaps));
    ASSERT_TRUE(workspace.resize(1, {0, 0, 1060, 1040}, {0, 0, 5000, 1040}, kArea, kNoGaps));
    EXPECT_EQ(workspace.placements(kArea, kNoGaps)[1].second.width(), 120);
    ASSERT_TRUE(workspace.resize(1, {0, 0, 1800, 1040}, {0, 0, 1200, 1040}, kArea, kNoGaps));

    // One more window and one less: the rest stays as the person left it.
    workspace.add(4);
    EXPECT_TRUE(workspace.changed());
    at = workspace.placements(kArea, kNoGaps);
    EXPECT_EQ(at[0].second.width(), 1200);
    EXPECT_EQ(at[3].second.right, 1920);
    workspace.remove(3);
    at = workspace.placements(kArea, kNoGaps);
    ASSERT_EQ(at.size(), 3u);
    EXPECT_EQ(at[0].second.width(), 1200);
    EXPECT_EQ(at[2].first, 4u);
    EXPECT_EQ(at[2].second.bottom, 1040);
    // Another layout starts clean.
    workspace.setLayout(LayoutKind::Columns);
    EXPECT_FALSE(workspace.changed());
    ASSERT_TRUE(workspace.resize(1, {0, 0, 640, 1040}, {0, 0, 940, 1040}, kArea, kNoGaps));
    workspace.add(5);
    at = workspace.placements(kArea, kNoGaps);
    EXPECT_EQ(at[3].second.width(), 480); // a fair share, the others in the proportion they had
    EXPECT_EQ(at[0].second.width(), 705);
}

TEST(TilingWorkspace, AWindowGoesBesideTheOneItIsDroppedOn)
{
    Workspace workspace(LayoutKind::Columns);
    for (const WindowId id : {1, 2, 3})
    {
        workspace.add(id);
    }
    // The first, under the third.
    ASSERT_TRUE(workspace.dock(1, 3, Direction::Down, kArea, kNoGaps));
    const auto at = workspace.placements(kArea, kNoGaps);
    EXPECT_EQ(at[1].second, (Rect{0, 0, 960, 1040}));
    EXPECT_EQ(at[2].second, (Rect{960, 0, 1920, 520}));
    EXPECT_EQ(at[0].second, (Rect{960, 520, 1920, 1040}));
    EXPECT_FALSE(workspace.dock(1, 1, Direction::Down, kArea, kNoGaps));
    EXPECT_FALSE(workspace.dock(1, 9, Direction::Down, kArea, kNoGaps));

    std::optional<Direction> side;
    const Rect slot{100, 100, 1100, 900};
    EXPECT_EQ(landing(slot, 600, 500, side), slot);
    EXPECT_FALSE(side.has_value());
    EXPECT_EQ(landing(slot, 150, 500, side), (Rect{100, 100, 600, 900}));
    EXPECT_EQ(side, Direction::Left);
    EXPECT_EQ(landing(slot, 600, 880, side), (Rect{100, 500, 1100, 900}));
    EXPECT_EQ(side, Direction::Down);
}

TEST(TilingWorkspace, AMinimizedWindowComesBackToItsPlace)
{
    Workspace workspace(LayoutKind::Columns);
    for (const WindowId id : {1, 2, 3})
    {
        workspace.add(id);
    }
    EXPECT_TRUE(workspace.remove(1, true));
    workspace.add(1);
    EXPECT_EQ(workspace.tiled(), (std::vector<WindowId>{1, 2, 3}));
    // What the person arranged is there again too.
    ASSERT_TRUE(workspace.resize(1, {0, 0, 640, 1040}, {0, 0, 900, 1040}, kArea, kNoGaps));
    ASSERT_TRUE(workspace.dock(3, 2, Direction::Down, kArea, kNoGaps));
    const auto arranged = workspace.placements(kArea, kNoGaps);
    EXPECT_TRUE(workspace.remove(1, true));
    EXPECT_NE(workspace.placements(kArea, kNoGaps).size(), arranged.size());
    workspace.add(1);
    EXPECT_EQ(workspace.placements(kArea, kNoGaps), arranged);
    workspace.straighten();
    EXPECT_TRUE(workspace.remove(2)); // closed: a new one comes last
    workspace.add(2);
    EXPECT_EQ(workspace.tiled(), (std::vector<WindowId>{1, 3, 2}));
}

std::vector<Monitor> twoMonitors()
{
    return {Monitor{R"(\\.\DISPLAY1)", kArea, Rect{0, 0, 1920, 1080}, 1.0},
            Monitor{R"(\\.\DISPLAY2)", Rect{1920, 0, 3200, 1024}, Rect{1920, 0, 3200, 1024}, 1.0}};
}

TEST(TilingDesktop, EachMonitorShowsOneOfItsWorkspaces)
{
    Desktop desktop(4, LayoutKind::Dwindle);
    EXPECT_TRUE(desktop.setMonitors(twoMonitors()).show.empty());
    EXPECT_EQ(desktop.add(1, 0).focus, 1u);
    desktop.add(2, 0);
    desktop.add(3, 1);
    // A rule's workspace that is not shown: the window hides at once.
    const auto ruled = desktop.add(4, 0, 2);
    EXPECT_EQ(ruled.hide, std::vector<WindowId>{4});
    EXPECT_FALSE(desktop.shown(4));
    EXPECT_EQ(desktop.occupied(0), 0b101u);
    EXPECT_EQ(desktop.placements(kNoGaps).size(), 3u); // 1, 2 and 3: the shown ones

    // Workspace 3 on the first monitor: 1 and 2 hide, 4 shows and takes the focus; the second
    // monitor does not change.
    const auto go = desktop.goTo(0, 2);
    EXPECT_EQ(go.hide, (std::vector<WindowId>{1, 2}));
    EXPECT_EQ(go.show, std::vector<WindowId>{4});
    EXPECT_EQ(go.focus, 4u);
    EXPECT_TRUE(desktop.shown(3));
    EXPECT_EQ(desktop.active(0), 2);
    // The same one again: nothing to hide or show.
    EXPECT_TRUE(desktop.goTo(0, 2).hide.empty());
    EXPECT_TRUE(desktop.goTo(0, 9).show.empty()); // out of range

    // Send the focused window to workspace 1 (not shown): it hides.
    const auto sent = desktop.sendTo(4, 0);
    EXPECT_EQ(sent.hide, std::vector<WindowId>{4});
    EXPECT_EQ(desktop.find(4), (Place{0, 0}));
    // Across monitors: into the other one's shown workspace.
    const auto moved = desktop.moveToMonitor(3, 0);
    EXPECT_EQ(moved.focus, 3u);
    EXPECT_EQ(desktop.find(3), (Place{0, 2}));
    EXPECT_EQ(desktop.monitorToward(0, Direction::Right), 1u);
    EXPECT_FALSE(desktop.monitorToward(0, Direction::Left).has_value());

    EXPECT_TRUE(desktop.remove(1));
    EXPECT_FALSE(desktop.remove(1));
    EXPECT_EQ(desktop.all().size(), 3u);
}

TEST(TilingDesktop, MonitorsAndWorkspacesThatGoAway)
{
    Desktop desktop(4, LayoutKind::Columns);
    desktop.setMonitors(twoMonitors());
    desktop.add(1, 1);
    desktop.add(2, 1, 3); // hidden on the second monitor's last workspace
    // The second monitor is unplugged: what it showed comes to what the first shows; its other workspaces
    // join the first's of the same number (not all piled on the screen).
    auto monitors = twoMonitors();
    monitors.pop_back();
    const auto unplugged = desktop.setMonitors(monitors);
    EXPECT_FALSE(has(unplugged.show, 1)); // it was on screen already
    EXPECT_FALSE(has(unplugged.show, 2));
    EXPECT_EQ(desktop.monitorCount(), 1u);
    EXPECT_TRUE(desktop.shown(1));
    EXPECT_EQ(desktop.find(2), (Place{0, 3}));
    desktop.goTo(0, 0);

    // A monitor whose name changed (a DisplayPort one waking up) is the one in the same place.
    Desktop renamed(4, LayoutKind::Columns);
    renamed.setMonitors(twoMonitors());
    renamed.add(7, 1, 2);
    renamed.goTo(1, 2);
    auto newNames = twoMonitors();
    newNames[1].key = R"(\\.\DISPLAY9)";
    EXPECT_TRUE(renamed.setMonitors(newNames).show.empty());
    EXPECT_EQ(renamed.find(7), (Place{1, 2}));
    EXPECT_EQ(renamed.active(1), 2);

    // The first monitor keeps its workspaces when another one comes.
    desktop.goTo(0, 3);
    desktop.add(3, 0);
    desktop.setMonitors(twoMonitors());
    EXPECT_EQ(desktop.active(0), 3);
    // Two workspaces only: the windows of 3 and 4 join 2, which is now shown.
    const auto fewer = desktop.setWorkspaceCount(2);
    EXPECT_EQ(desktop.workspaceCount(), 2);
    EXPECT_EQ(desktop.active(0), 1);
    EXPECT_EQ(desktop.find(3), (Place{0, 1}));
    EXPECT_TRUE(fewer.hide.empty());
    desktop.setLayout(LayoutKind::Monocle);
    EXPECT_EQ(desktop.activeWorkspace(0).layout(), LayoutKind::Monocle);
    EXPECT_TRUE(desktop.setMonitors({}).show.empty()); // no monitors: nothing changes
    EXPECT_EQ(desktop.monitorCount(), 2u);
}

TEST(TilingDesktop, AMonitorThatReturnsGetsItsWindowsBack)
{
    Desktop desktop(4, LayoutKind::Columns);
    desktop.setMonitors(twoMonitors());
    desktop.add(1, 0);
    desktop.add(2, 1);
    desktop.add(3, 1, 3);
    desktop.add(4, 1);
    auto one = twoMonitors();
    one.pop_back();
    desktop.setMonitors(one); // the second one sleeps
    EXPECT_EQ(desktop.find(3), (Place{0, 3}));
    desktop.remove(4); // closed meanwhile
    desktop.setMonitors(twoMonitors());
    EXPECT_EQ(desktop.find(1), (Place{0, 0}));
    EXPECT_EQ(desktop.find(2), (Place{1, 0}));
    EXPECT_EQ(desktop.find(3), (Place{1, 3}));
    EXPECT_FALSE(desktop.find(4));
    EXPECT_EQ(desktop.all().size(), 3u); // each one once

    // The first one sleeps: the same, with the order changed.
    desktop.setMonitors({twoMonitors()[1]});
    EXPECT_EQ(desktop.find(1), (Place{0, 0}));
    desktop.setWorkspaceCount(2);
    desktop.setMonitors(twoMonitors());
    EXPECT_EQ(desktop.find(1), (Place{0, 0}));
    EXPECT_EQ(desktop.find(2), (Place{1, 0}));
    EXPECT_EQ(desktop.find(3), (Place{1, 1}));
    // One takes the other's place in the same change: nothing is lost or doubled.
    desktop.setMonitors({twoMonitors()[0]});
    desktop.setMonitors({twoMonitors()[1]});
    EXPECT_EQ(desktop.all().size(), 3u);
}

TEST(TilingLayout, AnEdgeDraggedIsAResizeAMonitorOfAnotherScaleIsNot)
{
    const Rect before{100, 100, 900, 700};
    EXPECT_FALSE(resized(before, {300, 180, 1100, 780}, 8));   // moved
    EXPECT_TRUE(resized(before, {100, 100, 1000, 700}, 8));    // its right edge
    EXPECT_TRUE(resized(before, {40, 60, 900, 700}, 8));       // its top left corner
    EXPECT_FALSE(resized(before, {2000, 150, 3200, 1050}, 8)); // on a monitor at 150%
}

Plan samplePlan()
{
    Plan plan;
    plan.settings.enabled = true;
    plan.settings.mode = rmw::domain::TilingMode::Mac;
    plan.settings.layout = LayoutKind::MasterStack;
    plan.settings.gap = 4;
    plan.settings.rules.push_back({"Spotify.exe", "", "", rmw::domain::TilingRuleAction::Workspace, 3});
    plan.settings.rules.push_back(
        {"", "Chrome_WidgetWin_1", "picture", rmw::domain::TilingRuleAction::Float, 1});
    plan.border = rmw::domain::Color{0xFF, 0x79, 0xC6, 0xFF};
    return plan;
}

TEST(TilingPlan, GoesThereAndBack)
{
    const Plan plan = samplePlan();
    const auto again = parsePlan(toJson(plan));
    ASSERT_TRUE(again.has_value()) << again.error().toString();
    EXPECT_EQ(*again, plan);

    for (const char* bad : {"", "[]", "{\"version\": 2}", "{\"version\": 1}"})
    {
        EXPECT_FALSE(parsePlan(bad).has_value()) << bad;
    }
    auto text = toJson(plan);
    text.replace(text.find("\"masterSize\": 55"), 16, "\"masterSize\": 99");
    EXPECT_FALSE(parsePlan(text).has_value());

    const auto options = layoutOptions(plan.settings, 1.5);
    EXPECT_EQ(options.innerGap, 6);
    EXPECT_EQ(options.outerGap, 12);
    EXPECT_DOUBLE_EQ(options.masterRatio, 0.55);
}

TEST(TilingPlan, TheRicesWindowLook)
{
    rmw::domain::Diagnostics diagnostics;
    const auto rice = rmw::domain::parseRice(R"toml(
schema = 1
[meta]
name = "Look"

[palette]
night = "#1a1b26"

[windows]
corners = "small"
border = "none"
caption = "palette.night"
title = "#c0caf5"
backdrop = "mica"
dark = true
exclude = ["Code.exe"]
)toml",
                                             diagnostics);
    ASSERT_TRUE(rice.has_value()) << diagnostics.errorSummary("rice.toml");
    ASSERT_TRUE(rice->windows.has_value());
    EXPECT_TRUE(rice->windows->noBorder);
    EXPECT_EQ(rice->windows->exclude, std::vector<std::string>{"code.exe"});
    const auto again = rmw::domain::parseRice(rmw::domain::writeRice(*rice), diagnostics);
    ASSERT_TRUE(again.has_value()) << rmw::domain::writeRice(*rice);
    EXPECT_EQ(again->windows->caption, rice->windows->caption);
    EXPECT_TRUE(again->windows->noBorder);
    EXPECT_EQ(again->windows->exclude, rice->windows->exclude);

    const WindowLook look =
        lookFromRice(*rice->windows, rice->palette, rmw::domain::Color{0, 0x78, 0xD4, 0xFF});
    EXPECT_EQ(look.corners, rmw::domain::WindowCorners::Small);
    EXPECT_EQ(look.caption, (rmw::domain::Color{0x1a, 0x1b, 0x26, 0xFF})); // the palette's
    EXPECT_EQ(look.backdrop, rmw::domain::WindowBackdrop::Mica);
    EXPECT_TRUE(look.noBorder);

    // In the plan, with tiling or alone; a plan of before M14 tiles.
    Plan plan = samplePlan();
    plan.look = look;
    plan.settings.enabled = false;
    const auto back = parsePlan(toJson(plan));
    ASSERT_TRUE(back.has_value()) << back.error().toString();
    EXPECT_EQ(*back, plan);
    EXPECT_EQ(parseLook(toJson(look)).value(), look);
    auto old = toJson(samplePlan());
    old.erase(old.find("\"tiling\": true,"), 15);
    ASSERT_TRUE(parsePlan(old).has_value()) << old;
    EXPECT_TRUE(parsePlan(old)->settings.enabled);

    for (const char* bad : {
             "[windows]\ncorners = \"oval\"\n",
             "[windows]\nbackdrop = \"glass\"\n",
             "[windows]\ncaption = \"palette.nowhere\"\n", // no such palette color
             "[windows]\nexclude = [\"code\"]\n",
         })
    {
        rmw::domain::Diagnostics d;
        EXPECT_FALSE(
            rmw::domain::parseRice(std::string("schema = 1\n[meta]\nname = \"x\"\n") + bad, d).has_value())
            << bad;
    }
    EXPECT_FALSE(parseLook(R"({"corners": "oval"})").has_value());
    EXPECT_FALSE(parseLook(R"({"exclude": ["../x.exe"]})").has_value());
}

TEST(TilingPlan, ShortcutsAndRulesMatch)
{
    const auto keys = rmw::domain::defaultTilingKeys();
    constexpr std::uint32_t kCtrlAlt = 0x3;
    constexpr std::uint32_t kCtrlWin = 0xA;
    EXPECT_EQ(matchKey(keys, kCtrlAlt, 0x25), (KeyMatch{TilingCommand::FocusLeft, 0}));
    EXPECT_EQ(matchKey(keys, kCtrlWin, '4'), (KeyMatch{TilingCommand::Workspace, 4}));
    EXPECT_EQ(matchKey(keys, kCtrlWin, 0x67), (KeyMatch{TilingCommand::Workspace, 7})); // numpad 7
    EXPECT_EQ(matchKey(keys, kCtrlWin | 0x4, '2'), (KeyMatch{TilingCommand::SendToWorkspace, 2}));
    EXPECT_FALSE(matchKey(keys, kCtrlWin, '0').has_value());
    EXPECT_FALSE(matchKey(keys, kCtrlAlt | 0x4, 'F').has_value()); // more modifiers: not Float
    EXPECT_FALSE(matchKey(keys, 0, 0x25).has_value());

    const Plan plan = samplePlan();
    const auto* spotify =
        matchRule(plan.settings.rules, {"spotify.EXE", "Chrome_WidgetWin_0", "Spotify Free"});
    ASSERT_NE(spotify, nullptr);
    EXPECT_EQ(spotify->workspace, 3);
    EXPECT_NE(matchRule(plan.settings.rules, {"chrome.exe", "Chrome_WidgetWin_1", "Picture in Picture"}),
              nullptr);
    EXPECT_EQ(matchRule(plan.settings.rules, {"chrome.exe", "Chrome_WidgetWin_1", "New tab"}), nullptr);
    // Window classes regardless of case, as Windows tells them apart.
    EXPECT_NE(matchRule(plan.settings.rules, {"chrome.exe", "chrome_widgetwin_1", "Picture in Picture"}),
              nullptr);
}

TEST(TilingPlan, TheWindowsToPutBack)
{
    const std::vector<Original> windows = {
        {0x1A2B3C, 4242, Rect{-1900, 10, -100, 900}, false, true},
        {0x10, 8, Rect{0, 0, 800, 600}, true, false, false},
    };
    const auto again = parseOriginals(toJson(windows));
    ASSERT_TRUE(again.has_value()) << again.error().toString();
    EXPECT_EQ(*again, windows);
    EXPECT_TRUE(parseOriginals(R"({"version": 1, "windows": []})")->empty());
    for (
        const char* bad : {
            R"({"version": 1, "windows": [{"window": 1, "process": 2, "rect": [0, 0, 1], "maximized": false, "hidden": false, "placed": true}]})",
            R"({"version": 1, "windows": [{"window": 0, "process": 2, "rect": [0, 0, 1, 1], "maximized": false, "hidden": false, "placed": true}]})",
            R"({"version": 1, "windows": [{"window": 1, "process": 2, "rect": [0, 0, 1, 99999999], "maximized": false, "hidden": false, "placed": true}]})",
            R"({"windows": []})",
        })
    {
        EXPECT_FALSE(parseOriginals(bad).has_value()) << bad;
    }
}

// The lifecycle review (v1.8.1): a tiler ended before it left kept the rice's look (DWM attributes) on
// every app's window; the file it already keeps lists them now, for `rmw-tiler --restore`.
TEST(TilingPlan, ThePaintedWindowsGoWithTheOnesToPutBack)
{
    const std::vector<Original> windows = {{0x1A2B3C, 4242, Rect{0, 0, 800, 600}, false, true}};
    WindowLook look;
    look.corners = rmw::domain::WindowCorners::Square;
    look.noBorder = true;
    look.dark = true;
    const Painted painted{look, true, {{0x10, 8}, {0x7FFF0000, 0xFFFFFFFF}}};
    const std::string text = toJson(windows, painted);
    const auto again = parsePainted(text);
    ASSERT_TRUE(again.has_value()) << again.error().toString();
    ASSERT_TRUE(again->has_value());
    EXPECT_EQ(**again, painted);
    EXPECT_EQ(parseOriginals(text).value(), windows); // a tiler from before reads the windows as ever
    // No look: none listed, and a file of a tiler from before has none either.
    EXPECT_FALSE(parsePainted(toJson(windows, std::nullopt)).value().has_value());
    EXPECT_FALSE(parsePainted(toJson(windows)).value().has_value());
    for (const char* bad : {
             R"({"version":1,"windows":[],"painted":{"look":{},"systemDark":false,"windows":[[0,1]]}})",
             R"({"version":1,"windows":[],"painted":{"look":{},"systemDark":false,"windows":[[1,-1]]}})",
             R"({"version":1,"windows":[],"painted":{"look":{},"windows":[]}})",
             R"({"version":1,"windows":[],"painted":{"look":7,"systemDark":false,"windows":[]}})",
             R"({"version":1,"windows":[],"painted":[1,2]})",
         })
    {
        EXPECT_FALSE(parsePainted(bad).has_value()) << bad;
    }
}

} // namespace

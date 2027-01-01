#include "rmw/bar/Desk.hpp"
#include "rmw/bar/Plan.hpp"
#include "rmw/domain/RiceParser.hpp"
#include "rmw/domain/RiceWriter.hpp"

#include <gtest/gtest.h>

#include <array>
#include <string>

// The widgets of the desktop, the pet and the island: in rice.toml, in the plan, and on the screen.
namespace
{

using rmw::bar::Rect;
using rmw::domain::DeskAnchor;
using rmw::domain::DeskSize;
using rmw::domain::DeskStyle;
using rmw::domain::DeskWidget;

constexpr std::string_view kRice = R"toml(
schema = 1
[meta]
name = "Desk"
[palette]
night = "#101020"
teal  = "#2CD5C4"
[[widget]]
kind     = "clock"
anchor   = "top-right"
x        = 40
y        = 48
size     = "large"
style    = "clear"
tint     = "palette.night"
accent   = "palette.teal"
settings = { face = "dots" }
[[widget]]
kind    = "tasks"
monitor = "left"
[pet]
kind = "cat"
coat = "siamese"
size = "large"
[island]
shape = "pill"
shows = ["music", "timer"]
tint  = "palette.night"
)toml";

TEST(DeskRice, WidgetsPetAndIslandGoThroughTheFileAndThePlan)
{
    rmw::domain::Diagnostics diagnostics;
    const auto rice = rmw::domain::parseRice(kRice, diagnostics);
    ASSERT_TRUE(rice.has_value()) << rice.error().message();
    ASSERT_EQ(rice->widgets.size(), 2u);
    const DeskWidget& clock = rice->widgets[0];
    EXPECT_EQ(clock.anchor, DeskAnchor::TopRight);
    EXPECT_EQ(clock.size, DeskSize::Large);
    EXPECT_EQ(clock.style, DeskStyle::Clear);
    ASSERT_NE(clock.settings.find("face"), nullptr);
    EXPECT_EQ(rice->widgets[1].size, DeskSize::Medium);
    ASSERT_TRUE(rice->pet.has_value());
    EXPECT_EQ(rice->pet->coat, "siamese");
    EXPECT_EQ(rice->pet->size, DeskSize::Large);
    ASSERT_TRUE(rice->island.has_value());
    EXPECT_EQ(rice->island->shows, (std::vector<std::string>{"music", "timer"}));

    // Written and read again it is the same text.
    const std::string written = rmw::domain::writeRice(*rice);
    const auto again = rmw::domain::parseRice(written, diagnostics);
    ASSERT_TRUE(again.has_value()) << written;
    EXPECT_EQ(rmw::domain::writeRice(*again), written);
    EXPECT_NE(written.find("tint = \"palette.night\""), std::string::npos) << written;

    // The plan has the colors themselves, and survives its JSON.
    const auto plan = rmw::bar::planFromRice(*rice, rmw::domain::Color{1, 2, 3, 255});
    ASSERT_TRUE(plan.has_value());
    const auto read = rmw::bar::planFromJson(rmw::bar::toJson(*plan));
    ASSERT_TRUE(read.has_value()) << read.error().message();
    ASSERT_EQ(read->widgets.size(), 2u);
    EXPECT_EQ(std::get<rmw::domain::Color>(read->widgets[0].tint->value).toHex(), "#101020");
    EXPECT_EQ(read->widgets[0].x, 40);
    EXPECT_EQ(read->pet->kind, "cat");
    EXPECT_EQ(read->pet->size, DeskSize::Large);
    EXPECT_EQ(read->island->shows.size(), 2u);
    EXPECT_EQ(rice->island->shape, rmw::domain::IslandShape::Pill);
    EXPECT_EQ(read->island->shape, rmw::domain::IslandShape::Pill);
    ASSERT_EQ(read->palette.size(), 3u) << "Windows' accent first, then the rice's own";
    EXPECT_EQ(read->palette[0].name, "accent");
    EXPECT_FALSE(rmw::bar::isEmpty(*read)) << "widgets alone are something to show";
}

TEST(DeskRice, AStretchedOneKeepsItsSizeEverywhere)
{
    rmw::domain::Diagnostics diagnostics;
    const auto rice = rmw::domain::parseRice("schema = 1\n[meta]\nname = \"x\"\n[[widget]]\nkind = \"tasks\"\n"
                                             "size = \"large\"\nwidth = 340\nheight = 700\n"
                                             "[[widget]]\nkind = \"clock\"\n",
                                             diagnostics);
    ASSERT_TRUE(rice.has_value()) << rice.error().message();
    EXPECT_EQ(rice->widgets[0].width, 340);
    EXPECT_EQ(rice->widgets[0].height, 700);
    EXPECT_FALSE(rice->widgets[1].width.has_value());
    const std::string written = rmw::domain::writeRice(*rice);
    EXPECT_NE(written.find("size = \"large\""), std::string::npos) << "3.3.0 reads that one: " << written;
    EXPECT_NE(written.find("width = 340"), std::string::npos) << written;
    const auto plan = rmw::bar::planFromRice(*rice);
    ASSERT_TRUE(plan.has_value());
    const auto read = rmw::bar::planFromJson(rmw::bar::toJson(*plan));
    ASSERT_TRUE(read.has_value());
    EXPECT_EQ(read->widgets[0].width, 340);
    EXPECT_EQ(read->widgets[0].height, 700);
    EXPECT_FALSE(read->widgets[1].width.has_value() || read->widgets[1].height.has_value());
}

TEST(DeskRice, SaysWhatIsWrong)
{
    const auto refused = [&](const std::string& text) {
        rmw::domain::Diagnostics diagnostics;
        return !rmw::domain::parseRice("schema = 1\n[meta]\nname = \"x\"\n" + text, diagnostics).has_value();
    };
    EXPECT_TRUE(refused("[[widget]]\nkind = \"toaster\"\n"));
    EXPECT_TRUE(refused("[[widget]]\nx = 10\n")) << "a widget needs a kind";
    EXPECT_TRUE(refused("[widget]\nkind = \"clock\"\n")) << "one pair of brackets";
    EXPECT_TRUE(refused("[pet]\nkind = \"dragon\"\n"));
    EXPECT_TRUE(refused("[pet]\ncoat = \"plaid\"\n"));
    EXPECT_TRUE(refused("[pet]\nsize = \"huge\"\n"));
    EXPECT_TRUE(refused("[island]\nshows = [\"stocks\"]\n"));
    EXPECT_TRUE(refused("[island]\nshape = \"cube\"\n"));
    EXPECT_TRUE(refused("[[widget]]\nkind = \"clock\"\nstyle = \"wood\"\n"));
    EXPECT_FALSE(refused("[pet]\n[island]\n"));
}

TEST(DeskRice, EveryMaterialGoesThroughTheFileAndThePlan)
{
    for (const std::string material : {"crystal", "smoke", "metal", "pearl", "aero"})
    {
        rmw::domain::Diagnostics diagnostics;
        const auto rice =
            rmw::domain::parseRice("schema = 1\n[meta]\nname = \"x\"\n[[bar]]\nbackground = \"" + material +
                                       "\"\n[[widget]]\nkind = \"clock\"\nstyle = \"" + material + "\"\n",
                                   diagnostics);
        ASSERT_TRUE(rice.has_value()) << material;
        EXPECT_EQ(rmw::domain::toString(rice->widgets[0].style), material);
        EXPECT_EQ(rmw::domain::toString(rice->bars[0].background.kind), material);
        const auto plan = rmw::bar::planFromRice(*rice);
        ASSERT_TRUE(plan.has_value());
        const auto read = rmw::bar::planFromJson(rmw::bar::toJson(*plan));
        ASSERT_TRUE(read.has_value()) << material;
        EXPECT_EQ(read->widgets[0].style, rice->widgets[0].style);
        EXPECT_EQ(read->bars[0].background.kind, rice->bars[0].background.kind);
        const auto again = rmw::domain::parseRice(rmw::domain::writeRice(*rice), diagnostics);
        ASSERT_TRUE(again.has_value());
        EXPECT_EQ(again->bars[0].background.kind, rice->bars[0].background.kind);
    }
}

TEST(DeskPlan, ARiceChangesWhatItMentionsAndTheRestStays)
{
    rmw::domain::Diagnostics diagnostics;
    const auto planOf = [&](std::string_view text) {
        const auto rice = rmw::domain::parseRice(
            std::string("schema = 1\n[meta]\nname = \"x\"\n") + std::string(text), diagnostics);
        EXPECT_TRUE(rice.has_value());
        return *rmw::bar::planFromRice(*rice);
    };
    const std::filesystem::path a = "C:/rices/a";
    const std::filesystem::path b = "C:/rices/b";
    const auto first = rmw::bar::after({}, planOf("[[bar]]\n[[widget]]\nkind = \"clock\"\n[pet]\n"), a);
    EXPECT_EQ(first.widgets.size(), 1u);
    EXPECT_EQ(first.sources.widgets, first.sources.bars);
    // Another rice, with a bar and no widgets: the clock stays, and is still the first one's.
    const auto second = rmw::bar::after(first, planOf("[[bar]]\nstyle = \"dock\"\n"), b);
    ASSERT_EQ(second.widgets.size(), 1u);
    EXPECT_EQ(second.sources.widgets, first.sources.widgets);
    EXPECT_NE(second.sources.bars, first.sources.bars);
    EXPECT_TRUE(second.pet.has_value());
    EXPECT_EQ(second.riceFolder, b);
    // The first one again, its widgets taken out: they go.
    const auto third = rmw::bar::after(first, planOf("[[bar]]\n"), a);
    EXPECT_TRUE(third.widgets.empty());
    EXPECT_FALSE(third.pet.has_value());
    // A rice that says it has none of them takes the ones of the rice before off, and says so when it is
    // written.
    const auto bare = planOf("[[bar]]\n[desk]\nnone = [\"widgets\", \"pet\"]\n");
    const auto fourth = rmw::bar::after(first, bare, b);
    EXPECT_TRUE(fourth.widgets.empty());
    EXPECT_FALSE(fourth.pet.has_value());
    const auto said =
        rmw::domain::parseRice("schema = 1\n[meta]\nname = \"x\"\n[desk]\nnone = [\"pet\"]\n", diagnostics);
    ASSERT_TRUE(said.has_value());
    EXPECT_NE(rmw::domain::writeRice(*said).find("none = [\"pet\"]"), std::string::npos);
    EXPECT_FALSE(
        rmw::domain::parseRice("schema = 1\n[meta]\nname = \"x\"\n[desk]\nnone = [\"sun\"]\n", diagnostics)
            .has_value());
    // Switched off, only the bars go.
    auto off = first;
    off.barsOff = true;
    EXPECT_FALSE(rmw::bar::isEmpty(off));
    off.widgets.clear();
    off.pet.reset();
    EXPECT_TRUE(rmw::bar::isEmpty(off));
}

TEST(DeskPlace, KeepsToItsCornerOnAnyMonitor)
{
    DeskWidget widget;
    widget.anchor = DeskAnchor::BottomRight;
    widget.x = 32;
    widget.y = 40;
    const Rect work{0, 0, 1920, 1032};
    const Rect rect = rmw::bar::deskRect(widget, work, 1.25);
    EXPECT_EQ(rect.right, 1920 - 40);
    EXPECT_EQ(rect.bottom, 1032 - 50);
    EXPECT_EQ(rect.width(), 410);
    // Back from the screen: the same place.
    const auto place = rmw::bar::deskPlaceOf(rect, work, 1.25);
    EXPECT_EQ(place, (rmw::bar::DeskPlace{DeskAnchor::BottomRight, 32, 40}));
    // Never outside, wherever the rice says.
    widget.x = 9'000;
    const Rect cut = rmw::bar::deskRect(widget, work, 1.0);
    EXPECT_EQ(cut.left, 0);
    // The middle is a place of its own.
    widget.anchor = DeskAnchor::Center;
    widget.x = 0;
    widget.y = 0;
    const Rect middle = rmw::bar::deskRect(widget, work, 1.0);
    EXPECT_EQ(rmw::bar::deskPlaceOf(middle, work, 1.0), (rmw::bar::DeskPlace{DeskAnchor::Center, 0, 0}));
}

TEST(DeskPlace, AMovedOneStopsAtTheLinesOfTheOthers)
{
    const Rect work{0, 0, 1920, 1032};
    const std::array<Rect, 1> others{Rect{1000, 100, 1328, 256}};
    // Six pixels off under it: its edge, and the space between two.
    const Rect under = rmw::bar::snapped({1006, 278, 1334, 434}, others, work, 1.0);
    EXPECT_EQ(under, (Rect{1000, 272, 1328, 428}));
    // Far from everything it goes where it is put.
    const Rect free{300, 600, 628, 756};
    EXPECT_EQ(rmw::bar::snapped(free, others, work, 1.0), free);
    // The screen's margins.
    EXPECT_EQ(rmw::bar::snapped({38, 25, 194, 181}, {}, work, 1.0), (Rect{32, 32, 188, 188}));
}

TEST(DeskPlace, ANewOneFindsRoom)
{
    const Rect work{0, 0, 1366, 720};
    std::vector<Rect> others;
    for (int i = 0; i < 6; ++i)
    {
        const Rect next = rmw::bar::freeDeskRect(DeskSize::Small, others, work, 1.0);
        for (const Rect& other : others)
        {
            EXPECT_FALSE(next.left < other.right && other.left < next.right && next.top < other.bottom &&
                         other.top < next.bottom);
        }
        EXPECT_GE(next.left, work.left);
        EXPECT_LE(next.bottom, work.bottom);
        others.push_back(next);
    }
    EXPECT_EQ(others.front().right, 1366 - 32);
}

} // namespace

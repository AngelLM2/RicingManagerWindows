#include "rmw/domain/RiceParser.hpp"
#include "rmw/settings/Theme.hpp"

#include <gtest/gtest.h>

#include <format>
#include <string>
#include <string_view>

namespace
{

using namespace rmw;
using domain::Color;

domain::Rice riceOf(std::string_view toml)
{
    domain::Diagnostics diagnostics;
    auto rice = domain::parseRice(std::format("schema = 1\n[meta]\nname = \"T\"\n{}", toml), diagnostics);
    EXPECT_TRUE(rice.has_value()) << toml;
    return rice.value_or(domain::Rice{});
}

// What every window must keep, whatever the rice says.
void expectReadable(const settings::Theme& theme, std::string_view what)
{
    for (const Color& ground : {theme.background, theme.panel})
    {
        EXPECT_GE(settings::contrast(theme.ink, ground), settings::kInkContrast) << what;
        EXPECT_GE(settings::contrast(theme.dim, ground), settings::kTextContrast) << what;
        EXPECT_GE(settings::contrast(theme.accent, ground), settings::kTextContrast) << what;
        EXPECT_GE(settings::contrast(theme.accent2, ground), settings::kTextContrast) << what;
        EXPECT_GE(settings::contrast(theme.accent3, ground), settings::kTextContrast) << what;
        EXPECT_GE(settings::contrast(theme.alert, ground), settings::kTextContrast) << what;
    }
    EXPECT_GE(settings::contrast(theme.onAccent, theme.accent), settings::kTextContrast) << what;
    EXPECT_NE(theme.panel, theme.background) << what;
}

TEST(Theme, TakesTheRicesColors)
{
    const auto theme = settings::themeOf(riceOf(R"(
[palette]
base = "#1A1B26"
surface = "#24283B"
text = "#C0CAF5"
blue = "#7AA2F7"
purple = "#BB9AF7"
red = "#F7768E"
[appearance]
mode = "dark"
accent = "#7AA2F7"
)"),
                                         false);
    EXPECT_TRUE(theme.dark);
    EXPECT_EQ(theme.background, (Color{0x1A, 0x1B, 0x26}));
    EXPECT_EQ(theme.panel, (Color{0x24, 0x28, 0x3B}));
    EXPECT_EQ(theme.accent, (Color{0x7A, 0xA2, 0xF7}));
    EXPECT_EQ(theme.accent3, (Color{0xF7, 0x76, 0x8E}));
    expectReadable(theme, "tokyo");
}

TEST(Theme, ALightRiceIsLight)
{
    const auto theme = settings::themeOf(riceOf(R"(
[palette]
base = "#FAF4ED"
surface = "#FFFAF3"
text = "#575279"
love = "#B4637A"
pine = "#286983"
[appearance]
mode = "light"
accent = "#B4637A"
)"),
                                         true);
    EXPECT_FALSE(theme.dark);
    EXPECT_EQ(theme.background, (Color{0xFA, 0xF4, 0xED}));
    expectReadable(theme, "sakura");
}

TEST(Theme, AnyPaletteReads)
{
    // Colors that say nothing against each other, one color, none at all, and both modes of Windows.
    for (const std::string_view palette : {
             "",
             "[palette]\nbase = \"#808080\"\ntext = \"#7F7F7F\"\n",
             "[palette]\nbase = \"#000000\"\ntext = \"#000000\"\nx = \"#000000\"\n[appearance]\naccent = \"#000000\"\n",
             "[palette]\nbase = \"#FFFFFF\"\ntext = \"#FFFF00\"\n[appearance]\naccent = \"#FFFF00\"\n",
             "[palette]\nneon = \"#00FF00\"\n",
             "[appearance]\naccent = \"#0000FF\"\n",
         })
    {
        for (const std::string_view mode : {"", "dark", "light", "system", "schedule"})
        {
            std::string toml(palette);
            if (!mode.empty())
            {
                const std::string line = std::format("mode = \"{}\"\n", mode);
                toml += toml.contains("[appearance]") ? line : "[appearance]\n" + line;
            }
            for (const bool dark : {true, false})
            {
                expectReadable(settings::themeOf(riceOf(toml), dark), toml);
            }
        }
    }
}

TEST(Theme, FollowsWindowsWhenTheRiceDoes)
{
    const auto rice = riceOf("[palette]\nbase = \"#101018\"\n[appearance]\nmode = \"schedule\"\n");
    EXPECT_TRUE(settings::themeOf(rice, true).dark);
    EXPECT_FALSE(settings::themeOf(rice, false).dark);
    // It leaves the mode alone: its base decides.
    EXPECT_TRUE(settings::themeOf(riceOf("[palette]\nbase = \"#101018\"\n"), false).dark);
}

TEST(Theme, SummarizesTheBarWithItsStyle)
{
    const auto rice = riceOf(R"(
[palette]
base = "#0B1026"
text = "#E8FCFF"
[[bar]]
position = "bottom"
thickness = 48
length = "60%"
margin = [1, 2, 3, 4]
radius = 14
background = { kind = "acrylic", tint = "palette.base", opacity = 0.8 }
foreground = "palette.text"
left = ["start"]
right = ["clock"]
[[bar]]
style = "dock"
)");
    const auto theme = settings::themeOf(rice, true);
    const auto bar = settings::summaryOf(rice.bars.at(0), rice, theme);
    EXPECT_EQ(bar.position, domain::BarPosition::Bottom);
    EXPECT_EQ(bar.gap, 3U);
    EXPECT_DOUBLE_EQ(bar.length, 0.6);
    EXPECT_DOUBLE_EQ(bar.opacity, 0.8);
    EXPECT_EQ(bar.tint, (Color{0x0B, 0x10, 0x26}));
    EXPECT_EQ(bar.ink, (Color{0xE8, 0xFC, 0xFF}));
    EXPECT_EQ(bar.left, std::vector<std::string>{"start"});
    // A bar that only names a style shows what the style gives it.
    const auto dock = settings::summaryOf(rice.bars.at(1), rice, theme);
    EXPECT_TRUE(dock.fit);
    EXPECT_FALSE(dock.left.empty() && dock.center.empty() && dock.right.empty());
}

} // namespace

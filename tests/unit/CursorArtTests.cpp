#include "rmw/domain/CursorArt.hpp"
#include "rmw/domain/CursorFiles.hpp"
#include "rmw/domain/RiceParser.hpp"
#include "rmw/domain/RiceWriter.hpp"

#include <gtest/gtest.h>

#include <array>
#include <string>

// The pointers Ricing Manager draws ([cursors] style): files Windows reads, in the rice's colors.
namespace
{

using namespace rmw::domain;

// The ones made of plain colors: not lit, seen through, or of one color that becomes another.
constexpr std::array kPlainStyles = {CursorStyle::Classic, CursorStyle::Soft,  CursorStyle::Heart,
                                     CursorStyle::Pixel,   CursorStyle::Sword, CursorStyle::Cat,
                                     CursorStyle::Magic,   CursorStyle::Rocket};

TEST(CursorArt, EveryPointerIsAFileWindowsReads)
{
    EXPECT_EQ(cursorStyles().size(), 12u);
    for (const CursorStyle style : cursorStyles())
    {
        for (std::size_t i = 0; i < kCursorRoleCount; ++i)
        {
            const auto role = static_cast<CursorRole>(i);
            const auto bytes = drawCursorFile(style, {}, role);
            const auto valid = validateCursorFile(bytes, cursorFileType(role));
            ASSERT_TRUE(valid.has_value())
                << static_cast<int>(style) << ", " << riceName(role) << ": " << valid.error().message();
            const bool waits = role == CursorRole::Working || role == CursorRole::Busy;
            EXPECT_EQ(*valid, waits ? CursorFormat::Animated : CursorFormat::Static);
            EXPECT_EQ(cursorFileType(role), waits ? "ani" : "cur");
            EXPECT_TRUE(shrinkCursorFile(bytes, cursorFileType(role), 0.5).has_value())
                << "24 and 16 px are drawn from it";
        }
    }
    EXPECT_EQ(drawCursorFile(CursorStyle::Soft, {}, CursorRole::Link),
              drawCursorFile(CursorStyle::Soft, {}, CursorRole::Link));
}

TEST(CursorArt, IsInItsColors)
{
    const CursorColors colors{{250, 10, 20, 255}, {10, 250, 20, 255}, {20, 10, 250, 255}};
    for (const CursorStyle style : cursorStyles())
    {
        EXPECT_NE(drawCursorPicture(style, colors, CursorRole::Normal, 48),
                  drawCursorPicture(style, {}, CursorRole::Normal, 48))
            << static_cast<int>(style);
    }
    for (const CursorStyle style : kPlainStyles)
    {
        const auto pixels = drawCursorPicture(style, colors, CursorRole::Normal, 64);
        ASSERT_EQ(pixels.size(), std::size_t{64} * 64 * 4);
        int fill = 0;
        int outline = 0;
        int clear = 0;
        for (std::size_t i = 0; i < pixels.size(); i += 4)
        {
            fill += pixels[i] > 200 && pixels[i + 3] == 255 ? 1 : 0;
            outline += pixels[i + 1] > 200 && pixels[i + 3] == 255 ? 1 : 0;
            clear += pixels[i + 3] == 0 ? 1 : 0;
        }
        EXPECT_GT(fill, 150) << static_cast<int>(style);
        EXPECT_GT(outline, 60) << static_cast<int>(style);
        EXPECT_GT(clear, 64 * 64 / 2) << "most of it is not there";
    }
}

constexpr std::string_view kHead = R"toml(
schema = 1
[meta]
name = "Pointers"
[palette]
teal = "#2CD5C4"
ink  = "#0B1026"
)toml";

TEST(CursorArt, ARiceAsksForThemByName)
{
    Diagnostics diagnostics;
    const auto rice = parseRice(
        std::string(kHead) +
            "[cursors]\nstyle = \"heart\"\nfill = \"palette.teal\"\noutline = \"palette.ink\"\nsize = 48\n",
        diagnostics);
    ASSERT_TRUE(rice.has_value()) << rice.error().message();
    ASSERT_TRUE(rice->cursors.has_value());
    EXPECT_EQ(rice->cursors->style, CursorStyle::Heart);
    const CursorColors colors = cursorColorsOf(*rice);
    EXPECT_EQ(colors.fill.toHex(), "#2CD5C4");
    EXPECT_EQ(colors.outline.toHex(), "#0B1026");
    EXPECT_NE(colors.accent, colors.fill) << "left out: a color of its own";

    const std::string written = writeRice(*rice);
    EXPECT_NE(written.find("style = \"heart\""), std::string::npos) << written;
    const auto again = parseRice(written, diagnostics);
    ASSERT_TRUE(again.has_value()) << written;
    EXPECT_EQ(writeRice(*again), written);

    const auto refused = [&](const std::string& text) {
        return !parseRice(std::string(kHead) + text, diagnostics).has_value();
    };
    EXPECT_TRUE(refused("[cursors]\nstyle = \"glitter\"\n"));
    EXPECT_TRUE(refused("[cursors]\nsize = 32\n")) << "files or a style";
    EXPECT_TRUE(refused("[cursors]\nstyle = \"soft\"\nsource = \"assets/cursors\"\n")) << "not both";
    EXPECT_TRUE(refused("[cursors]\nstyle = \"soft\"\nfill = \"palette.nope\"\n"));
}

TEST(CursorArt, LeftOutColorsAreReadOnAnything)
{
    Diagnostics diagnostics;
    const auto colorsOf = [&](const std::string& accent) {
        const auto rice = parseRice(std::string(kHead) + "[appearance]\naccent = \"" + accent +
                                        "\"\n[cursors]\nstyle = \"soft\"\n",
                                    diagnostics);
        EXPECT_TRUE(rice.has_value());
        return cursorColorsOf(*rice);
    };
    const auto light = colorsOf("#F5C2E7");
    EXPECT_EQ(light.fill.toHex(), "#F5C2E7");
    EXPECT_LT(light.outline.r + light.outline.g + light.outline.b, 200) << "a dark line around a light one";
    const auto dark = colorsOf("#301060");
    EXPECT_GT(dark.outline.r + dark.outline.g + dark.outline.b, 600) << "and a light one around a dark one";
}

} // namespace

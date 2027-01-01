#include "rmw/providers/Media.hpp"
#include "rmw/providers/Windows.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <cstdlib>

namespace
{

using rmw::providers::IconPixels;
using rmw::providers::IconTone;
using rmw::providers::shrinkPixels;

IconPixels solid(int width, int height, std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a)
{
    IconPixels out;
    out.width = width;
    out.height = height;
    for (int i = 0; i < width * height; ++i)
    {
        out.rgba.insert(out.rgba.end(), {r, g, b, a});
    }
    return out;
}

TEST(IconPixels, TheShellsLargePicturesAreShrunkToTheSizeShown)
{
    // 256 px from the Shell, 48 asked: 9 KB kept instead of 256 KB (239 apps passed the bar's limit).
    const IconPixels big = solid(256, 256, 10, 200, 30, 255);
    const IconPixels small = shrinkPixels(big, 48);
    EXPECT_EQ(small.width, 48);
    EXPECT_EQ(small.height, 48);
    EXPECT_EQ(small.rgba.size(), 48u * 48u * 4u);
    EXPECT_EQ(small.rgba[0], 10);
    EXPECT_EQ(small.rgba[1], 200);
    EXPECT_EQ(small.rgba[3], 255);
    // Already small enough: as it is.
    EXPECT_EQ(shrinkPixels(small, 64), small);
    // Not square: the aspect is kept.
    const IconPixels wide = shrinkPixels(solid(200, 100, 1, 2, 3, 255), 50);
    EXPECT_EQ(wide.width, 50);
    EXPECT_EQ(wide.height, 25);
}

TEST(IconPixels, TransparentPixelsLendNoColor)
{
    // Half transparent black, half opaque white, side by side: the average is white at half alpha
    // (a straight average would be grey: dark fringes around every icon).
    IconPixels two;
    two.width = 2;
    two.height = 1;
    two.rgba = {0, 0, 0, 0, 255, 255, 255, 255};
    const IconPixels one = shrinkPixels(two, 1);
    ASSERT_EQ(one.rgba.size(), 4u);
    EXPECT_EQ(one.rgba[0], 255);
    EXPECT_EQ(one.rgba[3], 128);
    // Nonsense in, nothing out of bounds.
    IconPixels broken;
    broken.width = 100;
    broken.height = 100;
    broken.rgba.resize(16);
    EXPECT_EQ(shrinkPixels(broken, 10), broken);
}

TEST(IconPixels, APictureFitsTheExactSizeItIsDrawnAt)
{
    using rmw::providers::fitPixels;
    // Twice as large: each pixel becomes four, as crisp as it was.
    IconPixels two = solid(2, 2, 0, 0, 0, 255);
    two.rgba = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 9, 9, 9, 0};
    const IconPixels four = fitPixels(two, 4);
    ASSERT_EQ(four.width, 4);
    ASSERT_EQ(four.height, 4);
    const auto at = [&](int x, int y, int channel) {
        return four.rgba[static_cast<std::size_t>((((y * 4) + x) * 4) + channel)];
    };
    EXPECT_EQ(at(1, 1, 0), 255);
    EXPECT_EQ(at(2, 1, 1), 255);
    EXPECT_EQ(at(1, 2, 2), 255);
    EXPECT_EQ(at(3, 3, 3), 0);
    // Not a multiple: smoothly, and a clear pixel lends no color.
    const IconPixels three = fitPixels(two, 3);
    EXPECT_EQ(three.width, 3);
    EXPECT_EQ(three.rgba.size(), 3u * 3u * 4u);
    // Larger than wanted, the same size, and nothing at all.
    EXPECT_EQ(fitPixels(solid(64, 64, 1, 2, 3, 255), 20).width, 20);
    EXPECT_EQ(fitPixels(two, 2), two);
    EXPECT_TRUE(fitPixels({}, 16).empty());
    // Not square: its longer side is what was asked for.
    EXPECT_EQ(fitPixels(solid(10, 5, 1, 2, 3, 255), 32).height, 16);
}

TEST(IconPixels, AnIconInOneToneIsKnownByIt)
{
    using rmw::providers::inkOf;
    EXPECT_EQ(inkOf(solid(4, 4, 255, 255, 255, 255)).tone, IconTone::Light);
    EXPECT_EQ(inkOf(solid(4, 4, 30, 32, 36, 255)).tone, IconTone::Dark);
    EXPECT_EQ(inkOf(solid(4, 4, 255, 120, 0, 255)).tone, IconTone::Colored);
    EXPECT_EQ(inkOf(solid(4, 4, 130, 130, 130, 255)).tone, IconTone::Colored) << "seen on both";
    EXPECT_EQ(inkOf(solid(4, 4, 255, 255, 255, 0)).tone, IconTone::Colored) << "nothing is seen of it";
    // A dark square with two light eyes is seen on any ground.
    IconPixels eyes = solid(4, 4, 0, 0, 0, 255);
    for (const std::size_t at : {std::size_t{5}, std::size_t{6}})
    {
        eyes.rgba[at * 4] = eyes.rgba[(at * 4) + 1] = eyes.rgba[(at * 4) + 2] = 255;
    }
    EXPECT_EQ(inkOf(eyes).tone, IconTone::Colored);
    // Its shape: as strong as it was in its tone, whatever the color it is drawn in.
    IconPixels two = solid(2, 1, 255, 255, 255, 255);
    two.rgba[4] = two.rgba[5] = two.rgba[6] = 170;
    const auto ink = inkOf(two);
    EXPECT_EQ(ink.shape.rgba[3], 255);
    EXPECT_NEAR(ink.shape.rgba[7], 170, 1);
    EXPECT_EQ(ink.shape.rgba[4], 0);
    EXPECT_TRUE(ink.rest.empty());
    EXPECT_TRUE(inkOf({}).shape.empty());
}

// A speaker of `r`, `g`, `b` on nothing, its edges half clear; `mark`: with a red disc beside it, a white dot
// in it.
IconPixels speaker(std::uint8_t tone, bool mark, bool faded)
{
    IconPixels icon = solid(24, 24, 0, 0, 0, 0);
    const auto put = [&](int x, int y, std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a) {
        std::uint8_t* const to = &icon.rgba[static_cast<std::size_t>((y * 24) + x) * 4];
        const auto as = [&](std::uint8_t c) { return faded ? static_cast<std::uint8_t>(c * a / 255) : c; };
        to[0] = as(r);
        to[1] = as(g);
        to[2] = as(b);
        to[3] = a;
    };
    for (int y = 5; y < 19; ++y)
    {
        for (int x = 2; x < 11; ++x)
        {
            const int wide = x < 5 ? 2 : x - 3;
            const int off = std::abs((y * 2) - 23);
            if (off <= wide * 2)
            {
                put(x, y, tone, tone, tone, off > (wide * 2) - 2 ? 120 : 255);
            }
        }
    }
    for (int y = 13; mark && y < 22; ++y)
    {
        for (int x = 13; x < 22; ++x)
        {
            const int far = ((x - 17) * (x - 17)) + ((y - 17) * (y - 17));
            if (far <= 18)
            {
                const bool dot = far <= 1;
                put(x, y, dot ? 255 : 220, dot ? 255 : 30, dot ? 255 : 40, 255);
            }
        }
    }
    return icon;
}

TEST(IconPixels, AWhiteIconWithARedMarkIsSeenOnALightBarToo)
{
    using rmw::providers::inkOf;
    for (const bool faded : {false, true})
    {
        const auto plain = inkOf(speaker(255, false, faded));
        EXPECT_EQ(plain.tone, IconTone::Light) << "its edges do not make it gray; faded " << faded;
        EXPECT_TRUE(plain.rest.empty());
        const auto marked = inkOf(speaker(255, true, faded));
        ASSERT_EQ(marked.tone, IconTone::Light) << "faded " << faded;
        ASSERT_FALSE(marked.rest.empty());
        const auto alpha = [](const IconPixels& icon, int x, int y) {
            return static_cast<int>(icon.rgba[(static_cast<std::size_t>((y * 24) + x) * 4) + 3]);
        };
        EXPECT_EQ(alpha(marked.shape, 6, 11), 255);
        EXPECT_EQ(alpha(marked.shape, 15, 17), 0) << "the mark keeps its color";
        EXPECT_EQ(alpha(marked.rest, 15, 17), 255);
        EXPECT_EQ(alpha(marked.rest, 17, 17), 255) << "and what is white in it";
        EXPECT_EQ(alpha(marked.rest, 6, 11), 0);
    }
    EXPECT_EQ(inkOf(speaker(20, true, false)).tone, IconTone::Dark) << "the other way around, on a dark bar";
    // Windows' own, with no sound device: a line a pixel wide, and a mark that is most of what there is.
    IconPixels thin = speaker(255, true, false);
    for (int y = 0; y < 24; ++y)
    {
        for (int x = 0; x < 11; ++x)
        {
            const bool line = (x == 2 && y > 8 && y < 15) || (x == 10 && y > 4 && y < 19) ||
                              ((y == 8 || y == 15) && x > 1 && x < 6) ||
                              (x > 5 && x < 10 && (y == 13 - x || y == 10 + x));
            thin.rgba[(static_cast<std::size_t>((y * 24) + x) * 4) + 3] = line ? 255 : 0;
            for (std::size_t c = 0; c < 3; ++c)
            {
                thin.rgba[(static_cast<std::size_t>((y * 24) + x) * 4) + c] = 255;
            }
        }
    }
    const auto fine = inkOf(thin);
    EXPECT_EQ(fine.tone, IconTone::Light);
    EXPECT_FALSE(fine.rest.empty());
    // The white cross in the mark stays white, all of it: wider than what is red between its arms.
    IconPixels crossed = speaker(255, true, false);
    for (int step = -2; step <= 2; ++step)
    {
        for (const int arm : {-step, step})
        {
            for (std::size_t c = 0; c < 3; ++c)
            {
                crossed.rgba[(static_cast<std::size_t>(((17 + step) * 24) + 17 + arm) * 4) + c] = 255;
                crossed.rgba[(static_cast<std::size_t>(((17 + step) * 24) + 16 + arm) * 4) + c] = 255;
            }
        }
    }
    const auto cross = inkOf(crossed);
    ASSERT_EQ(cross.tone, IconTone::Light);
    for (int y = 13; y < 22; ++y)
    {
        for (int x = 13; x < 22; ++x)
        {
            const std::size_t place = (static_cast<std::size_t>((y * 24) + x) * 4) + 3;
            EXPECT_EQ(cross.shape.rgba[place], 0);
            EXPECT_EQ(cross.rest.rgba[place], crossed.rgba[place]);
        }
    }
    // All in color, with a glint: as it is.
    IconPixels ball = solid(24, 24, 40, 120, 230, 255);
    ball.rgba[((7 * 24) + 7) * 4] = ball.rgba[(((7 * 24) + 7) * 4) + 1] = 255;
    EXPECT_EQ(inkOf(ball).tone, IconTone::Colored);
    // A white plate with a colored sign on it is seen by its sign.
    IconPixels plate = solid(24, 24, 255, 255, 255, 255);
    for (int y = 8; y < 16; ++y)
    {
        for (int x = 8; x < 16; ++x)
        {
            std::uint8_t* const to = &plate.rgba[static_cast<std::size_t>((y * 24) + x) * 4];
            to[1] = to[2] = 30;
        }
    }
    EXPECT_EQ(inkOf(plate).tone, IconTone::Colored);
}

TEST(MediaTime, ASongNeverGoesBackByItself)
{
    using namespace std::chrono_literals;
    using rmw::providers::goingOn;
    using rmw::providers::MediaState;
    const std::chrono::system_clock::time_point start{std::chrono::hours(500'000)};
    MediaState said;
    said.session = said.playing = true;
    said.title = "Amazing Grace";
    said.lengthSeconds = 200.0;
    said.positionSeconds = said.saidSeconds = 10.0;
    said.at = start; // a player that does not say when: `saidAt` is empty, and `at` is when we asked
    // Its cover comes a while later: the same words, asked again.
    MediaState again = said;
    again.at = start + 30s;
    const MediaState later = goingOn(said, again, start + 30s);
    EXPECT_DOUBLE_EQ(later.positionSeconds, 40.0);
    // Paused, it stays there; and goes on from there.
    MediaState paused = said;
    paused.playing = false;
    paused.at = start + 50s;
    const MediaState still = goingOn(later, paused, start + 50s);
    EXPECT_DOUBLE_EQ(still.positionSeconds, 60.0);
    again.at = start + 90s;
    EXPECT_DOUBLE_EQ(goingOn(still, again, start + 90s).positionSeconds, 60.0);
    // The player says another place, or it is another song: that is where it is.
    again.positionSeconds = again.saidSeconds = 5.0;
    EXPECT_DOUBLE_EQ(goingOn(still, again, start + 90s).positionSeconds, 5.0);
    MediaState other = said;
    other.title = "Another";
    EXPECT_DOUBLE_EQ(goingOn(still, other, start + 90s).positionSeconds, 10.0);
}

} // namespace

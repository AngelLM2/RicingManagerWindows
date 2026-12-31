#include "rmw/providers/Media.hpp"
#include "rmw/providers/Windows.hpp"

#include <gtest/gtest.h>

#include <cstdint>

namespace
{

using rmw::providers::IconPixels;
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
    using rmw::providers::IconTone;
    using rmw::providers::shapeOf;
    using rmw::providers::toneOf;
    EXPECT_EQ(toneOf(solid(4, 4, 255, 255, 255, 255)), IconTone::Light);
    EXPECT_EQ(toneOf(solid(4, 4, 30, 32, 36, 255)), IconTone::Dark);
    EXPECT_EQ(toneOf(solid(4, 4, 255, 120, 0, 255)), IconTone::Colored);
    EXPECT_EQ(toneOf(solid(4, 4, 130, 130, 130, 255)), IconTone::Colored) << "seen on both";
    EXPECT_EQ(toneOf(solid(4, 4, 255, 255, 255, 0)), IconTone::Colored) << "nothing is seen of it";
    // A dark square with two light eyes is seen on any ground.
    IconPixels eyes = solid(4, 4, 0, 0, 0, 255);
    for (const std::size_t at : {std::size_t{5}, std::size_t{6}})
    {
        eyes.rgba[at * 4] = eyes.rgba[(at * 4) + 1] = eyes.rgba[(at * 4) + 2] = 255;
    }
    EXPECT_EQ(toneOf(eyes), IconTone::Colored);
    // Its shape: as strong as it was in its tone, whatever the color it is drawn in.
    IconPixels two = solid(2, 1, 255, 255, 255, 255);
    two.rgba[4] = two.rgba[5] = two.rgba[6] = 170;
    const IconPixels shape = shapeOf(two, IconTone::Light);
    EXPECT_EQ(shape.rgba[3], 255);
    EXPECT_NEAR(shape.rgba[7], 170, 1);
    EXPECT_EQ(shape.rgba[4], 0);
    EXPECT_EQ(shapeOf(eyes, IconTone::Colored), eyes);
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

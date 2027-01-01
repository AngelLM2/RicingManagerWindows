#include "rmw/bar/Buddy.hpp"
#include "rmw/bar/BuddyMind.hpp"
#include "rmw/bar/BuddySounds.hpp"
#include "rmw/bar/Plan.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

// The companion of the mouse: how it is drawn, what it does with what the hand does, and how it sounds.
namespace
{

using namespace rmw::bar::buddy;

constexpr float kFrame = 1.0F / 60.0F;

void pass(Mind& mind, float seconds)
{
    for (float t = 0.0F; t < seconds; t += kFrame)
    {
        mind.step(kFrame);
    }
}

bool said(Mind& mind, Sound sound)
{
    const auto heard = mind.heard();
    return std::ranges::find(heard, sound, &Heard::sound) != heard.end();
}

std::size_t seenPixels(const Picture& picture)
{
    return static_cast<std::size_t>(
        std::ranges::count_if(picture.bgra, [](std::uint32_t pixel) { return (pixel >> 24U) > 128; }));
}

TEST(Buddy, EveryAnimalHasCoatsAndIsDrawnWithinItsRoom)
{
    for (std::size_t i = 0; i < kKinds; ++i)
    {
        const auto kind = static_cast<Kind>(i);
        EXPECT_EQ(kindOf(idOf(kind)), kind);
        std::set<std::string> ids;
        for (const Coat& coat : coatsOf(kind))
        {
            ids.insert(std::string(coat.id));
            Look look;
            look.kind = kind;
            look.coat = coat.id;
            Picture picture;
            draw(look, {}, {}, 1.0F, picture);
            ASSERT_EQ(picture.width, static_cast<int>(kWide));
            EXPECT_GT(seenPixels(picture), 1'200U) << idOf(kind) << " " << coat.id;
            // Nothing of it is cut at the edges.
            for (int x = 0; x < picture.width; ++x)
            {
                EXPECT_EQ(picture.bgra[static_cast<std::size_t>(x)] >> 24U, 0U);
            }
            // Premultiplied: no color is stronger than there is of it.
            EXPECT_TRUE(std::ranges::all_of(picture.bgra, [](std::uint32_t p) {
                const std::uint32_t a = p >> 24U;
                return ((p >> 16U) & 0xFFU) <= a && ((p >> 8U) & 0xFFU) <= a && (p & 0xFFU) <= a;
            }));
        }
        EXPECT_GE(ids.size(), 4U);
    }
    EXPECT_FALSE(kindOf("dragon").has_value());
}

TEST(Buddy, RunsAfterThePointerAndSitsBesideIt)
{
    for (std::size_t i = 0; i < kKinds; ++i)
    {
        Mind mind(static_cast<Kind>(i), 5);
        mind.stand(Place::Beside);
        mind.pointer(200, 200);
        pass(mind, 1.0F);
        const float fromX = mind.x();
        mind.pointer(900, 420);
        mind.step(kFrame);
        EXPECT_EQ(mind.pace(), 60);
        pass(mind, 0.25F);
        EXPECT_GT(mind.x(), fromX + 20.0F) << "on its way";
        pass(mind, 2.5F);
        EXPECT_NEAR(mind.x(), 933.0F, 12.0F);
        EXPECT_NEAR(mind.y(), 480.0F, 12.0F);
        EXPECT_GT(mind.pose().sit, 0.9F);
        EXPECT_LT(mind.pace(), 60);
    }
}

// How much of it is there, around a place given from its feet (up is positive).
bool drawnAt(const Picture& picture, float x, float y)
{
    const int column = static_cast<int>(kFeetX + x);
    const int row = static_cast<int>(kFeetY - y);
    return column >= 0 && row >= 0 && column < picture.width && row < picture.height &&
           (picture.bgra[(static_cast<std::size_t>(row) * static_cast<std::size_t>(picture.width)) +
                         static_cast<std::size_t>(column)] >>
            24U) > 200;
}

TEST(Buddy, IsThePointerItsPawTheVeryTip)
{
    for (std::size_t i = 0; i < kKinds; ++i)
    {
        Mind mind(static_cast<Kind>(i), 5);
        mind.pointer(300, 300);
        pass(mind, 1.0F);
        EXPECT_NEAR(mind.x() + kTipX, 300.0F, 0.1F);
        EXPECT_NEAR(mind.y() - kTipY, 300.0F, 0.1F);
        EXPECT_GT(mind.pose().points, 0.95F);
        Look look;
        look.kind = static_cast<Kind>(i);
        Picture picture;
        draw(look, mind.pose(), {}, 1.0F, picture);
        EXPECT_TRUE(drawnAt(picture, kTipX, kTipY)) << idOf(look.kind) << ": the paw is where a click falls";
        EXPECT_FALSE(drawnAt(picture, kTipX - 12.0F, kTipY + 6.0F))
            << "nothing of it is over what is pointed at";
        // It goes where the hand goes, at once, and never far from it.
        for (int step = 1; step <= 30; ++step)
        {
            mind.pointer(300.0F + (static_cast<float>(step) * 24.0F), 300.0F);
            mind.step(kFrame);
            EXPECT_NEAR(mind.x() + kTipX, 300.0F + (static_cast<float>(step) * 24.0F), 22.0F);
        }
        EXPECT_LT(mind.pose().points, 0.2F) << "on the run its paws are on the ground";
        EXPECT_EQ(mind.pace(), 60);
        pass(mind, 1.5F);
        EXPECT_NEAR(mind.x() + kTipX, 1020.0F, 0.1F);
        EXPECT_GT(mind.pose().points, 0.95F);
        // Over a text the tip is Windows' own.
        mind.point(false);
        pass(mind, 0.6F);
        EXPECT_LT(mind.pose().points, 0.05F);
    }
}

TEST(Buddy, AnswersEachClickWithItsPawAndASound)
{
    Mind mind(Kind::Cat, 5);
    mind.stand(Place::Beside);
    mind.pointer(200, 200);
    pass(mind, 1.0F);
    static_cast<void>(mind.heard());
    mind.press(Button::Left);
    EXPECT_TRUE(said(mind, Sound::TapLeft)) << "at once, not with the next picture";
    pass(mind, 0.09F);
    EXPECT_GT(mind.pose().reachRight, 0.5F) << "its right paw, on our left";
    EXPECT_LT(mind.pose().reachLeft, 0.2F);
    mind.release(Button::Left);
    pass(mind, 0.6F);
    EXPECT_LT(mind.pose().reachRight, 0.1F);
    mind.press(Button::Middle);
    EXPECT_TRUE(said(mind, Sound::TapBoth));
    mind.release(Button::Middle);
    mind.wheel(-1.0F);
    EXPECT_TRUE(said(mind, Sound::Whoosh));
    pass(mind, 0.25F);
    EXPECT_GT(mind.pose().ball, 0.5F);
    // Dragged: its toy is in the hand, and falls when let go of.
    pass(mind, 1.5F);
    mind.press(Button::Left);
    mind.pointer(260, 200);
    mind.step(kFrame);
    EXPECT_EQ(mind.pose().toy, Toy::Favorite);
    static_cast<void>(mind.heard());
    mind.release(Button::Left);
    EXPECT_TRUE(said(mind, Sound::Bounce));
}

TEST(Buddy, AHamsterRunsInItsWheel)
{
    Mind mind(Kind::Hamster, 5);
    mind.pointer(200, 200);
    pass(mind, 1.0F);
    mind.wheel(-1.0F);
    mind.step(kFrame);
    EXPECT_EQ(mind.pose().toy, Toy::Wheel);
}

TEST(Buddy, ShakesMakeItGladOrDizzy)
{
    const auto shaken = [](float turnsASecond) {
        Mind mind(Kind::Dog, 5);
        mind.pointer(200, 200);
        pass(mind, 1.0F);
        static_cast<void>(mind.heard());
        bool glad = false;
        bool dizzy = false;
        for (float t = 0.0F; t < 1.6F; t += kFrame)
        {
            mind.pointer(200.0F + (60.0F * std::sin(t * turnsASecond * 3.14159F)), 200.0F);
            mind.step(kFrame);
            for (const Heard& heard : mind.heard())
            {
                glad = glad || heard.sound == Sound::Purr;
                dizzy = dizzy || heard.sound == Sound::Bonk;
            }
        }
        return std::pair(glad, dizzy);
    };
    EXPECT_EQ(shaken(5.0F), std::pair(true, false));
    EXPECT_TRUE(shaken(12.0F).second);
    EXPECT_EQ(shaken(1.0F), std::pair(false, false)) << "a hand that only moves";
}

TEST(Buddy, LiesDownSleepsAndWakes)
{
    Mind mind(Kind::Rabbit, 5);
    mind.pointer(200, 200);
    pass(mind, 12.0F);
    EXPECT_GT(mind.pose().lie, 0.9F);
    EXPECT_FALSE(mind.asleep());
    pass(mind, 12.0F);
    EXPECT_TRUE(mind.asleep());
    EXPECT_LE(mind.pace(), 12) << "asleep it costs next to nothing";
    EXPECT_FALSE(mind.marks().empty());
    mind.pointer(205, 200);
    pass(mind, 0.3F);
    EXPECT_FALSE(mind.asleep());
    EXPECT_GT(mind.pose().bow, 0.3F) << "a stretch first";
}

TEST(Buddy, TheSameHandGivesTheSameDance)
{
    const auto dance = [](float frame) {
        Mind mind(Kind::Cat, 9);
        mind.pointer(100, 100);
        for (float t = 0.0F; t < 3.0F; t += frame)
        {
            mind.pointer(100.0F + (t * 90.0F), 100.0F);
            mind.step(frame);
            EXPECT_TRUE(std::isfinite(mind.x()) && std::isfinite(mind.pose().yaw));
        }
        pass(mind, 2.0F);
        return mind.x();
    };
    EXPECT_NEAR(dance(kFrame), dance(1.0F / 20.0F), 14.0F) << "a slow PC too";
    // A frame that took a second: nothing flies away.
    Mind mind(Kind::Dog, 1);
    mind.stand(Place::Beside);
    mind.pointer(0, 0);
    mind.pointer(4'000, 2'000);
    for (int i = 0; i < 40; ++i)
    {
        mind.step(1.0F);
    }
    EXPECT_NEAR(mind.x(), 4'033.0F, 20.0F);
}

TEST(Buddy, ItsSoundsAreSoftAndClean)
{
    for (std::size_t k = 0; k < kKinds; ++k)
    {
        for (std::size_t s = 0; s < kSounds; ++s)
        {
            const auto wave = soundOf(static_cast<Kind>(k), static_cast<Sound>(s));
            if (static_cast<Sound>(s) == Sound::TapLeft || static_cast<Sound>(s) == Sound::Lift)
            {
                EXPECT_NE(wave, soundOf(static_cast<Kind>(k), static_cast<Sound>(s), 1))
                    << "not the same click twice";
            }
            ASSERT_GT(wave.size(), 2'000U);
            EXPECT_LT(wave.size(), static_cast<std::size_t>(kSoundRate) * 2U);
            EXPECT_TRUE(
                std::ranges::all_of(wave, [](float v) { return std::isfinite(v) && std::abs(v) <= 0.7F; }));
            EXPECT_NEAR(wave.front(), 0.0F, 0.02F) << "no edge where it begins";
            EXPECT_NEAR(wave.back(), 0.0F, 0.02F);
        }
    }
}

TEST(UpdateNotice, GoesInThePlanByItself)
{
    rmw::bar::Plan plan;
    plan.update = rmw::bar::UpdateNotice{.version = "3.3.1", .arrived = false, .itself = true};
    EXPECT_FALSE(rmw::bar::isEmpty(plan)) << "somebody has to say it, look or no look";
    EXPECT_FALSE(rmw::bar::hasLook(plan));
    const auto read = rmw::bar::planFromJson(rmw::bar::toJson(plan));
    ASSERT_TRUE(read.has_value());
    EXPECT_EQ(read->update, plan.update);
    EXPECT_EQ(rmw::bar::after(plan, {}, L"C:\\rices\\b").update, plan.update);
    plan.update->version = "3.3.1/../../evil";
    EXPECT_FALSE(rmw::bar::planFromJson(rmw::bar::toJson(plan))->update.has_value())
        << "it goes in an address";
}

TEST(Buddy, GoesInThePlanByItself)
{
    rmw::bar::Plan plan;
    EXPECT_TRUE(rmw::bar::isEmpty(plan));
    plan.buddy = rmw::domain::BuddySettings{
        .kind = "dog", .coat = "caramel", .size = rmw::domain::DeskSize::Small, .volume = 30, .scarf = false};
    EXPECT_FALSE(rmw::bar::isEmpty(plan)) << "there without any look";
    EXPECT_FALSE(rmw::bar::hasLook(plan));
    const auto read = rmw::bar::planFromJson(rmw::bar::toJson(plan));
    ASSERT_TRUE(read.has_value());
    EXPECT_EQ(read->buddy, plan.buddy);
}

} // namespace

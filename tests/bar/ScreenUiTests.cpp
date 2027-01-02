// What is new on the screen, without one: the pet, the island, "Personalizar" and the pointer of a card that
// moves.

#include "EmbeddedUi.hpp"
#include "Panel.hpp"
#include "Pet.hpp"
#include "PetFriend.hpp"

#include "rmw/domain/Rice.hpp"

#include <gtest/gtest.h>
#include <slint-interpreter.h>

#include <algorithm>
#include <iostream>
#include <set>
#include <string>
#include <vector>

namespace
{

using namespace rmw::barapp;
using slint::interpreter::Value;

int solid(const rmw::providers::IconPixels& picture)
{
    int count = 0;
    for (std::size_t i = 3; i < picture.rgba.size(); i += 4)
    {
        count += picture.rgba[i] > 128 ? 1 : 0;
    }
    return count;
}

TEST(Pet, IsDrawnInEveryPoseAndCoat)
{
    std::set<std::vector<std::uint8_t>> coats;
    for (const std::string_view kind : {"cat", "mini"})
    {
        for (const std::string_view coat : rmw::domain::petCoats())
        {
            rmw::domain::PetConfig cat;
            cat.kind = std::string(kind);
            cat.coat = std::string(coat);
            for (const PetDoing doing : {PetDoing::Walk, PetDoing::Sit, PetDoing::Sleep, PetDoing::Fall,
                                         PetDoing::Held, PetDoing::Loved})
            {
                const auto picture = drawPet(cat, {doing, 0.6, false, 0.0, 0.0}, 1.25);
                EXPECT_EQ(picture.rgba.size(), static_cast<std::size_t>(picture.width) *
                                                   static_cast<std::size_t>(picture.height) * 4);
                EXPECT_GT(solid(picture), 300) << kind << " " << coat;
            }
            coats.insert(drawPet(cat, {}, 1.0).rgba);
            EXPECT_EQ(petPortrait(kind, coat, 56).width, 56);
            EXPECT_GT(solid(petPortrait(kind, coat, 56)), 500) << kind << " " << coat;
            EXPECT_FALSE(petName(coat, true).empty());
        }
    }
    EXPECT_EQ(coats.size(), rmw::domain::petCoats().size() * 2) << "no two alike";
    // Turned around, it is its own mirror.
    rmw::domain::PetConfig cat;
    const auto right = drawPet(cat, {PetDoing::Walk, 0.0, false, 0.0, 0.0}, 1.0);
    const auto left = drawPet(cat, {PetDoing::Walk, 0.0, true, 0.0, 0.0}, 1.0);
    EXPECT_EQ(solid(right), solid(left));
    EXPECT_NE(right.rgba, left.rgba);
    // The eyes look where the mouse is.
    rmw::domain::PetConfig eyes;
    eyes.kind = "eyes";
    EXPECT_NE(drawPet(eyes, {PetDoing::Sit, 0.5, false, 1.0, 0.0}, 1.0).rgba,
              drawPet(eyes, {PetDoing::Sit, 0.5, false, -1.0, 0.0}, 1.0).rgba);
}

TEST(Pet, KeepsToItsLedge)
{
    PetMind mind(7);
    mind.setLedge({100.0, 900.0, 700.0}, 1.0);
    EXPECT_EQ(mind.look().doing, PetDoing::Fall) << "it drops in";
    std::set<PetDoing> did;
    for (int i = 0; i < 60'000; ++i) // half an hour
    {
        mind.step(0.03);
        did.insert(mind.look().doing);
        ASSERT_GE(mind.x(), 100.0);
        ASSERT_LE(mind.x(), 900.0);
        ASSERT_LE(mind.y(), 700.0 + 1e-6);
    }
    EXPECT_TRUE(did.contains(PetDoing::Walk));
    EXPECT_TRUE(did.contains(PetDoing::Sit));
    EXPECT_TRUE(did.contains(PetDoing::Sleep));

    // Lifted, thrown, and down again.
    mind.grab();
    mind.carry(500.0, 300.0);
    EXPECT_DOUBLE_EQ(mind.y(), 300.0);
    mind.letGo(5'000.0, 0.0);
    for (int i = 0; i < 400 && mind.look().doing == PetDoing::Fall; ++i)
    {
        mind.step(0.016);
        ASSERT_LE(mind.x(), 900.0) << "the end of the ledge stops it";
    }
    EXPECT_EQ(mind.look().doing, PetDoing::Sit);
    EXPECT_DOUBLE_EQ(mind.y(), 700.0);

    // The bar became a short dock: it falls onto that.
    mind.setLedge({400.0, 500.0, 760.0}, 1.0);
    EXPECT_EQ(mind.look().doing, PetDoing::Fall);
    for (int i = 0; i < 200; ++i)
    {
        mind.step(0.016);
    }
    EXPECT_DOUBLE_EQ(mind.y(), 760.0);
    EXPECT_GE(mind.x(), 400.0);
    EXPECT_LE(mind.x(), 500.0);
    mind.love();
    EXPECT_EQ(mind.look().doing, PetDoing::Loved);
}

TEST(Pet, ClimbsOnTopOfAMenuAndComesBackDown)
{
    PetMind mind(3);
    const PetMind::Ledge bar{100.0, 900.0, 700.0};
    mind.setLedge(bar, 1.0);
    for (int i = 0; i < 400 && mind.moving(); ++i)
    {
        mind.step(0.016);
    }
    ASSERT_EQ(mind.look().doing, PetDoing::Sit);
    ASSERT_FALSE(mind.moving());

    // A menu opens over it: its top is the ledge now, 400 px up.
    const double x = mind.x();
    const PetMind::Ledge menu{std::max(100.0, x - 150.0), std::min(900.0, x + 150.0), 300.0};
    mind.setLedge(menu, 1.0);
    EXPECT_TRUE(mind.moving()) << "every frame counts on the way up";
    double seconds = 0.0;
    for (; seconds < 2.0 && mind.moving(); seconds += 0.016)
    {
        const double before = mind.y();
        mind.step(0.016);
        ASSERT_LT(mind.y(), before);
        ASSERT_GE(mind.y(), 300.0);
    }
    EXPECT_DOUBLE_EQ(mind.y(), 300.0);
    EXPECT_LT(seconds, 0.4) << "about as long as the menu takes to open";

    // It closes.
    const double up = mind.x();
    mind.setLedge(bar, 1.0);
    EXPECT_EQ(mind.look().doing, PetDoing::Fall);
    for (int i = 0; i < 400 && mind.moving(); ++i)
    {
        mind.step(0.016);
    }
    EXPECT_DOUBLE_EQ(mind.y(), 700.0);
    EXPECT_DOUBLE_EQ(mind.x(), up) << "straight down";
}

TEST(CropFrame, ShowsTheShapeItIsAskedFor)
{
    CropFrame frame;
    frame.resize(40, 20, 2);
    std::ranges::fill(frame.drawn(), slint::Rgb8Pixel{200, 100, 50});
    frame.painted({0, 0, 80, 40});
    std::vector<std::uint32_t> out(60 * 40);
    CropFrame::Shape shape;
    shape.left = 10.0;
    shape.width = 20.0;
    shape.height = 10.0;
    shape.radius = 5.0;
    frame.compose(out, 60, 40, 10, 10, shape);
    const auto at = [&](int x, int y) {
        return out[(static_cast<std::size_t>(y) * 60) + static_cast<std::size_t>(x)];
    };
    EXPECT_EQ(at(30, 15), 0xFFC86432U) << "its middle, in its color";
    EXPECT_EQ(at(20, 10) >> 24U, 0U) << "its corner is cut round";
    EXPECT_EQ(at(12, 15), 0U) << "and the rest is not there";
    shape.shadow = 0.5;
    shape.spread = 10.0;
    frame.compose(out, 60, 40, 10, 10, shape);
    EXPECT_GT(at(30, 22) >> 24U, 0U) << "but for its shadow";
    EXPECT_EQ(at(30, 22) & 0xFFFFFFU, 0U);
    // Wider than what is drawn, for a moment: its edge goes on.
    shape = {-5.0, 0.0, 50.0, 20.0, 0.0, 0.0, 0.0};
    frame.compose(out, 60, 40, 10, 10, shape);
    EXPECT_EQ(at(6, 20), 0xFFC86432U);
}

// A panel's source compiles as it is, and has what the program sets.
void compiles(const char* name, const std::vector<const char*>& properties,
              const std::vector<const char*>& callbacks)
{
    slint::interpreter::ComponentCompiler compiler;
    const auto definition = compiler.build_from_source(std::string(uiSource(name)), name);
    for (const auto& diagnostic : compiler.diagnostics())
    {
        if (diagnostic.level == slint::interpreter::DiagnosticLevel::Error)
        {
            ADD_FAILURE() << name << ":" << diagnostic.line << ": " << std::string_view(diagnostic.message);
        }
    }
    ASSERT_TRUE(definition.has_value()) << name;
    std::set<std::string> has;
    for (const auto& property : definition->properties())
    {
        has.insert(std::string(property.property_name));
    }
    for (const char* property : properties)
    {
        EXPECT_TRUE(has.contains(property)) << name << " has no " << property;
    }
    std::set<std::string> can;
    for (const auto& callback : definition->callbacks())
    {
        can.insert(std::string(callback));
    }
    for (const char* callback : callbacks)
    {
        EXPECT_TRUE(can.contains(callback)) << name << " has no " << callback;
    }
}

// The animals of the mouse, as pets: each in each of its coats, whatever it is doing, with its feet on the ground.
TEST(Pets, TheAnimalsOfTheMouseWalkOnTheBarToo)
{
    using rmw::barapp::PetDoing;
    int animals = 0;
    for (const std::string_view kind : rmw::domain::petKinds())
    {
        const auto animal = rmw::barapp::friendOf(kind);
        if (!animal)
        {
            continue;
        }
        ++animals;
        std::set<std::vector<std::uint8_t>> coats;
        for (const auto& coat : rmw::bar::buddy::coatsOf(*animal))
        {
            EXPECT_TRUE(rmw::domain::petWears(kind, coat.id)) << kind << " " << coat.id;
            rmw::domain::PetConfig pet;
            pet.kind = kind;
            pet.coat = coat.id;
            for (const auto doing : {PetDoing::Walk, PetDoing::Sit, PetDoing::Sleep, PetDoing::Fall, PetDoing::Held, PetDoing::Loved})
            {
                const auto picture = rmw::barapp::drawPet(pet, {doing, 0.3, false, 0.0, 0.0}, 1.5);
                ASSERT_GT(picture.width, 0);
                bool feet = false;
                for (std::size_t i = picture.rgba.size() - (static_cast<std::size_t>(picture.width) * 4 * 4); i < picture.rgba.size(); i += 4)
                {
                    feet = feet || picture.rgba[i + 3] > 200;
                }
                EXPECT_TRUE(feet || doing == PetDoing::Loved) << kind << " " << coat.id << " " << static_cast<int>(doing);
            }
            coats.insert(rmw::barapp::petPortrait(kind, coat.id, 56).rgba);
        }
        EXPECT_EQ(coats.size(), rmw::bar::buddy::coatsOf(*animal).size()) << kind << ": no two alike";
    }
    EXPECT_EQ(animals, 7);
}

// It grows with what was focused: each stage is larger than the one before it.
TEST(Pets, AnAnimalGrowsWithTheFocus)
{
    namespace buddy = rmw::bar::buddy;
    EXPECT_EQ(buddy::stageOf(0), 0);
    EXPECT_EQ(buddy::stageOf((5 * 3'600) - 1), 0);
    EXPECT_EQ(buddy::stageOf(5 * 3'600), 1);
    EXPECT_EQ(buddy::stageOf(25 * 3'600), 2);
    EXPECT_EQ(buddy::stageOf(4'000 * 3'600), 3);
    rmw::domain::PetConfig pet;
    pet.kind = "brasa";
    int before = 0;
    for (int stage = 0; stage < 4; ++stage)
    {
        rmw::barapp::PetLook look;
        look.stage = stage;
        const auto picture = rmw::barapp::drawPet(pet, look, 2.0);
        EXPECT_GT(picture.height, before) << stage;
        before = picture.height;
    }
}

TEST(ScreenUi, TheIslandAndThePanelAreWhole)
{
    compiles("island", {"tint",        "foreground",  "accent",     "on",         "open",        "rest",
                        "rest-text",   "levels",      "look-x",     "look-y",     "shut",        "tabs",
                        "tab",         "now",         "words",      "music",      "level",       "muted",
                        "has-volume",  "apps",        "remaining",  "part",       "study",       "minutes",
                        "tasks",       "files",       "files-over", "want-width", "want-height", "rest-width",
                        "rest-height", "page-height", "notch",      "glow",       "tone",        "tone-on",
                        "face",        "snug"},
             {"chosen", "act", "set-level", "mute", "toggle-task", "remove-task", "add-task", "open-file",
              "drag-file", "remove-file"});
    compiles("customize",
             {"tint",       "foreground", "accent",     "on",          "radius",  "words",   "tab",
              "has-bar",    "can-undo",   "pieces",     "desk",        "styles",  "pets",    "thickness",
              "corners",    "margin",     "clear",      "grounds",     "letters", "ground",  "letter",
              "line-icons", "names",      "edge",       "reserve",     "hides",   "fits",    "pet-pictures",
              "island",     "pet-group", "want-width", "want-height", "clears",  "pet-size"},
             {"done", "undo", "piece", "piece-dragged", "piece-dropped", "desk-piece", "style", "slide",
              "slid", "paint", "flip", "move", "pet"});
}

} // namespace

#include "ModelSamples.hpp"

#include "rmw/base/Limits.hpp"
#include "rmw/model/Model.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

// A companion of one's own: what is read of a 3D model, what is refused, and how it is drawn.
namespace
{

using namespace rmw;
using bar::buddy::kFeetX;
using bar::buddy::kFeetY;
using bar::buddy::Picture;
using model::Action;
using model::Problem;
using test::GlbWriter;
using test::Json;

Result<model::Model> open(GlbWriter glb)
{
    return model::load(glb.file(), test::openPicture);
}
Problem problemIn(GlbWriter glb)
{
    const auto read = open(std::move(glb));
    return read ? Problem::None : model::problemOf(read.error());
}

Picture drawn(const model::Model& model, const model::State& state = {}, const model::Fit& fit = {},
              float scale = 1.6F)
{
    model::Painter painter;
    Picture picture;
    painter.draw(model, state, fit, scale, picture);
    return picture;
}

struct Extent
{
    int left = 10'000;
    int right = -1;
    int top = 10'000;
    int bottom = -1;
    int pixels = 0;
};
// Of what is solid: not the shadow.
Extent extentOf(const Picture& picture)
{
    Extent e;
    for (int y = 0; y < picture.height; ++y)
    {
        for (int x = 0; x < picture.width; ++x)
        {
            const auto i = (static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.width)) +
                           static_cast<std::size_t>(x);
            if ((picture.bgra[i] >> 24U) > 128)
            {
                e = {std::min(e.left, x), std::max(e.right, x), std::min(e.top, y), std::max(e.bottom, y),
                     e.pixels + 1};
            }
        }
    }
    return e;
}
// At a place given from its feet, up and to our right.
std::uint32_t pixelAt(const Picture& picture, float x, float y, float scale = 1.6F)
{
    const auto column = static_cast<std::size_t>((kFeetX + x) * scale);
    const auto row = static_cast<std::size_t>((kFeetY - y) * scale);
    return picture.bgra[(row * static_cast<std::size_t>(picture.width)) + column];
}
int redOf(std::uint32_t pixel)
{
    return static_cast<int>((pixel >> 16U) & 0xFFU);
}
int greenOf(std::uint32_t pixel)
{
    return static_cast<int>((pixel >> 8U) & 0xFFU);
}
int blueOf(std::uint32_t pixel)
{
    return static_cast<int>(pixel & 0xFFU);
}

// A box `half` to each side, standing on the ground.
GlbWriter box(test::Point half, test::Point color = {0.8F, 0.1F, 0.1F})
{
    GlbWriter glb;
    const auto material = glb.material(color);
    test::Surface surface;
    surface.block({0.0F, half[1], 0.0F}, half, 0.3F);
    glb.json["meshes"].push_back({{"primitives", {surface.to(glb, material)}}});
    glb.node({{"mesh", 0}});
    return glb;
}

TEST(Model, ReadsWhatAModelSaysOfItself)
{
    const auto robot = open(test::robot());
    ASSERT_TRUE(robot.has_value());
    EXPECT_EQ(robot->about().name, "Little robot");
    EXPECT_EQ(robot->about().clips.size(), 4U);
    EXPECT_TRUE(robot->has(Action::Idle));
    EXPECT_TRUE(robot->has(Action::Walk));
    EXPECT_TRUE(robot->has(Action::Run));
    EXPECT_TRUE(robot->has(Action::Jump));
    EXPECT_FALSE(robot->has(Action::Sleep));
    EXPECT_TRUE(robot->about().notes.empty());

    const auto rocket = open(test::rocket());
    ASSERT_TRUE(rocket.has_value());
    ASSERT_EQ(rocket->about().notes.size(), 1U);
    EXPECT_TRUE(rocket->about().notes[0] == model::Note::NoClips);
    EXPECT_GT(rocket->about().bytes, 1'000U);
}

TEST(Model, AWishedClipIsTheOnePlayed)
{
    model::Wishes wishes;
    wishes.clips[static_cast<std::size_t>(Action::Sleep)] = "Armature|Pulo";
    const auto robot = model::load(test::robot().file(), test::openPicture, wishes);
    ASSERT_TRUE(robot.has_value());
    EXPECT_TRUE(robot->has(Action::Sleep));
    EXPECT_EQ(robot->about().plays[static_cast<std::size_t>(Action::Sleep)], 3);
}

TEST(Model, StandsOnItsFeetAsLargeAsTheOthersWhateverItsMeasures)
{
    for (const float measure : {0.001F, 1.0F, 250.0F})
    {
        for (const test::Point half :
             {test::Point{0.5F, 1.0F, 0.5F}, test::Point{2.0F, 0.3F, 0.4F}, test::Point{0.1F, 3.0F, 0.1F}})
        {
            auto glb = box({half[0] * measure, half[1] * measure, half[2] * measure});
            // (Far from where it should be.)
            glb.json["nodes"][0]["translation"] = {9.0F * measure, -4.0F * measure, 3.0F * measure};
            const auto model = open(std::move(glb));
            ASSERT_TRUE(model.has_value());
            const Extent e = extentOf(drawn(*model));
            EXPECT_NEAR(static_cast<float>(e.left + e.right) * 0.5F, kFeetX * 1.6F, 3.0F);
            EXPECT_NEAR(static_cast<float>(e.bottom), kFeetY * 1.6F, 20.0F);
            EXPECT_GT(std::max(e.right - e.left, e.bottom - e.top), 90);
            EXPECT_LT(e.bottom - e.top, 124);
            EXPECT_LT(e.right - e.left, 124);
        }
    }
}

TEST(Model, CanBeTurnedSizedAndLifted)
{
    const auto model = open(box({0.9F, 0.8F, 0.3F}));
    ASSERT_TRUE(model.has_value());
    const Extent front = extentOf(drawn(*model));
    const Extent side = extentOf(drawn(*model, {}, {.quarters = 1}));
    EXPECT_LT(side.right - side.left, (front.right - front.left) * 2 / 3);
    const Extent around = extentOf(drawn(*model, {}, {.quarters = -4}));
    EXPECT_EQ(around.pixels, front.pixels);
    const Extent small = extentOf(drawn(*model, {}, {.size = 0.5F}));
    EXPECT_LT(small.right - small.left, (front.right - front.left) * 2 / 3);
    const Extent high = extentOf(drawn(*model, {}, {.height = 10.0F}));
    EXPECT_NEAR(static_cast<float>(front.bottom - high.bottom), 15.5F, 2.0F);
    // As large as it goes, nothing of it is cut.
    const Picture large = drawn(*model, {}, {.size = 9.0F});
    const Extent e = extentOf(large);
    EXPECT_GT(e.left, 0);
    EXPECT_GT(e.top, 0);
    EXPECT_LT(e.right, large.width - 1);
}

TEST(Model, LooksWhereThePoseLooks)
{
    // Its front (+Z) is blue: seen at yaw 0, on our right at a quarter turn, and not from behind.
    GlbWriter glb;
    const auto red = glb.material({0.8F, 0.05F, 0.05F});
    const auto blue = glb.material({0.05F, 0.05F, 0.9F});
    test::Surface body;
    body.block({0.0F, 1.0F, 0.0F}, {0.6F, 1.0F, 0.6F}, 0.3F);
    test::Surface face;
    face.block({0.0F, 1.0F, 0.6F}, {0.4F, 0.6F, 0.2F}, 0.3F);
    glb.json["meshes"].push_back({{"primitives", {body.to(glb, red), face.to(glb, blue)}}});
    glb.node({{"mesh", 0}});
    const auto model = open(std::move(glb));
    ASSERT_TRUE(model.has_value());
    const auto blues = [&](float yaw) {
        model::State state;
        state.pose.yaw = yaw;
        const Picture picture = drawn(*model, state);
        float sum = 0.0F;
        int many = 0;
        for (std::size_t i = 0; i < picture.bgra.size(); ++i)
        {
            if (blueOf(picture.bgra[i]) > redOf(picture.bgra[i]) + 80)
            {
                sum += static_cast<float>(i % static_cast<std::size_t>(picture.width)) - (kFeetX * 1.6F);
                ++many;
            }
        }
        return std::pair(many, many > 0 ? sum / static_cast<float>(many) : 0.0F);
    };
    EXPECT_GT(blues(0.0F).first, 500);
    EXPECT_NEAR(blues(0.0F).second, 0.0F, 2.0F);
    EXPECT_GT(blues(1.5F).second, 15.0F);
    EXPECT_LT(blues(-1.5F).second, -15.0F);
    EXPECT_EQ(blues(3.14F).first, 0);
}

TEST(Model, IsPremultipliedOutlinedAndNotCut)
{
    for (auto& sample : {test::rocket(), test::boat(), test::robot()})
    {
        const auto model = open(sample);
        ASSERT_TRUE(model.has_value());
        for (const float scale : {1.0F, 1.25F, 1.6F, 3.0F})
        {
            const Picture picture = drawn(*model, {}, {}, scale);
            EXPECT_EQ(picture.width, static_cast<int>(std::ceil(bar::buddy::kWide * scale)));
            EXPECT_TRUE(std::ranges::all_of(picture.bgra, [](std::uint32_t p) {
                const std::uint32_t a = p >> 24U;
                return ((p >> 16U) & 0xFFU) <= a && ((p >> 8U) & 0xFFU) <= a && (p & 0xFFU) <= a;
            }));
            const Extent e = extentOf(picture);
            EXPECT_GT(e.pixels, static_cast<int>(800.0F * scale * scale));
            EXPECT_GT(e.left, 0);
            EXPECT_GT(e.top, 0);
            // The line around it is white.
            const std::uint32_t edge =
                picture.bgra[(static_cast<std::size_t>((e.top + e.bottom) / 2) *
                              static_cast<std::size_t>(picture.width)) +
                             static_cast<std::size_t>(e.left) +
                             static_cast<std::size_t>(std::ranges::count_if(
                                 std::span(picture.bgra)
                                     .subspan((static_cast<std::size_t>((e.top + e.bottom) / 2) *
                                               static_cast<std::size_t>(picture.width)) +
                                                  static_cast<std::size_t>(e.left),
                                              static_cast<std::size_t>(e.right - e.left) / 2),
                                 [](std::uint32_t p) { return (p >> 24U) < 255; }))];
            EXPECT_GT(redOf(edge), 240);
            EXPECT_GT(greenOf(edge), 240);
        }
    }
}

TEST(Model, WearsItsPicture)
{
    GlbWriter glb;
    const auto material = glb.material({1.0F, 1.0F, 1.0F}, true);
    const auto file = test::picture(64, 64, [](std::uint32_t x, std::uint32_t y) {
        return x < 32 ? (y < 32 ? 0xFFFF0000U : 0xFF00FF00U) : (y < 32 ? 0xFF0000FFU : 0xFFFFFF00U);
    });
    glb.json["images"] = {{{"bufferView", glb.view(file.data(), file.size())}}};
    glb.json["textures"] = {{{"source", 0}}};
    glb.json["materials"][0]["pbrMetallicRoughness"]["baseColorTexture"] = {{"index", 0}};
    test::Surface wall;
    wall.at = {-1, 0, 0, 1, 0, 0, 1, 2, 0, -1, 2, 0};
    wall.uv = {0, 1, 1, 1, 1, 0, 0, 0};
    wall.order = {0, 1, 2, 0, 2, 3};
    glb.json["meshes"].push_back({{"primitives", {wall.to(glb, material)}}});
    glb.node({{"mesh", 0}});
    const auto model = open(glb);
    ASSERT_TRUE(model.has_value());
    const Picture picture = drawn(*model);
    const std::uint32_t red = pixelAt(picture, -14.0F, 44.0F);
    const std::uint32_t blue = pixelAt(picture, 14.0F, 44.0F);
    const std::uint32_t green = pixelAt(picture, -14.0F, 14.0F);
    EXPECT_GT(redOf(red), 150);
    EXPECT_LT(greenOf(red), 90);
    EXPECT_GT(blueOf(blue), 150);
    EXPECT_LT(redOf(blue), 90);
    EXPECT_GT(greenOf(green), 150);
    EXPECT_LT(redOf(green), 90);

    // Without who opens it, it is there all the same, in its plain color.
    const auto plain = model::load(glb.file(), {});
    ASSERT_TRUE(plain.has_value());
    EXPECT_TRUE(std::ranges::find(plain->about().notes, model::Note::NoTexture) !=
                plain->about().notes.end());

    // And what the picture does not cover is not there.
    const auto hole = test::picture(
        64, 64, [](std::uint32_t x, std::uint32_t) { return x < 32 ? 0xFFFF0000U : 0x00FF0000U; });
    glb.json["images"][0]["bufferView"] = glb.view(hole.data(), hole.size());
    glb.json["materials"][0]["alphaMode"] = "MASK";
    const auto half = open(glb);
    ASSERT_TRUE(half.has_value());
    EXPECT_GT(pixelAt(drawn(*half), -14.0F, 30.0F) >> 24U, 250U);
    EXPECT_LT(pixelAt(drawn(*half), 14.0F, 30.0F) >> 24U, 60U);
}

TEST(Model, IsSeenFromOneSideOrFromBoth)
{
    const auto wall = [](bool both) {
        GlbWriter glb;
        const auto material = glb.material({0.8F, 0.1F, 0.1F}, both);
        test::Surface surface;
        surface.at = {-1, 0, 0, 1, 0, 0, 0, 2, 0};
        surface.order = {0, 1, 2};
        glb.json["meshes"].push_back({{"primitives", {surface.to(glb, material)}}});
        glb.node({{"mesh", 0}});
        return glb;
    };
    model::State behind;
    behind.pose.yaw = 3.14159F;
    EXPECT_GT(extentOf(drawn(*open(wall(false)))).pixels, 1'000);
    EXPECT_EQ(extentOf(drawn(*open(wall(false)), behind)).pixels, 0);
    EXPECT_GT(extentOf(drawn(*open(wall(true)), behind)).pixels, 1'000);
    // In a mirror, what was its front still is.
    auto mirror = wall(false);
    mirror.json["nodes"][0]["scale"] = {-1.0F, 1.0F, 1.0F};
    EXPECT_GT(extentOf(drawn(*open(mirror))).pixels, 1'000);
}

// How far apart two pictures are: pixels that are not alike.
int unlike(const Picture& a, const Picture& b)
{
    int many = 0;
    for (std::size_t i = 0; i < a.bgra.size(); ++i)
    {
        many += std::abs(redOf(a.bgra[i]) - redOf(b.bgra[i])) +
                            std::abs(greenOf(a.bgra[i]) - greenOf(b.bgra[i])) >
                        60
                    ? 1
                    : 0;
    }
    return many;
}

TEST(Model, WalksWhereItIs)
{
    const auto robot = open(test::robot());
    ASSERT_TRUE(robot.has_value());
    model::State state;
    state.pose.yaw = 1.57F;
    for (const Action action : {Action::Walk, Action::Run})
    {
        state.now = {action, 0.0F};
        const Picture first = drawn(*robot, state);
        for (const float at : {0.15F, 0.3F, 0.45F, 0.59F})
        {
            state.now.at = at;
            const Picture later = drawn(*robot, state);
            const Extent e = extentOf(later);
            EXPECT_NEAR(static_cast<float>(e.left + e.right) * 0.5F, kFeetX * 1.6F, 9.0F);
            EXPECT_NEAR(static_cast<float>(e.bottom), kFeetY * 1.6F, 14.0F);
            EXPECT_GT(unlike(first, later), at < 0.5F ? 60 : 0);
        }
    }
}

TEST(Model, LivesAsTheMindDoes)
{
    const auto robot = open(test::robot());
    const auto rocket = open(test::rocket());
    ASSERT_TRUE(robot.has_value() && rocket.has_value());
    constexpr float kFrame = 1.0F / 60.0F;
    for (const auto* model : {&*robot, &*rocket})
    {
        model::Life life;
        model::Moment moment;
        const auto pass = [&](float seconds, float speed) {
            for (float t = 0.0F; t < seconds; t += kFrame)
            {
                moment.x += speed * kFrame;
                life.step(*model, moment, kFrame);
            }
            return life.state().now.action;
        };
        EXPECT_TRUE(pass(0.5F, 0.0F) == Action::Idle);
        EXPECT_TRUE(pass(0.5F, 90.0F) == Action::Walk);
        EXPECT_TRUE(pass(0.5F, 500.0F) == Action::Run);
        EXPECT_GT(life.state().moving, 0.8F);
        EXPECT_TRUE(pass(1.0F, 0.0F) == Action::Idle);
        moment.up = 0.5F;
        EXPECT_TRUE(pass(0.1F, 0.0F) == Action::Jump);
        moment.up = 0.0F;
        EXPECT_TRUE(pass(0.5F, 0.0F) == Action::Idle);
        EXPECT_NEAR(life.state().blend, 1.0F, 1e-4F);
        moment.x += 3'000.0F; // put somewhere else: it did not run there
        EXPECT_TRUE(pass(kFrame, 0.0F) == Action::Idle);
        const Extent awake = extentOf(drawn(*model, life.state()));
        moment.asleep = true;
        EXPECT_TRUE(pass(6.0F, 0.0F) == Action::Sleep);
        EXPECT_NEAR(life.state().asleep, 1.0F, 1e-4F);
        // With no clip for it, it lies down, on the ground.
        const Extent asleep = extentOf(drawn(*model, life.state()));
        EXPECT_LT(asleep.bottom - asleep.top, (awake.bottom - awake.top) * 4 / 5);
        EXPECT_NEAR(static_cast<float>(asleep.bottom), kFeetY * 1.6F, 14.0F);
    }
}

TEST(Model, TheLandingAndTheJumpAreSeen)
{
    const auto rocket = open(test::rocket());
    ASSERT_TRUE(rocket.has_value());
    const Extent still = extentOf(drawn(*rocket));
    model::State state;
    state.now.action = Action::Jump;
    state.pose.lift = 20.0F;
    EXPECT_NEAR(static_cast<float>(still.bottom - extentOf(drawn(*rocket, state)).bottom), 31.0F, 3.0F);
    state.pose.lift = 0.0F;
    state.pose.squash = 0.85F;
    const Extent landed = extentOf(drawn(*rocket, state));
    EXPECT_LT(landed.bottom - landed.top, still.bottom - still.top - 6);
    EXPECT_GT(landed.right - landed.left, still.right - still.left);
}

TEST(Model, KnowsAClipByItsName)
{
    const auto says = [](std::string_view name, Action action) {
        const auto named = model::actionNamed(name);
        return named && named->action == action;
    };
    EXPECT_TRUE(says("Idle", Action::Idle));
    EXPECT_TRUE(says("Armature|mixamo.com|Walking", Action::Walk));
    EXPECT_TRUE(says("walk_cycle_01", Action::Walk));
    EXPECT_TRUE(says("RunFast", Action::Run));
    EXPECT_TRUE(says("CORRENDO", Action::Run));
    EXPECT_TRUE(says("Ação.Andar", Action::Walk));
    EXPECT_TRUE(says("caminhada", Action::Walk));
    EXPECT_TRUE(says("Pulo", Action::Jump));
    EXPECT_TRUE(says("Jump_Idle", Action::Jump));
    EXPECT_TRUE(says("SittingIdle", Action::Sit));
    EXPECT_TRUE(says("sentado", Action::Sit));
    EXPECT_TRUE(says("Dormindo", Action::Sleep));
    EXPECT_TRUE(says("sleep", Action::Sleep));
    EXPECT_TRUE(says("parado", Action::Idle));
    EXPECT_FALSE(model::actionNamed("Dance").has_value());
    EXPECT_FALSE(model::actionNamed("").has_value());
    EXPECT_FALSE(model::actionNamed("Trunk").has_value());
    EXPECT_LT(model::actionNamed("Walk")->sure, model::actionNamed("Walk_Back")->sure);
    EXPECT_LT(model::actionNamed("Jump")->sure, model::actionNamed("Jump_Land")->sure);
}

TEST(Model, ALotOfDetailIsDrawnWithLessAndLooksTheSame)
{
    const auto plain = open(test::robot(24));
    const auto heavy = open(test::robot(96));
    ASSERT_TRUE(plain.has_value() && heavy.has_value());
    EXPECT_GT(heavy->about().triangles, 100'000U);
    EXPECT_LE(heavy->about().drawn, 24'000U);
    EXPECT_TRUE(heavy->about().notes.front() == model::Note::Lighter);
    const Picture a = drawn(*plain);
    const Picture b = drawn(*heavy);
    EXPECT_LT(unlike(a, b), extentOf(a).pixels / 25);
}

TEST(Model, SaysWhatIsWrongInPlainWords)
{
    const auto of = [](std::vector<std::byte> file) {
        const auto read = model::load(file, test::openPicture);
        return read ? Problem::None : model::problemOf(read.error());
    };
    EXPECT_TRUE(of({}) == Problem::NotAModel);
    EXPECT_TRUE(of(std::vector<std::byte>(100)) == Problem::NotAModel);
    auto old = test::rocket().file();
    old[4] = std::byte{1};
    EXPECT_TRUE(of(old) == Problem::OldVersion);
    EXPECT_TRUE(of(std::vector<std::byte>(limits::kModelMaxBytes + 1)) == Problem::TooBig);
    EXPECT_TRUE(of(GlbWriter::wrap("{", {})) == Problem::Damaged);
    EXPECT_TRUE(of(GlbWriter::wrap("[]", {})) == Problem::Damaged);
    EXPECT_TRUE(of(GlbWriter::wrap("{}", {})) == Problem::Nothing);

    const auto needs = [](const char* extension) {
        auto glb = test::rocket();
        glb.json["extensionsRequired"] = {extension};
        return problemIn(glb);
    };
    EXPECT_TRUE(needs("KHR_draco_mesh_compression") == Problem::Compressed);
    EXPECT_TRUE(needs("EXT_meshopt_compression") == Problem::Compressed);
    EXPECT_TRUE(needs("KHR_texture_basisu") == Problem::Textures);
    EXPECT_TRUE(needs("EXT_texture_webp") == Problem::Textures);
    EXPECT_TRUE(needs("EXT_something_else") == Problem::Needs);
    EXPECT_TRUE(needs("KHR_materials_unlit") == Problem::None);

    auto sparse = test::rocket();
    sparse.json["accessors"][0]["sparse"] = {{"count", 1}};
    EXPECT_TRUE(problemIn(sparse) == Problem::Sparse);
    auto outside = test::rocket();
    outside.json["buffers"][0]["uri"] = "rocket.bin";
    EXPECT_TRUE(problemIn(outside) == Problem::Outside);
    auto picture = test::boat();
    picture.json["images"][0]["uri"] = "http://example.com/a.png";
    EXPECT_TRUE(problemIn(picture) == Problem::Outside);

    for (std::size_t i = 1; i <= static_cast<std::size_t>(Problem::Nothing); ++i)
    {
        EXPECT_FALSE(model::wordsOf(static_cast<Problem>(i), false).empty());
        EXPECT_FALSE(model::wordsOf(static_cast<Problem>(i), true).empty());
    }
    EXPECT_TRUE(model::problemOf(Error(ErrorCode::Io, "x", 9999)) == Problem::None);
}

TEST(Model, RefusesAFileThatPointsOutsideItself)
{
    using Spoil = void (*)(Json&);
    const std::vector<std::pair<const char*, Spoil>> spoils = {
        {"a list past the end", [](Json& j) { j["accessors"][0]["count"] = 400'000; }},
        {"a list of none", [](Json& j) { j["accessors"][0]["count"] = 0; }},
        {"a list of less than none", [](Json& j) { j["accessors"][0]["count"] = -3; }},
        {"a list of too many", [](Json& j) { j["accessors"][0]["count"] = 4'000'000'000U; }},
        {"a count that goes round",
         [](Json& j) { j["accessors"][0]["count"] = 18'446'744'073'709'551'615U; }},
        {"half a count", [](Json& j) { j["accessors"][0]["count"] = 1.5; }},
        {"an offset past the end", [](Json& j) { j["accessors"][0]["byteOffset"] = 4'294'967'290U; }},
        {"a view past the end", [](Json& j) { j["bufferViews"][0]["byteLength"] = 4'294'967'290U; }},
        {"a view from past the end", [](Json& j) { j["bufferViews"][0]["byteOffset"] = 4'294'967'290U; }},
        {"a view before the start", [](Json& j) { j["bufferViews"][0]["byteOffset"] = -4; }},
        {"a small stride", [](Json& j) { j["bufferViews"][0]["byteStride"] = 4; }},
        {"a huge stride", [](Json& j) { j["bufferViews"][0]["byteStride"] = 4'000'000'000U; }},
        {"no such view", [](Json& j) { j["accessors"][0]["bufferView"] = 9'999; }},
        {"no such list", [](Json& j) { j["meshes"][0]["primitives"][0]["attributes"]["POSITION"] = 9'999; }},
        {"no such kind", [](Json& j) { j["accessors"][0]["componentType"] = 5'130; }},
        {"no such type", [](Json& j) { j["accessors"][0]["type"] = "VEC9"; }},
        {"no such material", [](Json& j) { j["meshes"][0]["primitives"][0]["material"] = 77; }},
        {"no such mesh", [](Json& j) { j["nodes"].back()["mesh"] = 77; }},
        {"no such skin", [](Json& j) { j["nodes"].back()["skin"] = 77; }},
        {"no such buffer", [](Json& j) { j["bufferViews"][0]["buffer"] = 1; }},
        {"a buffer longer than it is", [](Json& j) { j["buffers"][0]["byteLength"] = 1'000'000'000; }},
        {"no such joint", [](Json& j) { j["skins"][0]["joints"][2] = 500; }},
        {"fewer bones than it uses", [](Json& j) { j["skins"][0]["joints"] = {0}; }},
        {"no bones", [](Json& j) { j["skins"][0]["joints"] = Json::array(); }},
        {"bones at rest cut short", [](Json& j) { j["skins"][0]["inverseBindMatrices"] = 0; }},
        {"a clip of no node", [](Json& j) { j["animations"][0]["channels"][0]["target"]["node"] = 900; }},
        {"a clip of no list", [](Json& j) { j["animations"][0]["samplers"][0]["output"] = 900; }},
        {"a clip of other lengths",
         [](Json& j) {
             j["animations"][0]["samplers"][0]["output"] = j["animations"][1]["samplers"][0]["input"];
         }},
        {"a clip with no sampler", [](Json& j) { j["animations"][0]["channels"][0]["sampler"] = 90; }},
        {"no such scene", [](Json& j) { j["scene"] = 4; }},
        {"a scene of no node", [](Json& j) { j["scenes"][0]["nodes"] = {400}; }},
        {"nodes that go round", [](Json& j) { j["nodes"][1]["children"] = {0}; }},
        {"a node of itself", [](Json& j) { j["nodes"][1]["children"] = {1}; }},
        {"a node of two", [](Json& j) { j["nodes"][2]["children"] = {3}; }},
        {"words for numbers", [](Json& j) { j["nodes"][0]["translation"] = {"a", "b", "c"}; }},
        {"too few numbers", [](Json& j) { j["nodes"][0]["rotation"] = {1, 2}; }},
        {"nodes that are not a list", [](Json& j) { j["nodes"] = 7; }},
        {"a mesh that is a word", [](Json& j) { j["meshes"][0] = "x"; }},
        {"other lengths",
         [](Json& j) {
             j["meshes"][0]["primitives"][0]["attributes"]["NORMAL"] =
                 j["meshes"][0]["primitives"][1]["attributes"]["NORMAL"];
         }},
        {"an unknown mode", [](Json& j) { j["meshes"][0]["primitives"][0]["mode"] = 11; }},
    };
    for (const auto& [name, spoil] : spoils)
    {
        auto glb = test::robot();
        glb.json["buffers"][0]["byteLength"] = glb.bytes.size();
        spoil(glb.json);
        const Problem problem = problemIn(glb);
        EXPECT_TRUE(problem == Problem::Damaged || problem == Problem::TooMuch) << name;
    }
}

TEST(Model, RefusesNumbersThatAreNot)
{
    for (const float bad :
         {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), 3e38F})
    {
        auto glb = box({0.5F, 0.5F, 0.5F});
        std::memcpy(glb.bytes.data() + 24, &bad, 4);
        EXPECT_TRUE(problemIn(glb) == Problem::Damaged);
    }
    // An index past the last vertex.
    auto glb = box({0.5F, 0.5F, 0.5F});
    const auto which = glb.json["meshes"][0]["primitives"][0]["indices"].get<std::size_t>();
    const auto view = glb.json["accessors"][which]["bufferView"].get<std::size_t>();
    const std::uint32_t far = 100'000;
    std::memcpy(glb.bytes.data() + glb.json["bufferViews"][view]["byteOffset"].get<std::size_t>() + 8, &far,
                4);
    EXPECT_TRUE(problemIn(glb) == Problem::Damaged);
    // Sizes that only together are too much for a number: nothing is drawn, and nothing falls.
    auto huge = test::robot();
    for (auto& node : huge.json["nodes"])
    {
        node["scale"] = {1e29F, 1e29F, 1e29F};
    }
    EXPECT_FALSE(problemIn(huge) == Problem::None);
}

TEST(Model, HasLimits)
{
    auto deep = box({0.5F, 0.5F, 0.5F});
    for (std::size_t i = 0; i < limits::kModelMaxDepth + 5; ++i)
    {
        deep.node({{"children", {i}}}, false);
    }
    EXPECT_TRUE(problemIn(deep) == Problem::TooMuch);

    auto nodes = box({0.5F, 0.5F, 0.5F});
    for (std::size_t i = 0; i < limits::kModelMaxNodes; ++i)
    {
        nodes.node(Json::object());
    }
    EXPECT_TRUE(problemIn(nodes) == Problem::TooMuch);

    // A small file that asks for the same shape many times over.
    auto many = test::rocket();
    for (std::size_t i = 0; i < 1'000; ++i)
    {
        many.node({{"mesh", 0}});
    }
    EXPECT_TRUE(problemIn(many) == Problem::TooMuch);

    // A small picture that says it is a huge one is not even opened.
    auto picture = test::boat();
    auto wide = test::picture(4, 4, [](std::uint32_t, std::uint32_t) { return 0U; });
    wide[16] = std::byte{0x7F};
    picture.json["images"][0]["bufferView"] = picture.view(wide.data(), wide.size());
    EXPECT_TRUE(problemIn(picture) == Problem::TooMuch);

    auto longer = test::robot();
    const auto times = longer.floats({0.0F, limits::kModelMaxClipSeconds * 2.0F}, "SCALAR", 1);
    const auto turns = longer.floats({0, 0, 0, 1, 0, 0, 0, 1}, "VEC4", 4);
    longer.json["animations"][0]["samplers"][0] = {{"input", times}, {"output", turns}};
    EXPECT_TRUE(problemIn(longer) == Problem::TooMuch);
}

TEST(Model, AFileCutAnywhereIsRefused)
{
    const auto whole = test::boat().file();
    for (std::size_t length = 0; length < whole.size(); length += length < 4'000 ? 7 : 997)
    {
        EXPECT_FALSE(model::load(std::span(whole).first(length), test::openPicture).has_value());
    }
}

TEST(Model, ReadsTheOtherWaysOfWritingASurface)
{
    // A strip and a fan of the same square, with small whole numbers for places and a stride.
    for (const int mode : {5, 6})
    {
        GlbWriter glb;
        const auto material = glb.material({0.8F, 0.1F, 0.1F});
        const std::vector<std::int8_t> strip = {-100, 0, 0, 0, 100, 0, 0, 0, -100, 127, 0, 0, 100, 127, 0, 0};
        const std::vector<std::int8_t> fan = {-100, 0, 0, 0, 100, 0, 0, 0, 100, 127, 0, 0, -100, 127, 0, 0};
        const auto& places = mode == 5 ? strip : fan;
        const auto view = glb.view(places.data(), places.size());
        glb.json["bufferViews"][view]["byteStride"] = 4;
        glb.json["accessors"].push_back({{"bufferView", view},
                                         {"componentType", 5120},
                                         {"count", 4},
                                         {"type", "VEC3"},
                                         {"normalized", true}});
        glb.json["meshes"].push_back(
            {{"primitives", {{{"attributes", {{"POSITION", 0}}}, {"mode", mode}, {"material", material}}}}});
        glb.json["extensionsRequired"] = {"KHR_mesh_quantization"};
        glb.node({{"mesh", 0}});
        const auto model = open(glb);
        ASSERT_TRUE(model.has_value());
        EXPECT_EQ(model->about().triangles, 2U);
        const Picture picture = drawn(*model);
        for (const float x : {-15.0F, 0.0F, 15.0F})
        {
            EXPECT_GT(pixelAt(picture, x, 20.0F) >> 24U, 250U);
            EXPECT_LT(greenOf(pixelAt(picture, x, 20.0F)), 150);
        }
    }
}

TEST(Model, NothingIsLeftOfTheFrameBefore)
{
    const auto robot = open(test::robot());
    const auto boat = open(test::boat());
    ASSERT_TRUE(robot.has_value() && boat.has_value());
    model::Painter painter;
    Picture first;
    painter.draw(*boat, {}, {}, 1.6F, first);
    Picture other;
    painter.draw(*robot, {}, {}, 2.5F, other);
    painter.draw(*robot, {}, {}, 1.0F, other);
    Picture again;
    painter.draw(*boat, {}, {}, 1.6F, again);
    EXPECT_TRUE(first.bgra == again.bgra);
    painter.draw(*boat, {}, {}, 0.0F, again);
    EXPECT_TRUE(again.bgra.empty());
    painter.draw(*boat, {}, {}, 1'000.0F, again);
    EXPECT_TRUE(again.bgra.empty());
}

} // namespace

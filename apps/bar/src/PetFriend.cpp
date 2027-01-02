// The animals of the mouse (rmw/bar/Buddy.hpp) as pets of the bar: the same drawing, with a life of a pet: it
// walks along the edge, sits, naps, and jumps when it is petted.
#include "PetFriend.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <span>
#include <utility>
#include <vector>

namespace rmw::barapp
{
namespace
{

namespace buddy = bar::buddy;
constexpr float kPi = std::numbers::pi_v<float>;
constexpr float kUnits = 0.58F; // of a logical pixel, for the smallest: as tall as the cats
constexpr float kJumps = 0.62F; // seconds
constexpr std::array<float, 4> kGrown = {0.76F, 0.88F, 1.0F, 1.1F}; // a cub, a young one, a grown one, one of legend

std::size_t stageOf(const PetLook& look)
{
    return static_cast<std::size_t>(std::clamp(look.stage, 0, static_cast<int>(kGrown.size()) - 1));
}

// A leg at `at` of its stride (0..1): most of it on the ground, going back; then up and forward again.
buddy::Leg legAt(float at)
{
    constexpr float kDown = 0.6F;
    at -= std::floor(at);
    if (at < kDown)
    {
        return {1.0F - (2.0F * at / kDown), 0.0F};
    }
    const float up = (at - kDown) / (1.0F - kDown);
    return {-1.0F + (2.0F * up), std::sin(up * kPi)};
}

// Its eyes shut for a moment every few seconds.
float blinkAt(float since)
{
    const float in = std::fmod(since + 1.3F, 4.1F);
    return in < 0.14F ? 0.05F : 1.0F;
}

buddy::Mark::Shape sparkOf(buddy::Kind kind)
{
    switch (kind)
    {
    case buddy::Kind::Brasa:
        return buddy::Mark::Shape::Ember;
    case buddy::Kind::Broto:
        return buddy::Mark::Shape::Leaf;
    case buddy::Kind::Faisca:
        return buddy::Mark::Shape::Bolt;
    case buddy::Kind::Mare:
        return buddy::Mark::Shape::Drop;
    default:
        return buddy::Mark::Shape::Heart;
    }
}

buddy::Pose poseOf(buddy::Kind kind, const PetLook& look, std::vector<buddy::Mark>& marks)
{
    buddy::Pose pose;
    const auto since = static_cast<float>(look.since);
    const float side = look.left ? -1.0F : 1.0F;
    pose.glow = std::fmod(since, 600.0F);
    pose.pupils = 0.8F;
    pose.yaw = side * 0.34F;
    pose.breath = std::sin(since * 3.0F);
    pose.eyes = blinkAt(since);
    pose.tailSway = std::sin(since * 2.2F) * 0.35F;
    switch (look.doing)
    {
    case PetDoing::Walk:
    {
        constexpr std::array<float, 4> kTurns = {0.0F, 0.5F, 0.75F, 0.25F}; // one foot at a time
        const float stride = since * (kind == buddy::Kind::Hamster ? 2.6F : 1.9F);
        pose.yaw = side * 1.18F;
        pose.sit = 0.0F;
        for (std::size_t i = 0; i < pose.legs.size(); ++i)
        {
            const buddy::Leg leg = legAt(stride + kTurns[i]);
            pose.legs[i] = {leg.swing * 0.74F, leg.lift * 0.8F};
        }
        pose.lift = (0.5F + (0.5F * std::cos(stride * 4.0F * kPi))) * 1.1F;
        pose.headPitch = 0.05F * std::sin(stride * 4.0F * kPi);
        pose.tailLift = 0.7F;
        pose.tailSway = std::sin(stride * 2.0F * kPi) * 0.5F;
        break;
    }
    case PetDoing::Sit:
        pose.lookX = static_cast<float>(look.lookX);
        pose.lookY = static_cast<float>(look.lookY);
        pose.headYaw = pose.lookX * 0.3F;
        pose.headPitch = -pose.lookY * 0.12F;
        break;
    case PetDoing::Sleep:
        pose.sit = 0.0F;
        pose.lie = 1.0F;
        pose.eyes = 0.0F;
        pose.headPitch = -0.1F;
        pose.tailSway = 0.0F;
        pose.breath = std::sin(since * 1.7F);
        for (int i = 0; i < 2; ++i)
        {
            const float at = std::fmod((since * 0.34F) + (static_cast<float>(i) * 0.5F), 1.0F);
            marks.push_back({buddy::Mark::Shape::Sleep, side * (20.0F + (at * 12.0F)), 40.0F + (at * 30.0F),
                             4.0F + (at * 4.0F), 0.2F, std::sin(at * kPi)});
        }
        break;
    case PetDoing::Fall:
        pose.sit = 0.0F;
        pose.leaps = 0.7F;
        pose.earsUp = 0.8F;
        pose.mouth = 0.5F;
        pose.eyes = 1.0F;
        break;
    case PetDoing::Held:
        pose.sit = 0.5F;
        pose.roll = std::sin(since * 5.0F) * 0.07F;
        for (std::size_t i = 0; i < pose.legs.size(); ++i)
        {
            pose.legs[i] = {std::sin((since * 7.0F) + (static_cast<float>(i) * 1.7F)) * 0.5F, 0.2F};
        }
        break;
    case PetDoing::Loved:
    {
        // Two jumps, and what it is made of around it.
        const float in = std::fmod(since, kJumps) / kJumps;
        const bool jumps = since < kJumps * 2.0F;
        const float up = jumps ? std::sin(in * kPi) : 0.0F;
        pose.lift = up * 20.0F;
        pose.squash = jumps ? 1.0F + (0.12F * up) - (in < 0.1F || in > 0.92F ? 0.1F : 0.0F) : 1.0F;
        pose.sit = 1.0F - up;
        pose.leaps = up * 0.4F;
        pose.smile = 1.0F;
        pose.blush = 0.8F;
        pose.earsUp = up;
        pose.tailSway = std::sin(since * 14.0F) * 0.8F;
        const buddy::Mark::Shape shape = sparkOf(kind);
        for (int i = 0; i < 5; ++i)
        {
            const float at = std::clamp((since - (static_cast<float>(i) * 0.14F)) / 1.5F, 0.0F, 1.0F);
            if (at > 0.0F && at < 1.0F)
            {
                const float way = (static_cast<float>(i) - 2.0F) / 2.0F;
                marks.push_back({i % 2 == 0 ? shape : buddy::Mark::Shape::Heart, way * (22.0F + (at * 16.0F)),
                                 44.0F + (at * 34.0F), 6.0F, way * 0.4F, std::sin(at * kPi)});
            }
        }
        break;
    }
    }
    return pose;
}

// From `left`, `top` of it, `width` by `height`.
providers::IconPixels cutOut(const buddy::Picture& drawn, int left, int top, int width, int height)
{
    providers::IconPixels out;
    out.width = width;
    out.height = height;
    out.rgba.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4, 0);
    for (int y = std::max(0, -top); y < height && y + top < drawn.height; ++y)
    {
        for (int x = std::max(0, -left); x < width && x + left < drawn.width; ++x)
        {
            const std::uint32_t pixel =
                drawn.bgra[(static_cast<std::size_t>(y + top) * static_cast<std::size_t>(drawn.width)) +
                           static_cast<std::size_t>(x + left)];
            const std::uint32_t alpha = pixel >> 24U;
            if (alpha == 0)
            {
                continue;
            }
            std::uint8_t* const to = &out.rgba[((static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) +
                                                static_cast<std::size_t>(x)) *
                                               4];
            const auto plain = [&](unsigned shift) {
                return static_cast<std::uint8_t>(
                    std::min<std::uint32_t>(255U, ((((pixel >> shift) & 0xFFU) * 255U) + (alpha / 2U)) / alpha));
            };
            to[0] = plain(16);
            to[1] = plain(8);
            to[2] = plain(0);
            to[3] = static_cast<std::uint8_t>(alpha);
        }
    }
    return out;
}

buddy::Look lookOf(buddy::Kind kind, std::string_view coat, bool collar = false)
{
    buddy::Look look;
    look.kind = kind;
    look.coat = coat;
    look.wearsScarf = collar;
    return look;
}

} // namespace

std::optional<buddy::Kind> friendOf(std::string_view pet) noexcept
{
    // ("cat" is the cat of the bar, which was here before them.)
    return pet == "cat" ? std::nullopt : buddy::kindOf(pet);
}

// How far under the line of its feet the lowest of it goes, units: paws are round and come towards us, and one that
// lies down is nearer still. Measured once of each, standing where it is, so that it does not tremble as it moves.
float underFeet(buddy::Kind kind, PetDoing doing)
{
    enum Way : std::size_t
    {
        Sits,
        Walks,
        Lies,
        Ways
    };
    static std::array<std::array<float, Ways>, buddy::kKinds> known{};
    const Way way = doing == PetDoing::Sleep ? Lies : doing == PetDoing::Walk || doing == PetDoing::Fall ? Walks : Sits;
    float& under = known[static_cast<std::size_t>(kind)][way];
    if (under > 0.0F)
    {
        return under;
    }
    constexpr float kFine = 2.0F;
    buddy::Picture drawn;
    under = 1.0F;
    for (const double since : {0.0, 0.13, 0.26, 0.39})
    {
        std::vector<buddy::Mark> none;
        PetLook look;
        look.doing = way == Lies ? PetDoing::Sleep : way == Walks ? PetDoing::Walk : PetDoing::Sit;
        look.since = since;
        buddy::Pose pose = poseOf(kind, look, none);
        pose.lift = 0.0F;
        buddy::draw(lookOf(kind, ""), pose, {}, kFine, drawn);
        for (int y = drawn.height - 1; y > static_cast<int>((buddy::kFeetY + under) * kFine); --y)
        {
            const auto row = std::span(drawn.bgra).subspan(
                static_cast<std::size_t>(y) * static_cast<std::size_t>(drawn.width), static_cast<std::size_t>(drawn.width));
            if (std::ranges::any_of(row, [](std::uint32_t pixel) { return (pixel >> 24U) > 200U; })) // (not its shadow)
            {
                under = (static_cast<float>(y + 1) / kFine) - buddy::kFeetY;
                break;
            }
        }
    }
    return under;
}

providers::IconPixels drawFriend(buddy::Kind kind, std::string_view coat, const PetLook& look, double scale)
{
    const std::size_t stage = stageOf(look);
    const float units = kUnits * static_cast<float>(scale) * kGrown[stage];
    std::vector<buddy::Mark> marks;
    const buddy::Pose pose = poseOf(kind, look, marks);
    if (stage == 3 && look.doing != PetDoing::Loved)
    {
        // What it is made of goes slowly around it.
        for (int i = 0; i < 3; ++i)
        {
            const float at = (static_cast<float>(look.since) * 0.7F) + (static_cast<float>(i) * 2.0F * kPi / 3.0F);
            const bool spark = i == 0 || sparkOf(kind) == buddy::Mark::Shape::Heart;
            marks.push_back({spark ? buddy::Mark::Shape::Star : sparkOf(kind), std::cos(at) * 38.0F,
                             36.0F + (std::sin(at * 1.3F) * 20.0F), 4.6F, at, 0.45F + (0.45F * std::sin(at * 2.0F))});
        }
    }
    buddy::Picture drawn;
    buddy::draw(lookOf(kind, coat, stage > 0), pose, marks, units, drawn);
    return cutOut(drawn, 0, 0, drawn.width,
                  static_cast<int>(std::lround((buddy::kFeetY + underFeet(kind, look.doing)) * units)));
}

double friendRests(const PetLook& look) noexcept
{
    // Asleep it only breathes; awake it blinks, and its tail goes slowly.
    return look.doing == PetDoing::Sleep ? 0.20 : look.doing == PetDoing::Sit ? 0.10 : 0.04;
}

providers::IconPixels friendPortrait(buddy::Kind kind, std::string_view coat, int side)
{
    using buddy::Kind;
    const float square = kind == Kind::Rabbit ? 80.0F : kind == Kind::Hamster ? 62.0F : kind == Kind::Mare ? 78.0F : 72.0F;
    buddy::Pose pose;
    pose.yaw = 0.32F;
    pose.headRoll = 0.06F;
    pose.pupils = 0.85F;
    const float units = static_cast<float>(side) / square;
    buddy::Picture drawn;
    buddy::draw(lookOf(kind, coat), pose, {}, units, drawn);
    return cutOut(drawn, static_cast<int>(std::lround((buddy::kFeetX - (square * 0.5F)) * units)),
                  static_cast<int>(std::lround((buddy::kFeetY - square + 5.0F) * units)), side, side);
}

std::string friendName(buddy::Kind kind, bool pt)
{
    switch (kind)
    {
    case buddy::Kind::Dog:
        return pt ? "Cachorrinho" : "Puppy";
    case buddy::Kind::Rabbit:
        return pt ? "Coelhinho" : "Bunny";
    case buddy::Kind::Hamster:
        return "Hamster";
    case buddy::Kind::Brasa:
        return "Brasa";
    case buddy::Kind::Mare:
        return "Mar\xC3\xA9";
    case buddy::Kind::Broto:
        return "Broto";
    case buddy::Kind::Faisca:
        return "Fa\xC3\xADsca";
    case buddy::Kind::Cat:
        break;
    }
    return pt ? "Gatinho" : "Kitten";
}

} // namespace rmw::barapp

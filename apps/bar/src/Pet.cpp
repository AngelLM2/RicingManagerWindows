#include "Pet.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <span>

namespace rmw::barapp
{
namespace
{

// ---- the cat -------------------------------------------------------------------------------------------------
//
// Letters are colors of its coat: K outline, O fur, S stripes, W the light parts, P pink, E eyes, G their light.

constexpr int kCatWidth = 25;
constexpr int kCatHeight = 17;
constexpr int kAbove = 10; // rows over it, for hearts and dreams
using Frame = std::array<std::string_view, kCatHeight>;

constexpr Frame kWalk1 = {".........................",
                          ".........................",
                          ".KK...........K.....K....",
                          "KOOK.........KOK...KOK...",
                          "KOSK.........KPOKKKOPK...",
                          "KOOK........KOOOSOSOOOK..",
                          ".KOOK.......KOOOOOOOOOK..",
                          ".KSOK.......KOGEOOOGEOK..",
                          "..KOOKKKKKKKKOEEOOOEEOK..",
                          "..KOOOSOOSOOOKOOOPOOOOK..",
                          "...KOOSOOSOOOOKOWWWOOK...",
                          "...KOOSOOSOOOOOKKKKKK....",
                          "...KOOOOOOOOOOOOK........",
                          "...KWWWWWWWWWWOOK........",
                          "...KOKKOKKKKOKKOK........",
                          "...KOK.KOK.KOK.KOK.......",
                          "...KWK..KWK.KWK.KWK......"};
constexpr Frame kWalk2 = {".........................",
                          "..KK..........K.....K....",
                          ".KOOK........KOK...KOK...",
                          ".KSOK........KPOKKKOPK...",
                          ".KOOK.......KOOOSOSOOOK..",
                          "..KOOK......KOOOOOOOOOK..",
                          "..KSOK......KOGEOOOGEOK..",
                          "...KOOKKKKKKKOEEOOOEEOK..",
                          "...KOOSOOSOOOKOOOPOOOOK..",
                          "...KOOSOOSOOOOKOWWWOOK...",
                          "...KOOSOOSOOOOOKKKKKK....",
                          "...KOOOOOOOOOOOOK........",
                          "...KOOOOOOOOOOOOK........",
                          "...KWWWWWWWWWWOOK........",
                          "....KOKOKKKKOKOK.........",
                          "....KOKOK..KOKOK.........",
                          "....KWKWK..KWKWK........."};
constexpr Frame kWalk3 = {".........................",
                          ".........................",
                          "..KK..........K.....K....",
                          ".KOOK........KOK...KOK...",
                          ".KSOK........KPOKKKOPK...",
                          ".KOOK.......KOOOSOSOOOK..",
                          "..KOOK......KOOOOOOOOOK..",
                          "..KSOK......KOGEOOOGEOK..",
                          "...KOOKKKKKKKOEEOOOEEOK..",
                          "...KOOSOOSOOOKOOOPOOOOK..",
                          "...KOOSOOSOOOOKOWWWOOK...",
                          "...KOOSOOSOOOOOKKKKKK....",
                          "...KOOOOOOOOOOOOK........",
                          "...KWWWWWWWWWWOOK........",
                          "...KOOKOKKKKOOKOK........",
                          "..KOK..KOK.KOK..KOK......",
                          "..KWK...KWKKWK...KWK....."};
constexpr Frame kSit1 = {".........................",
                         ".....K.....K.............",
                         "....KOK...KOK............",
                         "....KPOKKKOPK............",
                         "...KOOOSOSOOOK...........",
                         "...KOOOOOOOOOK...........",
                         "...KOGEOOOGEOK...........",
                         "...KOEEOOOEEOK...........",
                         "...KOOOOPOOOOK...........",
                         "....KOOWWWOOK............",
                         ".....KKKKKKK.............",
                         "....KOOWWWOOK....KK......",
                         "...KOOOWWWOOOK..KOOK.....",
                         "...KOSOWWWOSOK..KSOK.....",
                         "...KOSOWWWOSOK.KOOK......",
                         "...KOOKOWOKOOKKOOK.......",
                         "...KWWKWWWKWWKKKK........"};
constexpr Frame kSit2 = {".........................",
                         ".....K.....K.............",
                         "....KOK...KOK............",
                         "....KPOKKKOPK............",
                         "...KOOOSOSOOOK...........",
                         "...KOOOOOOOOOK...........",
                         "...KOGEOOOGEOK...........",
                         "...KOEEOOOEEOK...........",
                         "...KOOOOPOOOOK...........",
                         "....KOOWWWOOK............",
                         ".....KKKKKKK.............",
                         "....KOOWWWOOK............",
                         "...KOOOWWWOOOK...........",
                         "...KOSOWWWOSOK..KKK......",
                         "...KOSOWWWOSOK.KOSOK.....",
                         "...KOOKOWOKOOKKOOKK......",
                         "...KWWKWWWKWWKKKK........"};
constexpr Frame kSleep1 = {".........................",
                           ".........................",
                           ".........................",
                           ".........................",
                           ".........................",
                           ".........................",
                           ".........................",
                           ".........................",
                           ".........K.....K.........",
                           "........KOKKKKKOK........",
                           ".....KKKKOOSOSOOKKKK.....",
                           "...KKOOOKOKKOKKOKOOOKK...",
                           "..KOOSOOKOOOPOOOKOSOOOK..",
                           "..KOOSOOOKOWWWOKOOSOOOK..",
                           ".KOOOSOOOOKKKKKOOOSOOOOK.",
                           ".KOOOOOWWWWWWWWWOOOOKOOK.",
                           "..KKKKKKKKKKKKKKKKKKKKK.."};
constexpr Frame kSleep2 = {".........................",
                           ".........................",
                           ".........................",
                           ".........................",
                           ".........................",
                           ".........................",
                           ".........................",
                           ".........................",
                           ".........................",
                           ".........K.....K.........",
                           ".....KKKKOKKKKKOKKKK.....",
                           "...KKOOOKOOSOSOOKOOOKK...",
                           "..KOOSOOKOKKOKKOKOSOOOK..",
                           "..KOOSOOKOOOPOOOKOSOOOK..",
                           ".KOOOSOOOKOWWWOKOOSOOOOK.",
                           ".KOOOOOWWWKKKKKWOOOOKOOK.",
                           "..KKKKKKKKKKKKKKKKKKKKK.."};
constexpr Frame kFall = {".........................",
                         ".KK...........K.....K....",
                         "KOOK.........KOK...KOK...",
                         "KOSK.........KPOKKKOPK...",
                         ".KOOK.......KOOOSOSOOOK..",
                         ".KSOK.......KOOOOOOOOOK..",
                         "..KOOK......KOGEOOOGEOK..",
                         "..KOOKKKKKKKKOEEOOOEEOK..",
                         "..KOOOSOOSOOOKOOOPOOOOK..",
                         "...KOOSOOSOOOOKOWPWOOK...",
                         "...KOOSOOSOOOOOKKKKKKK...",
                         "..KOOOOOOOOOOOOOKKOOWK...",
                         ".KOOKWWWWWWWWWOOOOKKK....",
                         "KWOK.KKKKKKKKKKOOWK......",
                         ".KK............KKK.......",
                         ".........................",
                         "........................."};
constexpr Frame kHeld = {".........K.....K.........",
                         "........KOK...KOK........",
                         "........KPOKKKOPK........",
                         ".......KOOOSOSOOOK.......",
                         ".......KOOOOOOOOOK.......",
                         ".......KOGEOOOGEOK.......",
                         ".......KOEEOOOEEOK.......",
                         ".......KOOOOPOOOOK.......",
                         "........KOOWPWOOK........",
                         ".........KKKKKKK.........",
                         "........KOKWWWKOK........",
                         "........KOKWWWKOK........",
                         "........KWKWWWKWK........",
                         ".........KKWWWKK..KK.....",
                         ".........KOKWKOKKKOSK....",
                         ".........KOK.KOK.KKK.....",
                         ".........KWK.KWK........."};

constexpr bool whole(const Frame& frame)
{
    return std::ranges::all_of(frame, [](std::string_view row) { return row.size() == kCatWidth; });
}
static_assert(whole(kWalk1) && whole(kWalk2) && whole(kWalk3) && whole(kSit1) && whole(kSit2) && whole(kSleep1) &&
              whole(kSleep2) && whole(kFall) && whole(kHeld));

struct Coat
{
    std::string_view name, pt, en;
    domain::Color outline, fur, stripe, light, pink, eye, shine;
};

constexpr std::array<Coat, 6> kCoats = {{
    {"orange", "Laranja", "Orange", {74, 38, 22}, {244, 160, 72}, {214, 116, 40}, {255, 236, 206}, {255, 150, 150}, {38, 24, 20}, {255, 255, 255}},
    {"black", "Preto", "Black", {16, 16, 24}, {54, 54, 70}, {42, 42, 56}, {88, 88, 108}, {232, 140, 160}, {250, 214, 84}, {20, 20, 20}},
    {"white", "Branco", "White", {92, 84, 100}, {250, 248, 252}, {230, 226, 236}, {255, 255, 255}, {255, 168, 184}, {66, 120, 190}, {255, 255, 255}},
    {"gray", "Cinza", "Gray", {46, 50, 62}, {150, 158, 176}, {112, 120, 140}, {222, 228, 238}, {255, 160, 170}, {34, 38, 48}, {255, 255, 255}},
    {"siamese", "Siam\u00EAs", "Siamese", {62, 44, 38}, {240, 224, 200}, {224, 204, 176}, {250, 240, 224}, {240, 160, 160}, {58, 140, 214}, {255, 255, 255}},
    {"calico", "Tricolor", "Calico", {70, 48, 40}, {252, 246, 238}, {236, 150, 70}, {255, 255, 255}, {255, 160, 170}, {44, 30, 26}, {255, 255, 255}},
}};

const Coat& coatOf(std::string_view name) noexcept
{
    const auto known = std::ranges::find(kCoats, name, &Coat::name);
    return known != kCoats.end() ? *known : kCoats.front();
}

const domain::Color* colorIn(const Coat& coat, char letter) noexcept
{
    switch (letter)
    {
    case 'K':
        return &coat.outline;
    case 'O':
        return &coat.fur;
    case 'S':
        return &coat.stripe;
    case 'W':
        return &coat.light;
    case 'P':
        return &coat.pink;
    case 'E':
        return &coat.eye;
    case 'G':
        return &coat.shine;
    default:
        return nullptr;
    }
}

// ---- painting ------------------------------------------------------------------------------------------------

class Canvas
{
public:
    Canvas(int width, int height)
    {
        pixels.width = width;
        pixels.height = height;
        pixels.rgba.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4, 0);
    }

    // Over what is there; `cover` 0..1.
    void put(int x, int y, const domain::Color& color, double cover)
    {
        if (x < 0 || y < 0 || x >= pixels.width || y >= pixels.height || cover <= 0.0)
        {
            return;
        }
        std::uint8_t* const to =
            &pixels.rgba[((static_cast<std::size_t>(y) * static_cast<std::size_t>(pixels.width)) + static_cast<std::size_t>(x)) * 4];
        const double above = std::min(cover, 1.0) * color.a / 255.0;
        const double below = to[3] / 255.0;
        const double alpha = above + (below * (1.0 - above));
        const auto mix = [&](std::uint8_t over, std::uint8_t under) {
            return static_cast<std::uint8_t>(std::lround(((over * above) + (under * below * (1.0 - above))) / alpha));
        };
        to[0] = mix(color.r, to[0]);
        to[1] = mix(color.g, to[1]);
        to[2] = mix(color.b, to[2]);
        to[3] = static_cast<std::uint8_t>(std::lround(alpha * 255.0));
    }

    void block(int x, int y, int side, const domain::Color& color, double cover = 1.0)
    {
        for (int row = 0; row < side; ++row)
        {
            for (int column = 0; column < side; ++column)
            {
                put(x + column, y + row, color, cover);
            }
        }
    }

    // An ellipse, smooth at its edge. Pixels.
    void oval(double x, double y, double radiusX, double radiusY, const domain::Color& color, double cover = 1.0)
    {
        if (radiusX <= 0.0 || radiusY <= 0.0)
        {
            return;
        }
        constexpr int kSamples = 4;
        for (int row = static_cast<int>(std::floor(y - radiusY)); row <= static_cast<int>(std::ceil(y + radiusY)); ++row)
        {
            for (int column = static_cast<int>(std::floor(x - radiusX)); column <= static_cast<int>(std::ceil(x + radiusX)); ++column)
            {
                int inside = 0;
                for (int sample = 0; sample < kSamples * kSamples; ++sample)
                {
                    const double dx = (column + (((sample % kSamples) + 0.5) / kSamples) - x) / radiusX;
                    const double dy = (row + (((sample / kSamples) + 0.5) / kSamples) - y) / radiusY;
                    inside += (dx * dx) + (dy * dy) <= 1.0 ? 1 : 0;
                }
                put(column, row, color, cover * inside / (kSamples * kSamples));
            }
        }
    }

    providers::IconPixels pixels;
};

// Hearts and the letters of a dream, in the cat's own pixels.
constexpr std::array<std::string_view, 5> kHeart = {".X.X.", "XXXXX", "XXXXX", ".XXX.", "..X.."};
constexpr std::array<std::string_view, 4> kDream = {"XXX", ".X.", "X..", "XXX"};

template <std::size_t N>
void stamp(Canvas& canvas, const std::array<std::string_view, N>& shape, double x, double y, int side, const domain::Color& color,
           double cover)
{
    for (std::size_t row = 0; row < N; ++row)
    {
        for (std::size_t column = 0; column < shape[row].size(); ++column)
        {
            if (shape[row][column] == 'X')
            {
                canvas.block(static_cast<int>(std::lround(x)) + (static_cast<int>(column) * side),
                             static_cast<int>(std::lround(y)) + (static_cast<int>(row) * side), side, color, cover);
            }
        }
    }
}

// What rises over its head: hearts, or z's. `head`: the middle of the head, and its top, pixels.
void aura(Canvas& canvas, const PetLook& look, double headX, double headY, int side)
{
    const bool loved = look.doing == PetDoing::Loved;
    if (!loved && look.doing != PetDoing::Sleep)
    {
        return;
    }
    const double lasts = loved ? 1.3 : 3.2;
    const double away = headY; // up to the picture's edge
    for (int i = 0; i < 2; ++i)
    {
        const double at = (look.since / lasts) - (i * 0.5);
        if (at < 0.0 || (loved && look.since > 2.0 && at >= 1.0))
        {
            continue;
        }
        const double part = at - std::floor(at);
        const double cover = std::min({1.0, part * 5.0, (1.0 - part) * 2.5});
        const double sway = std::sin((part + i) * 2.0 * std::numbers::pi) * side * 1.2;
        const double y = headY - (part * away) - (2.0 * side);
        if (loved)
        {
            stamp(canvas, kHeart, headX + sway + ((i == 0 ? -4.0 : 1.0) * side), y - side, side, {255, 92, 128, 255}, cover);
        }
        else
        {
            stamp(canvas, kDream, headX + sway + ((2.0 + i) * side), y, side, {255, 255, 255, 230}, cover * 0.9);
        }
    }
}

providers::IconPixels drawCat(const Coat& coat, const PetLook& look, int side)
{
    const Frame* frame = &kSit1;
    bool blinks = false;
    int headX = 8; // the middle of its head, in the frame's own pixels
    int headY = 1;
    const auto beat = [&](double seconds) { return static_cast<int>(look.since / seconds); };
    switch (look.doing)
    {
    case PetDoing::Walk: {
        constexpr std::array<const Frame*, 4> kSteps = {&kWalk1, &kWalk2, &kWalk3, &kWalk2};
        frame = kSteps[static_cast<std::size_t>(beat(0.12) % 4)];
        headX = 17;
        break;
    }
    case PetDoing::Sit:
        frame = beat(0.7) % 5 == 3 ? &kSit2 : &kSit1; // the tail
        blinks = std::fmod(look.since, 3.7) > 3.5;
        break;
    case PetDoing::Sleep:
        frame = beat(1.1) % 2 == 0 ? &kSleep1 : &kSleep2;
        headX = 12;
        headY = 8;
        break;
    case PetDoing::Fall:
        frame = &kFall;
        break;
    case PetDoing::Held:
        frame = &kHeld;
        break;
    case PetDoing::Loved:
        frame = beat(0.22) % 2 == 0 ? &kSit1 : &kSit2;
        blinks = true;
        break;
    }
    Canvas canvas(kCatWidth * side, (kCatHeight + kAbove) * side);
    for (int row = 0; row < kCatHeight; ++row)
    {
        for (int column = 0; column < kCatWidth; ++column)
        {
            char letter = (*frame)[static_cast<std::size_t>(row)][static_cast<std::size_t>(look.left ? kCatWidth - 1 - column : column)];
            if (blinks && (letter == 'E' || letter == 'G'))
            {
                // Closed: a line where the eye's lower half was.
                const bool lower = row > 0 && std::ranges::any_of(std::array{-1, 0, 1}, [&](int by) {
                    const int at = std::clamp((look.left ? kCatWidth - 1 - column : column) + by, 0, kCatWidth - 1);
                    const char over = (*frame)[static_cast<std::size_t>(row - 1)][static_cast<std::size_t>(at)];
                    return over == 'E' || over == 'G';
                });
                letter = lower ? 'K' : 'O';
            }
            if (const domain::Color* color = colorIn(coat, letter))
            {
                canvas.block(column * side, (row + kAbove) * side, side, *color);
            }
        }
    }
    const int headAt = look.left ? kCatWidth - 1 - headX : headX;
    aura(canvas, look, (headAt + 0.5) * side, static_cast<double>((headY + kAbove) * side), side);
    return std::move(canvas.pixels);
}

// ---- the eyes ------------------------------------------------------------------------------------------------
//
// Two big eyes on a round little body, as in Ricing Manager's own mark: they follow the mouse.

constexpr double kEyesWidth = 46.0; // logical pixels
constexpr double kEyesHeight = 34.0;
constexpr double kEyesAbove = 20.0;

providers::IconPixels drawEyes(const domain::Color& body, const PetLook& look, double scale)
{
    const auto px = [scale](double length) { return length * scale; };
    Canvas canvas(static_cast<int>(std::lround(px(kEyesWidth))), static_cast<int>(std::lround(px(kEyesHeight + kEyesAbove))));
    const auto shade = [&](double part) {
        const auto channel = [part](std::uint8_t c) { return static_cast<std::uint8_t>(std::lround(std::clamp(c * part, 0.0, 255.0))); };
        return domain::Color{channel(body.r), channel(body.g), channel(body.b), 255};
    };
    const double turn = look.since * 2.0 * std::numbers::pi;
    double lift = 0.0;   // the body, off the ground
    double squash = 1.0; // lower and wider
    double feet = 0.0;   // which one is in front, -1..1
    double open = 1.0;   // of the eyes
    switch (look.doing)
    {
    case PetDoing::Walk:
        lift = std::abs(std::sin(turn * 1.6)) * 2.0;
        feet = std::sin(turn * 1.6);
        break;
    case PetDoing::Sit:
        squash = 1.0 + (std::sin(turn * 0.35) * 0.012);
        open = std::fmod(look.since, 3.3) > 3.12 ? 0.12 : 1.0;
        break;
    case PetDoing::Sleep:
        squash = 0.86 + (std::sin(turn * 0.24) * 0.02);
        open = 0.0;
        break;
    case PetDoing::Fall:
        squash = 1.1;
        break;
    case PetDoing::Held:
        squash = 1.08;
        feet = std::sin(turn * 2.0) * 0.6;
        break;
    case PetDoing::Loved:
        lift = std::abs(std::sin(turn * 1.8)) * 3.0;
        open = 0.0;
        break;
    }
    const double ground = px(kEyesAbove + kEyesHeight);
    const double middle = px(kEyesWidth / 2.0);
    const double radiusY = px(14.0) * squash;
    const double radiusX = px(18.5) * (2.0 - squash);
    const double y = ground - px(2.5) - radiusY - px(lift);
    const double way = look.left ? -1.0 : 1.0;
    // Feet, then the body over them, lighter at the top.
    for (const double foot : {-1.0, 1.0})
    {
        canvas.oval(middle + px(foot * 7.5) + px(feet * foot * 2.5 * way), ground - px(2.6) - px(std::max(0.0, feet * foot) * 2.2), px(4.6),
                    px(2.6), shade(0.62));
    }
    canvas.oval(middle, y, radiusX, radiusY, shade(0.78));
    canvas.oval(middle, y - px(0.8), radiusX - px(1.2), radiusY - px(1.2), shade(1.0));
    canvas.oval(middle - (radiusX * 0.12), y - (radiusY * 0.55), radiusX * 0.56, radiusY * 0.26, {255, 255, 255, 255}, 0.16);
    const double turned = look.doing == PetDoing::Walk ? way * 0.7 : look.lookX;
    for (const double side : {-1.0, 1.0})
    {
        const double eyeX = middle + px(side * 7.6) + px(turned * 1.2);
        const double eyeY = y - px(0.6);
        if (open <= 0.2)
        {
            // Shut: a little arc, happy or asleep.
            const double bend = look.doing == PetDoing::Loved ? -1.0 : 1.0;
            for (int step = -8; step <= 8; ++step)
            {
                const double at = step / 8.0;
                canvas.oval(eyeX + px(at * 4.4), eyeY + px(1.4) + px(bend * 1.8 * (1.0 - (at * at))), px(0.95), px(0.95), {24, 22, 34, 255});
            }
            continue;
        }
        canvas.oval(eyeX, eyeY, px(6.2), px(7.0) * open, {255, 255, 255, 255});
        canvas.oval(eyeX + px(turned * 2.5), eyeY + px(look.lookY * 2.8), px(3.1), px(3.4) * open, {24, 22, 34, 255});
        canvas.oval(eyeX + px(turned * 2.5) - px(1.0), eyeY + px(look.lookY * 2.8) - px(1.3), px(0.95), px(0.95), {255, 255, 255, 255});
    }
    aura(canvas, look, middle, y - radiusY, std::max(1, static_cast<int>(std::lround(1.6 * scale))));
    return std::move(canvas.pixels);
}

domain::Color bodyOf(const domain::PetConfig& pet)
{
    const auto* color = pet.color ? std::get_if<domain::Color>(&pet.color->value) : nullptr;
    return color != nullptr ? *color : domain::Color{124, 108, 240, 255};
}

// ---- what it does --------------------------------------------------------------------------------------------

constexpr double kWalks = 36.0; // logical pixels a second
constexpr double kFalls = 2400.0;
constexpr double kReach = 16.0; // from the ledge's ends to its middle

} // namespace

providers::IconPixels drawPet(const domain::PetConfig& pet, const PetLook& look, double scale)
{
    scale = std::clamp(scale, 0.5, 8.0);
    if (pet.kind == "eyes")
    {
        return drawEyes(bodyOf(pet), look, scale);
    }
    return drawCat(coatOf(pet.coat), look, std::max(1, static_cast<int>(std::lround(2.0 * scale))));
}

providers::IconPixels petPortrait(std::string_view kind, std::string_view coat, int side)
{
    side = std::clamp(side, 8, 1024);
    providers::IconPixels whole;
    int left = 0;
    int width = 0;
    if (kind == "eyes")
    {
        whole = drawEyes(bodyOf({}), {}, side / kEyesWidth);
        width = whole.width;
    }
    else
    {
        // The cat without its tail's side: its body is what stands in the middle.
        const int pixel = std::max(1, side / 18);
        whole = drawCat(coatOf(coat), {}, pixel);
        left = 2 * pixel;
        width = 19 * pixel;
    }
    providers::IconPixels out;
    out.width = side;
    out.height = side;
    out.rgba.assign(static_cast<std::size_t>(side) * static_cast<std::size_t>(side) * 4, 0);
    const int over = whole.height - side; // its feet on the lower edge
    const int beside = (side - width) / 2;
    for (int y = 0; y < side; ++y)
    {
        for (int x = 0; x < side; ++x)
        {
            const int fromX = x - beside + left;
            const int fromY = y + over;
            if (fromX < left || fromX >= left + width || fromX >= whole.width || fromY < 0 || fromY >= whole.height)
            {
                continue;
            }
            const std::size_t from =
                ((static_cast<std::size_t>(fromY) * static_cast<std::size_t>(whole.width)) + static_cast<std::size_t>(fromX)) * 4;
            const std::size_t to = ((static_cast<std::size_t>(y) * static_cast<std::size_t>(side)) + static_cast<std::size_t>(x)) * 4;
            std::copy_n(whole.rgba.begin() + static_cast<std::ptrdiff_t>(from), 4, out.rgba.begin() + static_cast<std::ptrdiff_t>(to));
        }
    }
    return out;
}

std::string petName(std::string_view coat, bool pt)
{
    const Coat& known = coatOf(coat);
    return std::string(pt ? known.pt : known.en);
}

PetMind::PetMind(std::uint32_t seed)
    : m_random(seed)
{
}

double PetMind::between(double least, double most)
{
    // Not std::uniform_real_distribution: its numbers differ from one library to the other, and the tests' would too.
    return least + ((most - least) * (m_random() / 4294967296.0));
}

void PetMind::become(PetDoing doing)
{
    m_look.doing = doing;
    m_look.since = 0.0;
    switch (doing)
    {
    case PetDoing::Sit:
        m_lasts = between(5.0, 16.0);
        break;
    case PetDoing::Sleep:
        m_lasts = between(45.0, 140.0);
        break;
    case PetDoing::Loved:
        m_lasts = 2.4;
        break;
    default:
        m_lasts = 0.0;
        break;
    }
}

void PetMind::next()
{
    if (m_look.doing == PetDoing::Sit && between(0.0, 1.0) < 0.24)
    {
        become(PetDoing::Sleep);
        return;
    }
    if (m_look.doing == PetDoing::Sit || m_look.doing == PetDoing::Sleep)
    {
        const double reach = std::min(kReach * m_scale, (m_ledge.right - m_ledge.left) / 2.0);
        const double target = between(m_ledge.left + reach, m_ledge.right - reach);
        // Not to the other end of a wide screen at once.
        const double most = 420.0 * m_scale;
        m_target = std::clamp(target, m_x - most, m_x + most);
        if (std::abs(m_target - m_x) > 24.0 * m_scale)
        {
            m_look.left = m_target < m_x;
            become(PetDoing::Walk);
            return;
        }
    }
    become(PetDoing::Sit);
}

void PetMind::setLedge(const Ledge& ledge, double scale)
{
    if (m_placed && ledge == m_ledge && scale == m_scale)
    {
        return;
    }
    m_ledge = ledge;
    m_scale = std::max(scale, 0.5);
    const double reach = std::min(kReach * m_scale, (ledge.right - ledge.left) / 2.0);
    if (!m_placed)
    {
        // It drops in.
        m_placed = true;
        m_x = between(ledge.left + reach, ledge.right - reach);
        m_y = ledge.floor - (170.0 * m_scale);
        m_look.left = between(0.0, 1.0) < 0.5;
        become(PetDoing::Fall);
        return;
    }
    if (m_look.doing == PetDoing::Held)
    {
        return;
    }
    m_target = std::clamp(m_target, ledge.left + reach, ledge.right - reach);
    if (m_x < ledge.left + reach || m_x > ledge.right - reach || m_y < ledge.floor)
    {
        // The ledge went from under it, or it is over its end now.
        m_x = std::clamp(m_x, ledge.left + reach, ledge.right - reach);
        m_y = std::min(m_y, ledge.floor);
        m_speedX = 0.0;
        m_speedY = 0.0;
        become(PetDoing::Fall);
    }
}

void PetMind::step(double seconds)
{
    seconds = std::clamp(seconds, 0.0, 0.25); // the PC slept: it did not fall for hours
    m_look.since += seconds;
    if (m_look.doing == PetDoing::Held)
    {
        return;
    }
    const double reach = std::min(kReach * m_scale, (m_ledge.right - m_ledge.left) / 2.0);
    if (m_look.doing == PetDoing::Fall)
    {
        m_speedY += kFalls * m_scale * seconds;
        m_y += m_speedY * seconds;
        m_x += m_speedX * seconds;
        const double least = m_ledge.left + reach;
        const double most = m_ledge.right - reach;
        if (m_x < least || m_x > most)
        {
            m_x = std::clamp(m_x, least, most);
            m_speedX *= -0.4;
        }
        if (m_y >= m_ledge.floor)
        {
            m_y = m_ledge.floor;
            if (m_speedY > 700.0 * m_scale)
            {
                m_speedY *= -0.22; // a little bounce
                m_speedX *= 0.5;
            }
            else
            {
                m_speedX = 0.0;
                m_speedY = 0.0;
                become(PetDoing::Sit);
            }
        }
        return;
    }
    if (m_y > m_ledge.floor)
    {
        m_y = std::max(m_ledge.floor, m_y - (900.0 * m_scale * seconds)); // the ledge rose: up it hops
    }
    if (m_look.doing == PetDoing::Walk)
    {
        const double way = kWalks * m_scale * seconds;
        if (std::abs(m_target - m_x) <= way)
        {
            m_x = m_target;
            become(PetDoing::Sit);
            return;
        }
        m_x += m_look.left ? -way : way;
        return;
    }
    if (m_look.since >= m_lasts)
    {
        next();
    }
}

void PetMind::grab()
{
    become(PetDoing::Held);
}

void PetMind::carry(double x, double y)
{
    if (m_look.doing == PetDoing::Held)
    {
        if (std::abs(x - m_x) > 1.0)
        {
            m_look.left = x < m_x;
        }
        m_x = x;
        m_y = y;
    }
}

void PetMind::letGo(double speedX, double speedY)
{
    if (m_look.doing != PetDoing::Held)
    {
        return;
    }
    const double most = 1600.0 * m_scale;
    m_speedX = std::clamp(speedX, -most, most);
    m_speedY = std::clamp(speedY, -most, most);
    become(PetDoing::Fall);
}

void PetMind::love()
{
    if (m_look.doing != PetDoing::Fall && m_look.doing != PetDoing::Held)
    {
        become(PetDoing::Loved);
    }
}

void PetMind::nap()
{
    if (m_look.doing != PetDoing::Fall && m_look.doing != PetDoing::Held)
    {
        become(PetDoing::Sleep);
    }
}

} // namespace rmw::barapp

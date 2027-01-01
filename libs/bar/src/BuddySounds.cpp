#include "rmw/bar/BuddySounds.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

namespace rmw::bar::buddy
{
namespace
{

constexpr double kTau = 6.283185307179586;
constexpr double kRate = kSoundRate;

using Wave = std::vector<float>;

Wave silence(double seconds)
{
    return Wave(static_cast<std::size_t>(seconds * kRate), 0.0F);
}

double smooth(double from, double to, double x) noexcept
{
    const double t = std::clamp((x - from) / (to - from), 0.0, 1.0);
    return t * t * (3.0 - (2.0 * t));
}

// Noise that is the same each time.
class Noise
{
public:
    explicit Noise(std::uint32_t seed)
        : m_seed(seed)
    {
    }
    double next() noexcept
    {
        m_seed = (m_seed * 1'664'525U) + 1'013'904'223U;
        return (static_cast<double>(m_seed >> 8U) / 8'388'608.0) - 1.0;
    }

private:
    std::uint32_t m_seed;
};

// Lets through what is near a pitch (two poles); `low`, all that is under it.
class Filter
{
public:
    double band(double in, double pitch, double width) noexcept
    {
        run(in, pitch, width);
        return m_band * width;
    }
    double low(double in, double pitch, double width = 1.2) noexcept
    {
        run(in, pitch, width);
        return m_low;
    }

private:
    void run(double in, double pitch, double width) noexcept
    {
        const double f = 2.0 * std::sin(kTau * 0.5 * std::min(pitch, kRate / 7.0) / kRate);
        m_low += f * m_band;
        const double high = in - m_low - (width * m_band);
        m_band += f * high;
    }
    double m_low = 0.0;
    double m_band = 0.0;
};

struct Point
{
    double at; // 0..1 of the way
    double value;
};
double along(std::span<const Point> points, double t) noexcept
{
    for (std::size_t i = 1; i < points.size(); ++i)
    {
        if (t <= points[i].at)
        {
            const Point& a = points[i - 1];
            const Point& b = points[i];
            return a.value + ((b.value - a.value) * smooth(a.at, b.at, t));
        }
    }
    return points.back().value;
}

void add(Wave& to, const Wave& what, double at, double loud = 1.0)
{
    const auto from = static_cast<std::size_t>(at * kRate);
    if (to.size() < from + what.size())
    {
        to.resize(from + what.size(), 0.0F);
    }
    for (std::size_t i = 0; i < what.size(); ++i)
    {
        to[from + i] += static_cast<float>(what[i] * loud);
    }
}

// As loud as asked at its loudest, without an edge at either end.
Wave finished(Wave wave, double peak)
{
    float most = 1e-6F;
    for (const float v : wave)
    {
        most = std::max(most, std::abs(v));
    }
    const std::size_t edge = std::min<std::size_t>(wave.size() / 2, 90);
    for (std::size_t i = 0; i < wave.size(); ++i)
    {
        const std::size_t end = wave.size() - 1 - i;
        const double fade =
            std::min(1.0, static_cast<double>(std::min(i * 4, end)) / static_cast<double>(edge));
        wave[i] = static_cast<float>(wave[i] / most * peak * fade);
    }
    return wave;
}

// The little room it is in: a few walls close by, and the soft rest of it. Without one a sound is inside of
// the ear, and sounds made.
Wave inRoom(const Wave& dry, double much)
{
    Wave out = dry;
    out.resize(dry.size() + static_cast<std::size_t>(0.11 * kRate), 0.0F);
    constexpr std::array<Point, 4> walls = {
        {{0.0041, 0.34}, {0.0073, -0.27}, {0.0117, 0.21}, {0.0169, -0.15}}};
    for (const Point& wall : walls)
    {
        const auto late = static_cast<std::size_t>(wall.at * kRate);
        for (std::size_t i = 0; i < dry.size(); ++i)
        {
            out[i + late] += static_cast<float>(dry[i] * wall.value * much);
        }
    }
    constexpr std::array<std::size_t, 4> echoes = {503, 613, 743, 859}; // samples; they share nothing
    for (std::size_t n = 0; n < echoes.size(); ++n)
    {
        Wave line(echoes[n], 0.0F);
        std::size_t at = 0;
        double dull = 0.0;
        for (std::size_t i = 0; i < out.size(); ++i)
        {
            const double back = line[at];
            dull += (back - dull) * 0.42; // walls take the high parts first
            line[at] = static_cast<float>((i < dry.size() ? dry[i] : 0.0F) + (dull * 0.62));
            at = (at + 1) % line.size();
            out[i] += static_cast<float>(back * much * (n % 2 == 0 ? 0.16 : -0.16));
        }
    }
    return out;
}

// A soft button under a paw: what it is made of rings for a moment (a few tones, each with its own end), a
// tiny tick where the two meet, and the cushion under the paw.
struct Click
{
    double body = 240.0;  // Hz, the lowest of its tones
    double cushion = 0.5; // how much of the paw there is
    double tick = 0.2;    // and of the meeting
    double length = 1.0;
};
Wave pressed(const Click& button, std::uint32_t seed)
{
    struct Tone
    {
        double at; // times the body
        double loud;
        double rings; // seconds
    };
    constexpr std::array<Tone, 6> kTones = {{{1.0, 1.0, 0.0260},
                                             {1.83, 0.62, 0.0170},
                                             {2.71, 0.40, 0.0115},
                                             {4.16, 0.22, 0.0072},
                                             {6.05, 0.11, 0.0046},
                                             {8.90, 0.06, 0.0030}}};
    Wave wave = silence(0.17 * button.length);
    Noise noise(seed);
    std::array<double, kTones.size()> phases{};
    std::array<double, kTones.size()> where{};
    std::array<double, kTones.size()> loud{};
    for (std::size_t k = 0; k < kTones.size(); ++k)
    {
        // Not hit at the very same spot twice.
        where[k] = button.body * kTones[k].at * (1.0 + (0.022 * noise.next()));
        loud[k] = kTones[k].loud * (1.0 + (0.26 * noise.next()));
        phases[k] = noise.next() * 0.5;
    }
    Filter meets;
    Filter fur;
    double low = 0.0;
    for (std::size_t i = 0; i < wave.size(); ++i)
    {
        const double t = static_cast<double>(i) / kRate;
        const double air = noise.next();
        double sum = 0.0;
        for (std::size_t k = 0; k < kTones.size(); ++k)
        {
            phases[k] += kTau * where[k] * (1.0 + (0.05 * std::exp(-t / 0.004))) / kRate;
            sum += std::sin(phases[k]) * loud[k] * std::exp(-t / (kTones[k].rings * button.length));
        }
        low += kTau * (button.body * 0.47) * (1.0 + (0.5 * std::exp(-t / 0.012))) / kRate;
        const double cushion = std::sin(low) * button.cushion * std::exp(-t / (0.030 * button.length));
        const double tick = meets.band(air, 3'400.0, 0.9) * button.tick * std::exp(-t / 0.0011);
        const double brush = fur.low(air, 900.0) * button.cushion * 0.5 * std::exp(-t / 0.010);
        wave[i] = static_cast<float>(((sum * 0.52) + cushion + tick + brush) * smooth(0.0, 0.0011, t));
    }
    return wave;
}

// A paw on the desk: a low, short, round knock, and a breath of fur. `deep` in Hz; a hamster's is a
// fingertip.
Wave pawTap(double deep, double length, double fur, std::uint32_t seed)
{
    Wave wave = silence(0.20 * length);
    Noise noise(seed);
    Filter soft;
    double phase = 0.0;
    double second = 0.0;
    double knock = 0.0;
    for (std::size_t i = 0; i < wave.size(); ++i)
    {
        const double t = static_cast<double>(i) / kRate;
        const double fall = std::exp(-t / (0.016 * length));
        const double pitch = deep * (1.0 + (0.85 * fall));
        phase += kTau * pitch / kRate;
        second += kTau * pitch * 2.02 / kRate;
        knock += kTau * (deep * 4.6) * (1.0 + (0.3 * fall)) / kRate;
        const double attack = smooth(0.0, 0.0042, t);
        const double body = std::sin(phase) * std::exp(-t / (0.036 * length));
        const double round = std::sin(second) * 0.34 * std::exp(-t / (0.020 * length));
        const double touch = std::sin(knock) * 0.20 * std::exp(-t / (0.0085 * length));
        const double brush = soft.low(noise.next(), deep * 9.0) * fur * std::exp(-t / (0.011 * length));
        wave[i] = static_cast<float>(std::tanh((body + round + touch + brush) * 1.25) * attack);
    }
    return wave;
}

// A voice: a throat's tone, shaped by a mouth that opens and closes. Every part of the tone is laid down by
// itself.
struct Mouth
{
    double seconds = 0.5;
    std::span<const Point> pitch; // Hz
    std::span<const Point> first; // where the mouth rings, Hz
    std::span<const Point> second;
    std::span<const Point> loud;
    double third = 3'000.0;
    double rough = 0.0; // breath in it
    double tremble = 0.0;
    double bright = 1.15; // how fast its high parts fade: more, duller
};
Wave voice(const Mouth& mouth, std::uint32_t seed)
{
    Wave wave = silence(mouth.seconds);
    constexpr int kMost = 26;
    std::array<double, kMost> phases{};
    Noise noise(seed);
    Filter breathOne;
    Filter breathTwo;
    for (std::size_t i = 0; i < wave.size(); ++i)
    {
        const double at = static_cast<double>(i) / static_cast<double>(wave.size());
        const double t = static_cast<double>(i) / kRate;
        const double pitch = along(mouth.pitch, at) *
                             (1.0 + (mouth.tremble * std::sin(kTau * 6.1 * t) * smooth(0.25, 0.6, at)));
        const double one = along(mouth.first, at);
        const double two = along(mouth.second, at);
        const auto rings = [](double f, double where, double wide) {
            const double off = (f - where) / wide;
            return 1.0 / (1.0 + (off * off));
        };
        double sum = 0.0;
        for (int k = 0; k < kMost; ++k)
        {
            const double f = pitch * (k + 1);
            if (f > 9'000.0)
            {
                break;
            }
            phases[static_cast<std::size_t>(k)] += kTau * f / kRate;
            const double gain = (rings(f, one, 150.0) + (0.72 * rings(f, two, 230.0)) +
                                 (0.26 * rings(f, mouth.third, 420.0)) + 0.035) /
                                std::pow(k + 1.0, mouth.bright - 0.55);
            sum += std::sin(phases[static_cast<std::size_t>(k)] + (k * 0.7)) * gain;
        }
        const double air = noise.next();
        const double breath =
            (breathOne.band(air, one * 1.5, 0.5) + breathTwo.band(air, two, 0.4)) * mouth.rough;
        wave[i] = static_cast<float>((sum + breath) * along(mouth.loud, at));
    }
    return wave;
}

Wave meow()
{
    constexpr std::array<Point, 5> pitch = {{{0.0, 610}, {0.22, 790}, {0.5, 820}, {0.78, 640}, {1.0, 520}}};
    constexpr std::array<Point, 5> first = {{{0.0, 380}, {0.18, 520}, {0.45, 980}, {0.75, 760}, {1.0, 430}}};
    constexpr std::array<Point, 5> second = {
        {{0.0, 2'500}, {0.2, 2'350}, {0.5, 1'750}, {0.8, 1'180}, {1.0, 900}}};
    constexpr std::array<Point, 6> loud = {
        {{0.0, 0.0}, {0.07, 0.35}, {0.3, 0.95}, {0.55, 1.0}, {0.82, 0.45}, {1.0, 0.0}}};
    return voice({.seconds = 0.52,
                  .pitch = pitch,
                  .first = first,
                  .second = second,
                  .loud = loud,
                  .third = 3'400,
                  .rough = 0.10,
                  .tremble = 0.012,
                  .bright = 1.2},
                 11);
}

Wave woof()
{
    constexpr std::array<Point, 4> pitch = {{{0.0, 400}, {0.18, 620}, {0.5, 500}, {1.0, 300}}};
    constexpr std::array<Point, 4> first = {{{0.0, 450}, {0.2, 980}, {0.6, 820}, {1.0, 420}}};
    constexpr std::array<Point, 3> second = {{{0.0, 1'100}, {0.3, 1'650}, {1.0, 950}}};
    constexpr std::array<Point, 5> loud = {{{0.0, 0.0}, {0.06, 0.9}, {0.35, 1.0}, {0.7, 0.35}, {1.0, 0.0}}};
    return voice({.seconds = 0.20,
                  .pitch = pitch,
                  .first = first,
                  .second = second,
                  .loud = loud,
                  .third = 2'700,
                  .rough = 0.42,
                  .bright = 1.05},
                 23);
}

// Rabbits hardly speak: a small, soft "mm?" of a question.
Wave hum()
{
    constexpr std::array<Point, 4> pitch = {{{0.0, 430}, {0.3, 400}, {0.7, 560}, {1.0, 640}}};
    constexpr std::array<Point, 3> first = {{{0.0, 380}, {0.6, 560}, {1.0, 460}}};
    constexpr std::array<Point, 3> second = {{{0.0, 1'050}, {0.6, 1'300}, {1.0, 1'200}}};
    constexpr std::array<Point, 4> loud = {{{0.0, 0.0}, {0.18, 0.8}, {0.7, 1.0}, {1.0, 0.0}}};
    return voice({.seconds = 0.20,
                  .pitch = pitch,
                  .first = first,
                  .second = second,
                  .loud = loud,
                  .third = 2'500,
                  .rough = 0.07,
                  .bright = 1.75},
                 31);
}

Wave squeak(double high, double seconds)
{
    const std::array<Point, 4> pitch = {
        {{0.0, 1'500 * high}, {0.3, 2'250 * high}, {0.65, 2'050 * high}, {1.0, 1'650 * high}}};
    constexpr std::array<Point, 2> first = {{{0.0, 2'000}, {1.0, 2'300}}};
    constexpr std::array<Point, 2> second = {{{0.0, 3'900}, {1.0, 4'300}}};
    constexpr std::array<Point, 4> loud = {{{0.0, 0.0}, {0.15, 0.9}, {0.6, 1.0}, {1.0, 0.0}}};
    return voice({.seconds = seconds,
                  .pitch = pitch,
                  .first = first,
                  .second = second,
                  .loud = loud,
                  .third = 6'000,
                  .rough = 0.05,
                  .bright = 1.9},
                 41);
}

Wave purr()
{
    Wave wave = silence(1.15);
    Noise noise(5);
    Filter chest;
    Filter throat;
    for (std::size_t i = 0; i < wave.size(); ++i)
    {
        const double t = static_cast<double>(i) / kRate;
        const double beat = 0.5 + (0.5 * std::sin(kTau * 24.0 * t));
        const double pulse = beat * beat * beat;
        const double air = noise.next();
        const double low = chest.low(air, 210.0, 0.7) * 2.4;
        const double mid = throat.band(air, 520.0, 0.9) * 0.45;
        const double swell = smooth(0.0, 0.22, t) * (1.0 - smooth(0.80, 1.15, t));
        wave[i] = static_cast<float>(((low + mid) * pulse * swell) +
                                     (std::sin(kTau * 48.0 * t) * 0.10 * pulse * swell));
    }
    return wave;
}

Wave pant()
{
    Wave wave = silence(0.1);
    for (int n = 0; n < 4; ++n)
    {
        Wave breath = silence(0.13);
        Noise noise(60U + static_cast<std::uint32_t>(n));
        Filter one;
        Filter two;
        const double open = n % 2 == 0 ? 1'250.0 : 950.0;
        for (std::size_t i = 0; i < breath.size(); ++i)
        {
            const double at = static_cast<double>(i) / static_cast<double>(breath.size());
            const double air = noise.next();
            breath[i] =
                static_cast<float>((one.band(air, open, 0.45) + (0.5 * two.band(air, open * 2.3, 0.5))) *
                                   std::sin(at * kTau * 0.5) * std::sin(at * kTau * 0.5));
        }
        add(wave, breath, 0.155 * n);
    }
    return wave;
}

// A rabbit's purr is its teeth, very softly.
Wave chatter()
{
    Wave wave = silence(0.1);
    for (int n = 0; n < 15; ++n)
    {
        Wave tick = silence(0.018);
        Noise noise(80U + static_cast<std::uint32_t>(n));
        Filter tooth;
        for (std::size_t i = 0; i < tick.size(); ++i)
        {
            const double t = static_cast<double>(i) / kRate;
            tick[i] = static_cast<float>(tooth.band(noise.next(), 1'350.0, 0.35) * std::exp(-t / 0.0036) *
                                         smooth(0.0, 0.0012, t));
        }
        add(wave, tick, 0.043 * n, std::sin((n + 1) / 16.0 * kTau * 0.5) * (n % 2 == 0 ? 1.0 : 0.72));
    }
    return wave;
}

Wave whoosh()
{
    Wave wave = silence(0.34);
    Noise noise(7);
    Filter wind;
    Filter under;
    constexpr std::array<Point, 3> pitch = {{{0.0, 260}, {0.42, 980}, {1.0, 300}}};
    for (std::size_t i = 0; i < wave.size(); ++i)
    {
        const double at = static_cast<double>(i) / static_cast<double>(wave.size());
        const double air = noise.next();
        const double f = along(pitch, at);
        const double swell = smooth(0.0, 0.28, at) * (1.0 - smooth(0.38, 1.0, at));
        wave[i] =
            static_cast<float>((wind.band(air, f, 0.55) + (0.9 * under.low(air, f * 0.5, 0.9))) * swell);
    }
    return wave;
}

Wave bonk()
{
    Wave wave = silence(0.55);
    double phase = 0.0;
    double wood = 0.0;
    double spring = 0.0;
    for (std::size_t i = 0; i < wave.size(); ++i)
    {
        const double t = static_cast<double>(i) / kRate;
        phase += kTau * (98.0 * (1.0 + (1.1 * std::exp(-t / 0.018)))) / kRate;
        wood += kTau * 455.0 / kRate;
        spring += kTau * (215.0 * (1.0 + (0.34 * std::sin(kTau * 15.0 * t) * std::exp(-t / 0.20)))) / kRate;
        const double body = std::sin(phase) * std::exp(-t / 0.055);
        const double knock = std::sin(wood) * 0.30 * std::exp(-t / 0.016);
        const double boing = std::sin(spring) * 0.30 * std::exp(-t / 0.15) * smooth(0.015, 0.06, t);
        wave[i] = static_cast<float>(std::tanh((body + knock + boing) * 1.3) * smooth(0.0, 0.003, t));
    }
    return wave;
}

Wave bounce()
{
    Wave wave = silence(0.1);
    double at = 0.0;
    double loud = 1.0;
    double gap = 0.17;
    for (int n = 0; n < 4; ++n)
    {
        add(wave, pawTap(132.0 + (9.0 * n), 0.85, 0.12, 90U + static_cast<std::uint32_t>(n)), at, loud);
        at += gap;
        gap *= 0.68;
        loud *= 0.55;
    }
    return wave;
}

Wave munch()
{
    Wave wave = silence(0.1);
    for (int n = 0; n < 4; ++n)
    {
        Wave bite = silence(0.075);
        Noise noise(120U + static_cast<std::uint32_t>(n * 7));
        Filter crisp;
        Filter jaw;
        double grain = 0.0;
        for (std::size_t i = 0; i < bite.size(); ++i)
        {
            const double t = static_cast<double>(i) / kRate;
            if (i % 190 == 0)
            {
                grain = 0.25 + (0.75 * std::abs(noise.next()));
            }
            const double air = noise.next();
            bite[i] =
                static_cast<float>(((crisp.band(air, 2'900.0, 0.7) * 0.55) + (jaw.low(air, 480.0) * 0.8)) *
                                   grain * std::exp(-t / 0.022) * smooth(0.0, 0.003, t));
        }
        add(wave, bite, 0.135 * n, n % 2 == 0 ? 1.0 : 0.72);
    }
    return wave;
}

} // namespace

std::vector<float> soundOf(Kind kind, Sound sound, int take)
{
    // How each one clicks.
    constexpr std::array<Click, kKinds> kPaws = {
        {{.body = 262.0, .cushion = 0.62, .tick = 0.50, .length = 1.0},
         {.body = 214.0, .cushion = 0.80, .tick = 0.40, .length = 1.12},
         {.body = 300.0, .cushion = 0.70, .tick = 0.34, .length = 0.92},
         {.body = 430.0, .cushion = 0.42, .tick = 0.55, .length = 0.74}}};
    const Click& paw = kPaws[static_cast<std::size_t>(kind)];
    const auto seed = static_cast<std::uint32_t>(3 + static_cast<int>(kind) + (take * 97));
    const auto like = [&](double higher, double shorter, double softer) {
        return Click{paw.body * higher, paw.cushion * softer, paw.tick, paw.length * shorter};
    };
    switch (sound)
    {
    case Sound::TapLeft:
        return finished(inRoom(pressed(paw, seed), 0.55), 0.58);
    case Sound::TapRight:
        return finished(inRoom(pressed(like(1.17, 0.94, 0.9), seed + 20U), 0.55), 0.56);
    case Sound::TapBoth: {
        Wave wave = pressed(like(0.94, 1.05, 1.0), seed + 40U);
        add(wave, pressed(like(1.12, 1.0, 0.9), seed + 41U), 0.034, 0.8);
        return finished(inRoom(wave, 0.55), 0.60);
    }
    case Sound::Lift:
        return finished(inRoom(pressed(like(1.52, 0.60, 0.25), seed + 60U), 0.55), 0.24);
    case Sound::Voice:
        switch (kind)
        {
        case Kind::Cat:
            return finished(inRoom(meow(), 0.30), 0.42);
        case Kind::Dog:
            return finished(inRoom(woof(), 0.34), 0.46);
        case Kind::Rabbit:
            return finished(inRoom(hum(), 0.30), 0.34);
        case Kind::Hamster: {
            Wave wave = squeak(1.0, 0.085);
            add(wave, squeak(1.16, 0.075), 0.115, 0.85);
            return finished(inRoom(wave, 0.35), 0.26);
        }
        }
        break;
    case Sound::Purr:
        switch (kind)
        {
        case Kind::Cat:
            return finished(purr(), 0.50);
        case Kind::Dog:
            return finished(pant(), 0.26);
        case Kind::Rabbit:
            return finished(chatter(), 0.30);
        case Kind::Hamster: {
            Wave wave = squeak(0.92, 0.06);
            add(wave, squeak(1.02, 0.06), 0.095, 0.9);
            add(wave, squeak(1.14, 0.06), 0.185, 0.9);
            add(wave, squeak(1.28, 0.09), 0.275, 1.0);
            return finished(inRoom(wave, 0.35), 0.24);
        }
        }
        break;
    case Sound::Whoosh:
        return finished(whoosh(), 0.34);
    case Sound::Bonk:
        return finished(inRoom(bonk(), 0.40), 0.60);
    case Sound::Bounce:
        return finished(inRoom(bounce(), 0.45), 0.55);
    case Sound::Munch:
        return finished(inRoom(munch(), 0.35), 0.26);
    }
    return {};
}

} // namespace rmw::bar::buddy

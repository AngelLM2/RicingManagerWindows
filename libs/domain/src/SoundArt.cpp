#include "rmw/domain/SoundArt.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace rmw::domain
{
namespace
{

constexpr double kRate = 44100.0;
constexpr double kLongest = 1.6;     // seconds
constexpr double kHighest = 15000.0; // Hz: nothing above it, so nothing folds back
constexpr double kPeak = 0.66;       // of full scale, about -3.6 dB

// ---- arithmetic ------------------------------------------------------------------------------------------

// Not the library's sin and exp: theirs differ in the last digit from one PC to another, and a sound is known
// by its bytes. These are also faster.

// Of a turn: 0.25 is the top.
double sine(double turns)
{
    double r = turns - std::floor(turns + 0.5);
    if (r > 0.25)
    {
        r = 0.5 - r;
    }
    else if (r < -0.25)
    {
        r = -0.5 - r;
    }
    const double x = r * 6.283185307179586;
    const double s = x * x;
    return x * (1.0 - (s / 6.0 *
                       (1.0 - (s / 20.0 * (1.0 - (s / 42.0 * (1.0 - (s / 72.0 * (1.0 - (s / 110.0))))))))));
}

// 2 to the power of `x`.
double powerOfTwo(double x)
{
    const double whole = std::floor(x);
    const double y = (x - whole) * 0.6931471805599453;
    double term = 1.0;
    double sum = 1.0;
    for (int i = 1; i <= 14; ++i)
    {
        term *= y / i;
        sum += term;
    }
    return std::ldexp(sum, static_cast<int>(whole));
}

// What a level is multiplied by at each sample to fall 60 dB in `seconds`.
double fallIn(double seconds)
{
    return powerOfTwo(-9.965784284662087 / (seconds * kRate));
}

// The frequency of a note, as pianos number them: 69 is 440 Hz.
double hertz(double note)
{
    return 440.0 * powerOfTwo((note - 69.0) / 12.0);
}

std::size_t samplesIn(double seconds)
{
    return static_cast<std::size_t>(seconds * kRate);
}

// ---- the instruments -------------------------------------------------------------------------------------

// One of the tones a note is made of.
struct Partial
{
    double ratio = 1.0; // to the note's own frequency
    double gain = 1.0;
    double decay = 0.5; // seconds until it is not heard (60 dB less)
};

struct Voice
{
    std::span<const Partial> partials;
    double attack = 0.002; // seconds
    double hold = 0.0;     // seconds before it starts to fall
    double beat = 0.0;     // cents between its two strings: above 0 it shimmers
    double from = 1.0;     // where its pitch comes from, of its own frequency...
    double slide = 0.0;    // ...and the seconds it takes to get there
};

// Glass and small metal ring in tones that are no multiples of each other.
constexpr auto kGlass = std::to_array<Partial>({
    {1.0, 1.0, 0.95},
    {2.32, 0.34, 0.5},
    {4.25, 0.16, 0.26},
    {6.63, 0.08, 0.12},
});
// A thick glass, tapped: for what warns.
constexpr auto kTumbler = std::to_array<Partial>({
    {1.0, 1.0, 0.6},
    {1.51, 0.3, 0.34},
    {2.71, 0.34, 0.24},
    {5.15, 0.12, 0.1},
});
// A marimba's bar is cut so that its second tone is two octaves up.
constexpr auto kWood = std::to_array<Partial>({
    {1.0, 1.0, 0.42},
    {3.93, 0.2, 0.12},
    {9.4, 0.07, 0.04},
});
// A kalimba's tongue: rings longer, with a small buzz of metal.
constexpr auto kThumb = std::to_array<Partial>({
    {1.0, 1.0, 0.7},
    {2.0, 0.12, 0.3},
    {5.4, 0.12, 0.09},
    {8.9, 0.04, 0.04},
});
constexpr auto kBubble = std::to_array<Partial>({
    {1.0, 1.0, 0.16},
    {2.0, 0.06, 0.07},
});
constexpr auto kPool = std::to_array<Partial>({
    {1.0, 1.0, 0.5},
    {1.5, 0.12, 0.3},
    {2.0, 0.08, 0.2},
});
constexpr auto kFelt = std::to_array<Partial>({
    {1.0, 1.0, 1.5},
    {2.001, 0.3, 0.9},
    {3.004, 0.09, 0.55},
    {4.01, 0.035, 0.3},
});
constexpr auto kBright = std::to_array<Partial>({
    {1.0, 1.0, 1.1},
    {2.0, 0.42, 0.7},
    {3.01, 0.2, 0.42},
    {4.02, 0.14, 0.3},
    {6.05, 0.07, 0.16},
});

// ---- the room they play in -------------------------------------------------------------------------------

struct Room
{
    double wet = 0.1;   // how much of it is heard
    double tail = 0.5;  // seconds until it is quiet
    double dull = 0.4;  // what its walls take from the high tones, 0 to 1
    double soft = 9000; // Hz: above it, everything is a little less
    double level = 0.0; // dB, over what the event asks
};

class Studio
{
public:
    explicit Studio(const Room& room)
        : m_room(room)
        , m_sound(samplesIn(kLongest), 0.0)
    {
    }

    // `at` in seconds, `note` as pianos number them, `length` of the instrument's own.
    void play(const Voice& voice, double at, double note, double gain, double length = 1.0)
    {
        const double own = hertz(note);
        for (const Partial& partial : voice.partials)
        {
            if (own * partial.ratio * std::max(1.0, voice.from) > kHighest)
            {
                continue;
            }
            if (voice.beat > 0.0)
            {
                const double apart = powerOfTwo(voice.beat / 2400.0);
                tone(voice, at, own * partial.ratio * apart, partial.decay * length,
                     gain * partial.gain * 0.5);
                tone(voice, at, own * partial.ratio / apart, partial.decay * length,
                     gain * partial.gain * 0.5);
            }
            else
            {
                tone(voice, at, own * partial.ratio, partial.decay * length, gain * partial.gain);
            }
        }
    }

    // A breath of noise around `frequency`: what strikes, what splashes. `width`: 0.2 whistles, 2 is wide.
    void noise(double at, double frequency, double width, double seconds, double gain, double attack = 0.0008)
    {
        const std::size_t start = samplesIn(at);
        const double fall = fallIn(seconds);
        const double turn = 2.0 * sine(std::min(frequency, kHighest * 0.5) / kRate / 2.0);
        double level = gain;
        double low = 0.0;
        double band = 0.0;
        for (std::size_t i = start; i < m_sound.size() && level > gain * 0.001; ++i)
        {
            // the same hiss every time.
            m_seed = (m_seed * 1664525U) + 1013904223U;
            const double white = (static_cast<double>(m_seed >> 8U) / 8388608.0) - 1.0;
            low += turn * band;
            band += turn * (white - low - (width * band));
            m_sound[i] += band * level * swell(static_cast<double>(i - start) / kRate, attack);
            level *= fall;
        }
    }

    // The whole of it: the room, the edges, and as loud as `loudness` (LUFS, at its loudest moment).
    [[nodiscard]] std::vector<std::int16_t> finish(double loudness)
    {
        soften();
        reverberate();
        trim();
        const double gain = gainFor(loudness + m_room.level);
        std::vector<std::int16_t> samples;
        samples.reserve(m_sound.size());
        for (const double value : m_sound)
        {
            samples.push_back(static_cast<std::int16_t>(std::floor((value * gain * 32767.0) + 0.5)));
        }
        return samples;
    }

private:
    static double swell(double time, double attack)
    {
        if (time >= attack)
        {
            return 1.0;
        }
        const double s = time / attack;
        return s * s * (3.0 - (2.0 * s));
    }

    void tone(const Voice& voice, double at, double frequency, double decay, double gain)
    {
        const std::size_t start = samplesIn(at);
        const std::size_t held = start + samplesIn(voice.hold);
        const double fall = fallIn(decay);
        const double step = frequency / kRate;
        // Once its pitch rests, each sample is the one before turned by the same angle: no sine to work out.
        const double across = sine(step + 0.25);
        const double up = sine(step);
        double turns = 0.0;
        double x = 1.0;
        double y = 0.0;
        double level = gain;
        for (std::size_t i = start; i < m_sound.size() && level > gain * 0.0005; ++i)
        {
            const double time = static_cast<double>(i - start) / kRate;
            m_sound[i] += y * level * swell(time, voice.attack);
            if (time < voice.slide)
            {
                turns += step * (voice.from + ((1.0 - voice.from) * time / voice.slide));
                x = sine(turns + 0.25);
                y = sine(turns);
            }
            else
            {
                const double turned = (x * across) - (y * up);
                y = (y * across) + (x * up);
                x = turned;
            }
            if (i >= held)
            {
                level *= fall;
            }
        }
    }

    // Two gentle slopes: the high tones a little less, and nothing below what is heard (nor a constant).
    void soften()
    {
        const double pass = 1.0 - powerOfTwo(-9.064720283654388 * m_room.soft / kRate);
        const double block = 1.0 - powerOfTwo(-9.064720283654388 * 45.0 / kRate);
        double high = 0.0;
        double slow = 0.0;
        double slower = 0.0;
        for (double& value : m_sound)
        {
            high += pass * (value - high);
            slow += block * (high - slow);
            const double without = high - slow;
            slower += block * (without - slower);
            value = without - slower;
        }
    }

    // A small room: four echoes that feed themselves, blurred by two more.
    void reverberate()
    {
        constexpr std::array<std::size_t, 4> kEchoes = {907, 1021, 1153, 1277};
        constexpr std::array<std::size_t, 2> kBlurs = {241, 397};
        std::vector<double> wet(m_sound.size(), 0.0);
        for (const std::size_t length : kEchoes)
        {
            std::vector<double> line(length, 0.0);
            const double back =
                powerOfTwo(-9.965784284662087 * static_cast<double>(length) / (m_room.tail * kRate));
            double damped = 0.0;
            std::size_t at = 0;
            for (std::size_t i = 0; i < m_sound.size(); ++i)
            {
                const double out = line[at];
                damped = (out * (1.0 - m_room.dull)) + (damped * m_room.dull);
                line[at] = m_sound[i] + (damped * back);
                wet[i] += out * 0.25;
                at = at + 1 == length ? 0 : at + 1;
            }
        }
        for (const std::size_t length : kBlurs)
        {
            std::vector<double> line(length, 0.0);
            std::size_t at = 0;
            for (double& value : wet)
            {
                const double out = line[at] - (0.5 * value);
                line[at] = value + (0.5 * out);
                value = out;
                at = at + 1 == length ? 0 : at + 1;
            }
        }
        for (std::size_t i = 0; i < m_sound.size(); ++i)
        {
            m_sound[i] += wet[i] * m_room.wet;
        }
    }

    // Ends where nothing more is heard, and both edges are silence: a cut would click.
    void trim()
    {
        double peak = 0.0;
        for (const double value : m_sound)
        {
            peak = std::max(peak, std::abs(value));
        }
        std::size_t end = m_sound.size();
        while (end > 1 && std::abs(m_sound[end - 1]) < peak * 0.003)
        {
            --end;
        }
        // One that was still sounding at the end goes away slowly.
        const std::size_t fade = std::min(end / 3, samplesIn(end == m_sound.size() ? 0.4 : 0.05));
        m_sound.resize(end);
        for (std::size_t i = 0; i < fade; ++i)
        {
            const double s = static_cast<double>(i) / static_cast<double>(fade);
            m_sound[end - 1 - i] *= s * s * (3.0 - (2.0 * s));
        }
        const std::size_t rise = std::min<std::size_t>(end, 32);
        for (std::size_t i = 0; i < rise; ++i)
        {
            m_sound[i] *= static_cast<double>(i) / static_cast<double>(rise);
        }
    }

    // As ears weigh it (ITU-R BS.1770: a little more of the high tones, none of the lowest), over the loudest
    // 0.4 s: what makes a short tick and a long chord equals.
    [[nodiscard]] double gainFor(double loudness) const
    {
        const std::size_t window = samplesIn(0.4);
        std::vector<double> sums;
        sums.reserve(m_sound.size() + 1);
        sums.push_back(0.0);
        double peak = 0.0;
        double before = 0.0;
        double earlier = 0.0;
        double shelfBefore = 0.0;
        double shelfEarlier = 0.0;
        double weighedBefore = 0.0;
        double weighedEarlier = 0.0;
        for (const double value : m_sound)
        {
            const double shelf = (1.5308412300503478 * value) - (2.6509799951547297 * before) +
                                 (1.169079079921587 * earlier) + (1.6636551132560204 * shelfBefore) -
                                 (0.7125954280732254 * shelfEarlier);
            const double weighed = shelf - (2.0 * shelfBefore) + shelfEarlier +
                                   (1.989169673629796 * weighedBefore) -
                                   (0.9891990357870393 * weighedEarlier);
            earlier = before;
            before = value;
            shelfEarlier = shelfBefore;
            shelfBefore = shelf;
            weighedEarlier = weighedBefore;
            weighedBefore = weighed;
            sums.push_back(sums.back() + (weighed * weighed));
            peak = std::max(peak, std::abs(value));
        }
        double most = 0.0;
        for (std::size_t end = 1; end < sums.size(); ++end)
        {
            most = std::max(most, sums[end] - sums[end > window ? end - window : 0]);
        }
        if (most <= 0.0 || peak <= 0.0)
        {
            return 0.0;
        }
        const double wanted =
            powerOfTwo((loudness + 0.691) / 3.010299956639812) * static_cast<double>(window);
        return std::min(std::sqrt(wanted / most), kPeak / peak);
    }

    Room m_room;
    std::vector<double> m_sound;
    std::uint32_t m_seed = 20071;
};

// ---- the packs -------------------------------------------------------------------------------------------

// All of them say the same with their own voice: what comes goes up, what leaves goes down, what warns is
// low, what asks does not come to rest.

void glass(Studio& s, SoundEvent event)
{
    const auto bell = [&](double at, double note, double gain, double length = 1.0) {
        s.play({kGlass, 0.0015, 0.0, 5.0}, at, note, gain, length);
        s.noise(at, 6200.0, 0.6, 0.012, gain * 0.35);
    };
    const auto thick = [&](double at, double note, double gain, double length = 1.0) {
        s.play({kTumbler, 0.002, 0.0, 9.0}, at, note, gain, length);
        s.noise(at, 2600.0, 0.8, 0.018, gain * 0.4);
    };
    switch (event)
    {
    case SoundEvent::Beep:
        bell(0.0, 88, 1.0, 0.55);
        break;
    case SoundEvent::Asterisk:
        bell(0.0, 87, 0.8, 0.7);
        bell(0.09, 94, 1.0, 0.9);
        break;
    case SoundEvent::Exclamation:
        thick(0.0, 80, 1.0);
        thick(0.13, 74, 1.0, 1.2);
        break;
    case SoundEvent::Critical:
        thick(0.0, 70, 1.0, 0.7);
        thick(0.15, 70, 0.9, 0.7);
        thick(0.3, 64, 1.1, 1.6);
        break;
    case SoundEvent::Question:
        bell(0.0, 85, 0.8, 0.6);
        bell(0.11, 83, 0.7, 0.6);
        bell(0.24, 90, 1.0, 0.8);
        break;
    case SoundEvent::Notification:
        bell(0.0, 90, 0.8, 0.7);
        bell(0.08, 87, 0.7, 0.7);
        bell(0.18, 95, 1.0);
        break;
    case SoundEvent::Message:
        bell(0.0, 92, 0.8, 0.5);
        bell(0.07, 97, 1.0, 0.7);
        break;
    case SoundEvent::Mail:
        bell(0.0, 83, 0.7, 0.9);
        bell(0.09, 87, 0.7, 0.9);
        bell(0.18, 90, 0.8, 0.9);
        bell(0.29, 97, 0.9, 1.1);
        break;
    case SoundEvent::Reminder:
        bell(0.0, 92, 0.9, 0.7);
        bell(0.2, 87, 0.9, 0.8);
        bell(0.52, 92, 0.8, 0.7);
        bell(0.72, 87, 0.8, 1.0);
        break;
    case SoundEvent::DeviceConnect:
        bell(0.0, 80, 0.8, 0.5);
        bell(0.1, 89, 1.0, 0.8);
        break;
    case SoundEvent::DeviceDisconnect:
        bell(0.0, 89, 0.9, 0.5);
        bell(0.1, 80, 0.9, 0.8);
        break;
    case SoundEvent::DeviceFail:
        thick(0.0, 78, 1.0, 0.5);
        thick(0.11, 77, 0.9, 0.5);
        thick(0.22, 71, 1.0, 0.9);
        break;
    case SoundEvent::LowBattery:
        bell(0.0, 83, 0.9, 0.8);
        bell(0.22, 78, 0.8, 1.2);
        break;
    case SoundEvent::CriticalBattery:
        thick(0.0, 79, 1.0, 0.6);
        thick(0.16, 73, 1.0, 0.7);
        thick(0.46, 79, 1.0, 0.6);
        thick(0.62, 73, 1.0, 1.1);
        break;
    case SoundEvent::Unlock:
        bell(0.0, 75, 0.7, 1.4);
        bell(0.1, 82, 0.7, 1.3);
        bell(0.2, 87, 0.8, 1.2);
        bell(0.34, 94, 0.8, 1.2);
        break;
    case SoundEvent::PrintComplete:
        bell(0.0, 87, 0.6, 0.3);
        bell(0.1, 87, 0.6, 0.3);
        bell(0.24, 92, 1.0, 1.1);
        break;
    case SoundEvent::EmptyRecycleBin:
        // Shards that fall into a drawer.
        bell(0.0, 99, 0.6, 0.25);
        bell(0.07, 96, 0.7, 0.25);
        bell(0.13, 92, 0.7, 0.3);
        bell(0.18, 89, 0.8, 0.3);
        bell(0.22, 85, 0.8, 0.45);
        s.noise(0.02, 5200.0, 0.9, 0.35, 0.18, 0.05);
        break;
    case SoundEvent::Navigating:
        bell(0.0, 93, 1.0, 0.09);
        break;
    }
}

void wood(Studio& s, SoundEvent event)
{
    const auto bar = [&](double at, double note, double gain, double length = 1.0) {
        s.play({kWood, 0.0018}, at, note, gain, length);
        s.noise(at, 950.0, 1.2, 0.022, gain * 0.55);
    };
    const auto thumb = [&](double at, double note, double gain, double length = 1.0) {
        s.play({kThumb, 0.0015}, at, note, gain, length);
        s.noise(at, 1900.0, 1.0, 0.014, gain * 0.3);
    };
    const auto knock = [&](double at, double gain) {
        s.noise(at, 420.0, 0.5, 0.06, gain * 1.6);
        s.play({kWood, 0.001, 0.0, 0.0, 1.25, 0.02}, at, 55, gain * 0.5, 0.25);
    };
    switch (event)
    {
    case SoundEvent::Beep:
        bar(0.0, 72, 1.0, 0.8);
        break;
    case SoundEvent::Asterisk:
        bar(0.0, 69, 0.8);
        bar(0.1, 74, 1.0);
        break;
    case SoundEvent::Exclamation:
        bar(0.0, 60, 1.0);
        bar(0.0, 66, 0.5);
        bar(0.14, 57, 1.0, 1.3);
        break;
    case SoundEvent::Critical:
        knock(0.0, 0.8);
        knock(0.12, 0.9);
        bar(0.25, 54, 1.0, 1.6);
        bar(0.25, 60, 0.5, 1.3);
        break;
    case SoundEvent::Question:
        bar(0.0, 69, 0.8, 0.8);
        bar(0.12, 67, 0.7, 0.8);
        bar(0.25, 76, 1.0, 1.1);
        break;
    case SoundEvent::Notification:
        thumb(0.0, 74, 0.8);
        thumb(0.1, 81, 0.9);
        thumb(0.2, 78, 0.8, 1.1);
        break;
    case SoundEvent::Message:
        thumb(0.0, 79, 0.8, 0.6);
        thumb(0.08, 86, 1.0, 0.8);
        break;
    case SoundEvent::Mail:
        thumb(0.0, 69, 0.8);
        thumb(0.1, 74, 0.8);
        thumb(0.2, 76, 0.8);
        thumb(0.32, 81, 1.0, 1.2);
        break;
    case SoundEvent::Reminder:
        bar(0.0, 74, 0.9);
        bar(0.12, 74, 0.7);
        bar(0.24, 78, 1.0);
        bar(0.6, 74, 0.8);
        bar(0.72, 74, 0.6);
        bar(0.84, 78, 0.9, 1.2);
        break;
    case SoundEvent::DeviceConnect:
        bar(0.0, 62, 0.9, 0.8);
        bar(0.11, 71, 1.0);
        break;
    case SoundEvent::DeviceDisconnect:
        bar(0.0, 71, 0.9, 0.8);
        bar(0.11, 62, 1.0);
        break;
    case SoundEvent::DeviceFail:
        knock(0.0, 0.7);
        bar(0.02, 61, 0.9, 0.5);
        bar(0.13, 60, 0.9, 0.5);
        bar(0.24, 54, 1.0, 1.1);
        break;
    case SoundEvent::LowBattery:
        thumb(0.0, 69, 0.9);
        thumb(0.24, 64, 0.8, 1.2);
        break;
    case SoundEvent::CriticalBattery:
        bar(0.0, 64, 1.0, 0.7);
        bar(0.13, 58, 1.0, 0.8);
        bar(0.42, 64, 1.0, 0.7);
        bar(0.55, 58, 1.0, 1.4);
        break;
    case SoundEvent::Unlock:
        thumb(0.0, 62, 0.8, 1.3);
        thumb(0.11, 69, 0.8, 1.2);
        thumb(0.22, 74, 0.8, 1.2);
        thumb(0.33, 78, 0.9, 1.3);
        bar(0.0, 50, 0.4, 1.5);
        break;
    case SoundEvent::PrintComplete:
        bar(0.0, 74, 0.6, 0.4);
        bar(0.09, 74, 0.6, 0.4);
        bar(0.18, 74, 0.6, 0.4);
        thumb(0.32, 81, 1.0, 1.1);
        break;
    case SoundEvent::EmptyRecycleBin:
        // Blocks that tumble out of a box.
        bar(0.0, 79, 0.7, 0.35);
        bar(0.08, 74, 0.8, 0.35);
        bar(0.15, 76, 0.7, 0.35);
        bar(0.21, 69, 0.9, 0.35);
        bar(0.29, 64, 0.9, 0.5);
        knock(0.38, 0.8);
        break;
    case SoundEvent::Navigating:
        bar(0.0, 76, 1.0, 0.16);
        break;
    }
}

void drops(Studio& s, SoundEvent event)
{
    // A bubble under the water rises in pitch as it closes; the ring of the pool stays a little.
    const auto drop = [&](double at, double note, double gain, double length = 1.0) {
        s.play({kBubble, 0.004, 0.012, 0.0, 0.5, 0.055}, at, note, gain, length);
        s.play({kPool, 0.02}, at + 0.03, note, gain * 0.3, length);
        s.noise(at, 3800.0, 0.7, 0.012, gain * 0.12);
    };
    // One that sinks.
    const auto sink = [&](double at, double note, double gain, double length = 1.0) {
        s.play({kBubble, 0.005, 0.03, 0.0, 1.7, 0.09}, at, note, gain, length * 1.4);
        s.play({kPool, 0.03}, at + 0.06, note, gain * 0.25, length);
    };
    const auto splash = [&](double at, double gain, double seconds) {
        s.noise(at, 2400.0, 1.1, seconds, gain, 0.012);
    };
    switch (event)
    {
    case SoundEvent::Beep:
        drop(0.0, 82, 1.0);
        break;
    case SoundEvent::Asterisk:
        drop(0.0, 79, 0.9);
        drop(0.12, 86, 0.9);
        break;
    case SoundEvent::Exclamation:
        sink(0.0, 70, 1.0);
        sink(0.17, 65, 1.0, 1.4);
        break;
    case SoundEvent::Critical:
        splash(0.0, 0.5, 0.16);
        sink(0.02, 62, 1.0);
        sink(0.17, 61, 0.9);
        sink(0.34, 55, 1.2, 2.2);
        break;
    case SoundEvent::Question:
        drop(0.0, 81, 0.8);
        drop(0.13, 77, 0.8);
        drop(0.29, 88, 1.0);
        break;
    case SoundEvent::Notification:
        drop(0.0, 84, 0.9);
        drop(0.1, 91, 0.7, 0.8);
        drop(0.22, 87, 0.9, 1.3);
        break;
    case SoundEvent::Message:
        drop(0.0, 89, 0.9, 0.8);
        drop(0.09, 94, 0.9);
        break;
    case SoundEvent::Mail:
        drop(0.0, 77, 0.9);
        drop(0.11, 82, 0.8);
        drop(0.2, 86, 0.8);
        drop(0.33, 91, 0.9, 1.4);
        splash(0.3, 0.1, 0.25);
        break;
    case SoundEvent::Reminder:
        drop(0.0, 86, 0.9);
        drop(0.16, 82, 0.9);
        drop(0.32, 86, 0.9);
        drop(0.7, 86, 0.8);
        drop(0.86, 82, 0.8, 1.4);
        break;
    case SoundEvent::DeviceConnect:
        s.play({kBubble, 0.006, 0.05, 0.0, 0.42, 0.12}, 0.0, 77, 1.0, 1.0);
        drop(0.14, 86, 0.9, 1.2);
        break;
    case SoundEvent::DeviceDisconnect:
        drop(0.0, 86, 0.8, 0.8);
        s.play({kBubble, 0.006, 0.08, 0.0, 2.2, 0.14}, 0.11, 70, 1.0, 1.6);
        break;
    case SoundEvent::DeviceFail:
        sink(0.0, 74, 0.9, 0.6);
        sink(0.12, 73, 0.9, 0.6);
        splash(0.24, 0.35, 0.12);
        sink(0.25, 66, 1.0, 1.2);
        break;
    case SoundEvent::LowBattery:
        sink(0.0, 77, 0.9);
        sink(0.26, 72, 0.9, 1.6);
        break;
    case SoundEvent::CriticalBattery:
        sink(0.0, 72, 1.0, 0.8);
        sink(0.15, 66, 1.0, 0.8);
        sink(0.46, 72, 1.0, 0.8);
        sink(0.61, 66, 1.0, 1.7);
        break;
    case SoundEvent::Unlock:
        drop(0.0, 74, 0.8, 1.4);
        drop(0.09, 81, 0.8, 1.4);
        drop(0.17, 79, 0.6);
        drop(0.26, 86, 0.8, 1.6);
        drop(0.42, 93, 0.6, 1.8);
        splash(0.0, 0.14, 0.7);
        break;
    case SoundEvent::PrintComplete:
        drop(0.0, 82, 0.6, 0.6);
        drop(0.08, 84, 0.6, 0.6);
        drop(0.16, 82, 0.6, 0.6);
        drop(0.32, 89, 1.0, 1.4);
        break;
    case SoundEvent::EmptyRecycleBin:
        // The last of the water goes down the drain.
        drop(0.0, 91, 0.6, 0.6);
        drop(0.07, 88, 0.6, 0.6);
        drop(0.13, 85, 0.7, 0.6);
        drop(0.18, 81, 0.7, 0.6);
        splash(0.05, 0.3, 0.4);
        sink(0.27, 67, 1.0, 1.1);
        break;
    case SoundEvent::Navigating:
        drop(0.0, 90, 1.0, 0.25);
        break;
    }
}

// A square wave whose pulse is on for `on` of its turn, up to where a small speaker goes.
std::array<Partial, 24> pulse(double on)
{
    std::array<Partial, 24> partials;
    for (std::size_t i = 0; i < partials.size(); ++i)
    {
        const double n = static_cast<double>(i) + 1.0;
        const double rounded = 1.0 - (n / 26.0); // rounded a little: old televisions did the same
        partials[i] = {n, sine(n * on / 2.0) / n * rounded * rounded, 0.09};
    }
    return partials;
}

std::array<Partial, 6> triangle()
{
    std::array<Partial, 6> partials;
    for (std::size_t i = 0; i < partials.size(); ++i)
    {
        const double n = (static_cast<double>(i) * 2.0) + 1.0;
        partials[i] = {n, (i % 2 == 0 ? 1.0 : -1.0) / (n * n), 0.12};
    }
    return partials;
}

void arcade(Studio& s, SoundEvent event)
{
    const auto square = pulse(0.5);
    const auto thin = pulse(0.25);
    const auto hollow = triangle();
    // `seconds` held, then gone at once.
    const auto lead = [&](double at, double note, double seconds, double gain = 0.6) {
        s.play({thin, 0.0015, seconds}, at, note, gain, 0.6);
    };
    const auto deep = [&](double at, double note, double seconds, double gain = 0.6) {
        s.play({square, 0.002, seconds}, at, note, gain, 0.6);
    };
    const auto flute = [&](double at, double note, double seconds, double gain = 1.0) {
        s.play({hollow, 0.002, seconds}, at, note, gain);
    };
    switch (event)
    {
    case SoundEvent::Beep:
        lead(0.0, 81, 0.07);
        break;
    case SoundEvent::Asterisk:
        lead(0.0, 76, 0.05);
        lead(0.06, 81, 0.1);
        flute(0.06, 69, 0.1, 0.6);
        break;
    case SoundEvent::Exclamation:
        deep(0.0, 62, 0.08);
        deep(0.11, 56, 0.14);
        break;
    case SoundEvent::Critical:
        // Three steps down, each one falling.
        s.play({square, 0.002, 0.09, 0.0, 1.35, 0.1}, 0.0, 57, 0.6, 0.5);
        s.play({square, 0.002, 0.09, 0.0, 1.35, 0.1}, 0.14, 53, 0.6, 0.5);
        s.play({square, 0.002, 0.22, 0.0, 1.5, 0.24}, 0.28, 45, 0.7, 1.4);
        break;
    case SoundEvent::Question:
        lead(0.0, 74, 0.05);
        lead(0.07, 72, 0.05);
        s.play({thin, 0.0015, 0.13, 0.0, 0.84, 0.09}, 0.15, 81, 0.6, 0.7);
        break;
    case SoundEvent::Notification:
        lead(0.0, 74, 0.045);
        lead(0.055, 78, 0.045);
        lead(0.11, 81, 0.045);
        lead(0.165, 85, 0.12);
        flute(0.165, 69, 0.12, 0.6);
        break;
    case SoundEvent::Message:
        lead(0.0, 85, 0.04);
        lead(0.08, 85, 0.04);
        lead(0.13, 90, 0.07);
        break;
    case SoundEvent::Mail:
        lead(0.0, 73, 0.05);
        lead(0.06, 78, 0.05);
        lead(0.12, 76, 0.05);
        lead(0.18, 81, 0.05);
        lead(0.24, 85, 0.16);
        flute(0.0, 57, 0.1, 0.7);
        flute(0.24, 61, 0.16, 0.7);
        break;
    case SoundEvent::Reminder:
        for (const double at : {0.0, 0.42, 0.84})
        {
            lead(at, 83, 0.05);
            lead(at + 0.07, 80, 0.05);
            lead(at + 0.14, 83, 0.07);
        }
        break;
    case SoundEvent::DeviceConnect:
        lead(0.0, 69, 0.04);
        lead(0.05, 73, 0.04);
        lead(0.1, 80, 0.1);
        break;
    case SoundEvent::DeviceDisconnect:
        lead(0.0, 80, 0.04);
        lead(0.05, 73, 0.04);
        lead(0.1, 69, 0.1);
        break;
    case SoundEvent::DeviceFail:
        deep(0.0, 64, 0.05);
        deep(0.09, 64, 0.05);
        s.play({square, 0.002, 0.15, 0.0, 1.25, 0.16}, 0.18, 57, 0.6, 0.9);
        break;
    case SoundEvent::LowBattery:
        flute(0.0, 76, 0.09);
        flute(0.14, 72, 0.09);
        flute(0.28, 67, 0.16);
        break;
    case SoundEvent::CriticalBattery:
        for (const double at : {0.0, 0.2, 0.4})
        {
            deep(at, 69, 0.05);
            deep(at + 0.08, 63, 0.06);
        }
        break;
    case SoundEvent::Unlock:
        lead(0.0, 66, 0.06);
        lead(0.07, 73, 0.06);
        lead(0.14, 76, 0.06);
        lead(0.21, 78, 0.06);
        lead(0.28, 85, 0.06);
        lead(0.35, 80, 0.06);
        lead(0.42, 90, 0.2);
        flute(0.0, 54, 0.2, 0.8);
        flute(0.21, 57, 0.18, 0.8);
        flute(0.42, 59, 0.24, 0.8);
        break;
    case SoundEvent::PrintComplete:
        lead(0.0, 78, 0.03, 0.5);
        lead(0.06, 78, 0.03, 0.5);
        lead(0.12, 78, 0.03, 0.5);
        lead(0.2, 82, 0.06);
        lead(0.27, 87, 0.12);
        break;
    case SoundEvent::EmptyRecycleBin:
        // Crunched, then a small puff.
        s.noise(0.0, 1800.0, 1.4, 0.07, 1.2);
        s.noise(0.09, 1300.0, 1.4, 0.07, 1.2);
        s.noise(0.18, 900.0, 1.4, 0.16, 1.4);
        s.play({thin, 0.002, 0.12, 0.0, 2.4, 0.14}, 0.0, 62, 0.5, 0.6);
        break;
    case SoundEvent::Navigating:
        flute(0.0, 88, 0.008, 1.0);
        break;
    }
}

void soft(Studio& s, SoundEvent event)
{
    const auto key = [&](double at, double note, double gain, double length = 1.0) {
        s.play({kFelt, 0.022, 0.0, 3.0}, at, note, gain, length * 0.8);
        s.noise(at, 500.0, 1.0, 0.05, gain * 0.05, 0.01);
    };
    switch (event)
    {
    case SoundEvent::Beep:
        key(0.0, 67, 1.0, 0.45);
        break;
    case SoundEvent::Asterisk:
        key(0.0, 67, 0.8, 0.6);
        key(0.12, 72, 0.9, 0.7);
        break;
    case SoundEvent::Exclamation:
        key(0.0, 62, 1.0, 0.7);
        key(0.02, 65, 0.6, 0.7);
        key(0.2, 59, 1.0, 0.9);
        break;
    case SoundEvent::Critical:
        key(0.0, 57, 1.0, 1.0);
        key(0.0, 60, 0.8, 1.0);
        key(0.22, 54, 1.0, 1.1);
        key(0.22, 60, 0.7, 1.1);
        break;
    case SoundEvent::Question:
        key(0.0, 65, 0.8, 0.6);
        key(0.16, 64, 0.8, 0.6);
        key(0.32, 71, 0.9, 0.8);
        break;
    case SoundEvent::Notification:
        key(0.0, 72, 0.8, 0.8);
        key(0.13, 76, 0.8, 0.9);
        break;
    case SoundEvent::Message:
        key(0.0, 76, 0.8, 0.5);
        key(0.1, 79, 0.9, 0.7);
        break;
    case SoundEvent::Mail:
        key(0.0, 64, 0.7, 1.0);
        key(0.12, 71, 0.7, 1.0);
        key(0.25, 74, 0.9, 1.0);
        break;
    case SoundEvent::Reminder:
        key(0.0, 71, 0.9, 0.8);
        key(0.28, 67, 0.9, 0.8);
        key(0.7, 71, 0.8, 0.8);
        break;
    case SoundEvent::DeviceConnect:
        key(0.0, 60, 0.8, 0.6);
        key(0.14, 69, 0.9, 0.7);
        break;
    case SoundEvent::DeviceDisconnect:
        key(0.0, 69, 0.8, 0.6);
        key(0.14, 60, 0.9, 0.7);
        break;
    case SoundEvent::DeviceFail:
        key(0.0, 63, 0.9, 0.5);
        key(0.16, 62, 0.9, 0.5);
        key(0.32, 57, 1.0, 0.9);
        break;
    case SoundEvent::LowBattery:
        key(0.0, 64, 0.9, 0.8);
        key(0.3, 59, 0.9, 1.0);
        break;
    case SoundEvent::CriticalBattery:
        key(0.0, 63, 1.0, 0.7);
        key(0.2, 57, 1.0, 0.8);
        key(0.6, 63, 1.0, 0.7);
        key(0.8, 57, 1.0, 0.8);
        break;
    case SoundEvent::Unlock:
        key(0.0, 53, 0.7, 1.3);
        key(0.12, 60, 0.7, 1.2);
        key(0.24, 64, 0.8, 1.2);
        key(0.38, 67, 0.8, 1.2);
        break;
    case SoundEvent::PrintComplete:
        key(0.0, 67, 0.7, 0.4);
        key(0.14, 67, 0.7, 0.4);
        key(0.3, 74, 0.9, 0.9);
        break;
    case SoundEvent::EmptyRecycleBin:
        // A page let go.
        s.noise(0.0, 1500.0, 1.2, 0.5, 0.28, 0.12);
        key(0.04, 72, 0.7, 0.5);
        key(0.13, 67, 0.7, 0.5);
        key(0.24, 60, 0.9, 0.7);
        break;
    case SoundEvent::Navigating:
        key(0.0, 74, 1.0, 0.08);
        break;
    }
}

// A choir's "ah": what a mouth lets through of a voice's tones, at this note.
std::array<Partial, 10> choir(double note)
{
    struct Formant
    {
        double frequency;
        double width;
        double gain;
    };
    constexpr std::array<Formant, 3> kAh = {
        {{750.0, 260.0, 1.0}, {1250.0, 320.0, 0.55}, {2800.0, 700.0, 0.22}}};
    const double own = hertz(note);
    std::array<Partial, 10> partials;
    for (std::size_t i = 0; i < partials.size(); ++i)
    {
        const double n = static_cast<double>(i) + 1.0;
        double mouth = 0.25 / n;
        for (const Formant& formant : kAh)
        {
            const double off = ((own * n) - formant.frequency) / formant.width;
            mouth += formant.gain / (1.0 + (off * off));
        }
        partials[i] = {n, mouth / n, 1.5};
    }
    return partials;
}

void aero(Studio& s, SoundEvent event)
{
    const auto bell = [&](double at, double note, double gain, double length = 1.0) {
        s.play({kBright, 0.002, 0.0, 6.0}, at, note, gain, length);
        s.play({kGlass, 0.001, 0.0, 4.0}, at, note + 12.0, gain * 0.22, length * 0.5);
        s.noise(at, 7000.0, 0.8, 0.01, gain * 0.15);
    };
    const auto voices = [&](double at, double note, double gain, double length = 1.0) {
        const auto sung = choir(note);
        s.play({sung, 0.09, 0.05, 14.0}, at, note, gain * 0.5, length);
        s.play({sung, 0.12, 0.05, 5.0}, at, note, gain * 0.35, length);
    };
    // Light on the water: small drops, high up.
    const auto sparkle = [&](double at, double gain) {
        constexpr std::array<double, 5> kNotes = {98, 105, 102, 109, 107};
        double when = at;
        for (std::size_t i = 0; i < kNotes.size(); ++i)
        {
            s.play({kBubble, 0.003, 0.004, 0.0, 0.72, 0.03}, when, kNotes[i],
                   gain * (i % 2 == 0 ? 0.16 : 0.1), 1.3);
            when += 0.047 + (0.011 * static_cast<double>(i));
        }
    };
    switch (event)
    {
    case SoundEvent::Beep:
        bell(0.0, 81, 1.0, 0.45);
        voices(0.0, 69, 0.25, 0.3);
        break;
    case SoundEvent::Asterisk:
        bell(0.0, 78, 0.8, 0.6);
        bell(0.09, 85, 0.9, 0.7);
        voices(0.02, 66, 0.35, 0.5);
        break;
    case SoundEvent::Exclamation:
        bell(0.0, 71, 0.9, 0.7);
        bell(0.15, 65, 1.0, 0.8);
        voices(0.02, 59, 0.5, 0.6);
        break;
    case SoundEvent::Critical:
        bell(0.0, 62, 1.0, 0.8);
        bell(0.0, 65, 0.6, 0.7);
        bell(0.2, 56, 1.1, 1.1);
        voices(0.05, 50, 0.7, 0.8);
        voices(0.05, 56, 0.5, 0.8);
        break;
    case SoundEvent::Question:
        bell(0.0, 76, 0.8, 0.5);
        bell(0.12, 74, 0.7, 0.5);
        bell(0.26, 83, 0.9, 0.7);
        voices(0.1, 67, 0.35, 0.6);
        break;
    case SoundEvent::Notification:
        // G major with its ninth, opened from the middle.
        bell(0.0, 78, 0.8, 0.8);
        bell(0.09, 86, 0.7, 0.8);
        bell(0.2, 81, 0.9, 1.0);
        voices(0.03, 67, 0.4, 0.7);
        voices(0.03, 74, 0.3, 0.7);
        sparkle(0.24, 0.8);
        break;
    case SoundEvent::Message:
        bell(0.0, 85, 0.8, 0.5);
        bell(0.08, 90, 0.9, 0.6);
        sparkle(0.12, 0.6);
        break;
    case SoundEvent::Mail:
        // D, F sharp, A, C sharp and E: the whole chord, as a letter opens.
        bell(0.0, 74, 0.7, 0.9);
        bell(0.08, 81, 0.7, 0.9);
        bell(0.17, 78, 0.6, 0.9);
        bell(0.28, 88, 0.9, 1.0);
        voices(0.05, 62, 0.4, 0.8);
        voices(0.08, 73, 0.3, 0.8);
        sparkle(0.36, 0.8);
        break;
    case SoundEvent::Reminder:
        bell(0.0, 83, 0.9, 0.7);
        bell(0.17, 78, 0.8, 0.7);
        bell(0.58, 83, 0.8, 0.7);
        bell(0.75, 78, 0.8, 0.9);
        voices(0.05, 71, 0.3, 0.8);
        break;
    case SoundEvent::DeviceConnect:
        bell(0.0, 73, 0.8, 0.5);
        bell(0.1, 81, 0.9, 0.8);
        voices(0.06, 69, 0.3, 0.5);
        sparkle(0.12, 0.5);
        break;
    case SoundEvent::DeviceDisconnect:
        bell(0.0, 81, 0.8, 0.5);
        bell(0.1, 73, 0.9, 0.8);
        voices(0.06, 61, 0.3, 0.5);
        break;
    case SoundEvent::DeviceFail:
        bell(0.0, 70, 0.9, 0.4);
        bell(0.13, 69, 0.9, 0.4);
        bell(0.26, 63, 1.0, 0.8);
        voices(0.2, 57, 0.4, 0.5);
        break;
    case SoundEvent::LowBattery:
        bell(0.0, 76, 0.8, 0.8);
        bell(0.25, 71, 0.8, 1.0);
        voices(0.1, 64, 0.4, 0.7);
        break;
    case SoundEvent::CriticalBattery:
        bell(0.0, 70, 1.0, 0.6);
        bell(0.17, 64, 1.0, 0.6);
        bell(0.5, 70, 1.0, 0.6);
        bell(0.67, 64, 1.0, 0.9);
        voices(0.05, 58, 0.5, 0.9);
        break;
    case SoundEvent::Unlock:
        // The sun comes up: A flat major with its seventh and its ninth, sung, and bells that climb it.
        voices(0.0, 56, 0.6, 1.2);
        voices(0.03, 63, 0.5, 1.2);
        voices(0.06, 67, 0.45, 1.2);
        voices(0.1, 72, 0.4, 1.2);
        bell(0.08, 75, 0.6, 1.0);
        bell(0.2, 82, 0.6, 1.0);
        bell(0.31, 79, 0.5, 1.0);
        bell(0.46, 87, 0.7, 1.1);
        sparkle(0.52, 1.0);
        break;
    case SoundEvent::PrintComplete:
        bell(0.0, 76, 0.6, 0.3);
        bell(0.09, 78, 0.6, 0.3);
        bell(0.22, 85, 0.9, 1.0);
        voices(0.2, 69, 0.3, 0.6);
        break;
    case SoundEvent::EmptyRecycleBin:
        // A breath of air, and the bubbles it takes along.
        s.noise(0.0, 2600.0, 1.0, 0.6, 0.3, 0.14);
        bell(0.05, 88, 0.5, 0.3);
        bell(0.13, 83, 0.5, 0.3);
        bell(0.22, 76, 0.7, 0.6);
        sparkle(0.2, 0.6);
        break;
    case SoundEvent::Navigating:
        bell(0.0, 86, 1.0, 0.07);
        break;
    }
}

Room roomOf(SoundPack pack)
{
    switch (pack)
    {
    case SoundPack::Glass:
        return {0.16, 0.9, 0.25, 11000.0, 0.0};
    case SoundPack::Wood:
        return {0.05, 0.3, 0.6, 5200.0, 0.0};
    case SoundPack::Drops:
        return {0.22, 0.8, 0.45, 8000.0, 0.0};
    case SoundPack::Arcade:
        return {0.02, 0.2, 0.5, 7000.0, 0.0};
    case SoundPack::Soft:
        return {0.12, 0.7, 0.7, 2600.0, -2.0};
    case SoundPack::Aero:
        return {0.24, 1.1, 0.3, 12000.0, 0.0};
    }
    return {};
}

// How loud each one is, in LUFS: the ones that come all day are quieter than the ones that matter.
double loudnessOf(SoundEvent event)
{
    switch (event)
    {
    case SoundEvent::Critical:
    case SoundEvent::CriticalBattery:
        return -19.0;
    case SoundEvent::Exclamation:
    case SoundEvent::DeviceFail:
    case SoundEvent::LowBattery:
    case SoundEvent::Reminder:
        return -20.0;
    case SoundEvent::Beep:
    case SoundEvent::EmptyRecycleBin:
        return -22.0;
    case SoundEvent::Navigating:
        return -42.0;
    case SoundEvent::Asterisk:
    case SoundEvent::Question:
    case SoundEvent::Notification:
    case SoundEvent::Message:
    case SoundEvent::Mail:
    case SoundEvent::DeviceConnect:
    case SoundEvent::DeviceDisconnect:
    case SoundEvent::Unlock:
    case SoundEvent::PrintComplete:
        break;
    }
    return -21.0;
}

std::vector<std::int16_t> samplesOf(SoundPack pack, SoundEvent event)
{
    Room room = roomOf(pack);
    if (event == SoundEvent::Navigating)
    {
        room.wet *= 0.2; // a tick, heard at every folder: no echo after it
    }
    Studio studio(room);
    switch (pack)
    {
    case SoundPack::Glass:
        glass(studio, event);
        break;
    case SoundPack::Wood:
        wood(studio, event);
        break;
    case SoundPack::Drops:
        drops(studio, event);
        break;
    case SoundPack::Arcade:
        arcade(studio, event);
        break;
    case SoundPack::Soft:
        soft(studio, event);
        break;
    case SoundPack::Aero:
        aero(studio, event);
        break;
    }
    return studio.finish(loudnessOf(event));
}

// ---- the file --------------------------------------------------------------------------------------------

void put(std::vector<std::byte>& out, std::uint32_t value, int bytes)
{
    for (int i = 0; i < bytes; ++i)
    {
        out.push_back(static_cast<std::byte>((value >> (8 * i)) & 0xFFU));
    }
}

void putTag(std::vector<std::byte>& out, std::string_view tag)
{
    for (const char c : tag)
    {
        out.push_back(static_cast<std::byte>(c));
    }
}

std::vector<std::byte> waveFile(std::span<const std::int16_t> samples)
{
    constexpr std::uint32_t kSamplesPerSecond = 44100;
    const auto size = static_cast<std::uint32_t>(samples.size() * 2);
    std::vector<std::byte> out;
    out.reserve(samples.size() * 2 + 44);
    putTag(out, "RIFF");
    put(out, 36 + size, 4);
    putTag(out, "WAVEfmt ");
    put(out, 16, 4);
    put(out, 1, 2); // PCM
    put(out, 1, 2); // one channel
    put(out, kSamplesPerSecond, 4);
    put(out, kSamplesPerSecond * 2, 4);
    put(out, 2, 2);
    put(out, 16, 2);
    putTag(out, "data");
    put(out, size, 4);
    for (const std::int16_t sample : samples)
    {
        put(out, static_cast<std::uint16_t>(sample), 2);
    }
    return out;
}

} // namespace

std::span<const SoundPack> soundPacks() noexcept
{
    static constexpr auto kPacks =
        std::to_array<SoundPack>({SoundPack::Glass, SoundPack::Wood, SoundPack::Drops, SoundPack::Arcade,
                                  SoundPack::Soft, SoundPack::Aero});
    return kPacks;
}

std::vector<std::byte> soundArt(SoundPack pack, SoundEvent event)
{
    return waveFile(samplesOf(pack, event));
}

std::vector<std::byte> soundPackSample(SoundPack pack)
{
    std::vector<std::int16_t> all;
    for (const SoundEvent event : {SoundEvent::Notification, SoundEvent::DeviceConnect, SoundEvent::Unlock})
    {
        if (!all.empty())
        {
            all.insert(all.end(), samplesIn(0.12), std::int16_t{0});
        }
        const auto one = samplesOf(pack, event);
        all.insert(all.end(), one.begin(), one.end());
    }
    return waveFile(all);
}

} // namespace rmw::domain

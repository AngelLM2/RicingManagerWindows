#include "rmw/video/Sound.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>
#include <vector>

namespace
{

using namespace rmw;
using namespace std::chrono_literals;

constexpr double kRate = 48'000.0;
constexpr double kTone = 440.0;
// The most one sample of the tone differs from the next, and a little more for a fade over it.
double steepest(double rate, double amplitude)
{
    return 2.0 * std::numbers::pi * kTone / rate * amplitude;
}

// A tone with silence around it, as an encoder leaves it.
class Tone final : public video::SoundSource
{
public:
    Tone(double seconds, double rate = kRate, double edge = 0.0, int* reads = nullptr)
        : m_rate(rate)
        , m_frames(static_cast<std::size_t>(seconds * rate))
        , m_edge(static_cast<std::size_t>(edge * rate))
        , m_reads(reads)
    {
    }
    [[nodiscard]] double rate() const noexcept override { return m_rate; }
    std::size_t read(std::span<float> stereo) override
    {
        if (m_reads != nullptr)
        {
            ++*m_reads;
        }
        const std::size_t frames = std::min({stereo.size() / 2, m_frames - m_at, std::size_t{700}});
        for (std::size_t i = 0; i < frames; ++i, ++m_at)
        {
            const bool heard = m_at >= m_edge && m_at < m_frames - m_edge;
            const double t = static_cast<double>(m_at) / m_rate;
            const double value = heard ? 0.5 * std::sin(2.0 * std::numbers::pi * kTone * t) : 0.0;
            stereo[i * 2] = stereo[(i * 2) + 1] = static_cast<float>(value);
        }
        return frames;
    }
    bool seek(double seconds) override
    {
        m_at = std::min(m_frames, static_cast<std::size_t>(std::llround(seconds * m_rate)));
        return true;
    }

private:
    double m_rate;
    std::size_t m_frames;
    std::size_t m_edge;
    std::size_t m_at = 0;
    int* m_reads;
};

double steepestOf(const std::vector<float>& stereo)
{
    double most = 0.0;
    for (std::size_t i = 2; i < stereo.size(); i += 2)
    {
        most = std::max(most, static_cast<double>(std::abs(stereo[i] - stereo[i - 2])));
    }
    return most;
}

// The longest stretch that is silent, in seconds.
double longestGap(const std::vector<float>& stereo, double rate)
{
    std::size_t longest = 0;
    std::size_t now = 0;
    for (std::size_t i = 0; i < stereo.size(); i += 2)
    {
        now = std::abs(stereo[i]) < 0.002F ? now + 1 : 0;
        longest = std::max(longest, now);
    }
    return static_cast<double>(longest) / rate;
}

std::vector<float> endless(video::EndlessSound& sound, double seconds)
{
    std::vector<float> all;
    std::vector<float> piece(960);
    while (static_cast<double>(all.size()) / 2.0 < seconds * sound.rate())
    {
        EXPECT_TRUE(sound.read(piece));
        all.insert(all.end(), piece.begin(), piece.end());
    }
    return all;
}

TEST(EndlessSound, TurnsWithoutAClickOrAGap)
{
    // 1.2345 s: the tone does not end where it began.
    video::EndlessSound sound(std::make_unique<Tone>(1.2345));
    const auto heard = endless(sound, 6.0);
    EXPECT_GE(sound.turns(), 4U);
    EXPECT_LT(steepestOf(heard), steepest(kRate, 0.5) * 1.3);
    EXPECT_LT(longestGap(heard, kRate), 0.005);
}

TEST(EndlessSound, LeavesOutTheSilenceOfTheEncoder)
{
    video::EndlessSound sound(std::make_unique<Tone>(1.5, kRate, 0.045));
    static_cast<void>(endless(sound, 0.5));
    const auto heard = endless(sound, 5.0);
    EXPECT_GE(sound.turns(), 3U);
    EXPECT_LT(longestGap(heard, kRate), 0.005);
}

TEST(EndlessSound, TurnsWithAPictureThatIsShorter)
{
    video::EndlessSound sound(std::make_unique<Tone>(10.0));
    sound.setLength(2.0);
    const auto heard = endless(sound, 5.0);
    EXPECT_GE(sound.turns(), 2U);
    EXPECT_LT(sound.position(), 2.0);
    EXPECT_LT(steepestOf(heard), steepest(kRate, 0.5) * 1.3);
}

TEST(EndlessSound, WaitsInSilenceForAPictureThatIsLonger)
{
    video::EndlessSound sound(std::make_unique<Tone>(1.0));
    sound.setLength(3.0);
    const auto heard = endless(sound, 5.9);
    EXPECT_EQ(sound.turns(), 1U);
    EXPECT_NEAR(longestGap(heard, kRate), 2.0, 0.05);
    EXPECT_NEAR(sound.position(), 2.9, 0.05);
    EXPECT_LT(steepestOf(heard), steepest(kRate, 0.5) * 1.3);
}

TEST(EndlessSound, KnowsItsPlaceAcrossTurnsAndJumps)
{
    video::EndlessSound sound(std::make_unique<Tone>(2.0));
    static_cast<void>(endless(sound, 1.97));
    EXPECT_NEAR(sound.position(), 1.97, 0.02);
    static_cast<void>(endless(sound, 0.1));
    EXPECT_NEAR(sound.position(), 0.1, 0.03);
    sound.jump(1.5);
    EXPECT_NEAR(sound.position(), 1.5, 0.001);
    static_cast<void>(endless(sound, 1.0));
    EXPECT_NEAR(sound.position(), 0.5, 0.03);
}

TEST(EndlessSound, AVeryShortSoundStillTurns)
{
    video::EndlessSound sound(std::make_unique<Tone>(0.12));
    const auto heard = endless(sound, 2.0);
    EXPECT_LT(steepestOf(heard), steepest(kRate, 0.5) * 1.5);
    EXPECT_GT(sound.turns(), 10U);
}

TEST(EndlessSound, NothingInsideIsSaid)
{
    video::EndlessSound sound(std::make_unique<Tone>(0.0));
    std::vector<float> piece(960);
    EXPECT_FALSE(sound.read(piece));
}

// ---- a track --------------------------------------------------------------------------------------------

struct Listening
{
    std::vector<float> heard;
    double worst = 0.0; // the furthest the sound was from its picture, after the first second
};

// A picture of `length` seconds that turns `early` before its end, as one that is shown frame by frame does.
Listening listen(video::SoundTrack& track, double seconds, double length, double early, double speed = 1.0)
{
    Listening result;
    constexpr std::size_t kPiece = 3840; // 80 ms
    std::vector<float> piece(kPiece * 2);
    for (std::size_t n = 0; static_cast<double>(n * kPiece) / kRate < seconds; ++n)
    {
        const double at = static_cast<double>(n * kPiece) / kRate;
        track.follow(std::fmod(at * speed, length - early), length, speed);
        if (at > 1.0)
        {
            result.worst = std::max(result.worst, std::abs(track.late()));
        }
        std::ranges::fill(piece, 0.0F);
        track.mix(piece);
        result.heard.insert(result.heard.end(), piece.begin(), piece.end());
    }
    return result;
}

TEST(SoundTrack, KeepsUpWithAPictureThatTurnsEarly)
{
    for (const double length : {3.0, 7.0, 15.0})
    {
        video::SoundTrack track(std::make_unique<Tone>(length), kRate);
        track.setGain(1.0F);
        const auto result = listen(track, 60.0, length, 0.030);
        EXPECT_LT(result.worst, 0.1) << length;
        EXPECT_LT(steepestOf(result.heard), steepest(kRate, 0.5) * 1.35) << length;
        // Never cut: not one jump in a minute.
        EXPECT_LT(longestGap({result.heard.begin() + 96'000, result.heard.end()}, kRate), 0.006) << length;
    }
}

TEST(SoundTrack, FilesOfAnotherRateSoundTheSame)
{
    video::SoundTrack track(std::make_unique<Tone>(20.0, 44'100.0), kRate);
    track.setGain(1.0F);
    const auto heard = listen(track, 5.0, 20.0, 0.0).heard;
    // Crossings of zero, upwards, in the last two seconds.
    int crossings = 0;
    for (std::size_t i = heard.size() - 192'000; i + 2 < heard.size(); i += 2)
    {
        crossings += heard[i] < 0.0F && heard[i + 2] >= 0.0F ? 1 : 0;
    }
    EXPECT_NEAR(crossings / 2.0, kTone, 3.0);
    EXPECT_NEAR(*std::ranges::max_element(heard), 0.5, 0.01);
}

TEST(SoundTrack, StartsAndStopsSoftly)
{
    int reads = 0;
    video::SoundTrack track(std::make_unique<Tone>(20.0, kRate, 0.0, &reads), kRate);
    EXPECT_TRUE(track.silent());
    std::vector<float> piece(9600); // 100 ms
    track.mix(piece);
    EXPECT_EQ(reads, 0) << "nobody hears it: nothing is decoded";

    track.setGain(1.0F);
    track.follow(5.0, 20.0, 1.0);
    track.mix(piece);
    EXPECT_NEAR(track.position(), 5.1, 0.01) << "it begins where the picture is";
    EXPECT_LT(std::abs(piece[20]), 0.01F);
    const float begun = *std::ranges::max_element(piece);
    EXPECT_GT(begun, 0.05F);
    EXPECT_LT(begun, 0.25F);
    for (int i = 0; i < 4; ++i)
    {
        std::ranges::fill(piece, 0.0F);
        track.mix(piece);
    }
    EXPECT_NEAR(*std::ranges::max_element(piece), 0.5, 0.01);

    track.setGain(0.0F);
    std::vector<float> away;
    for (int i = 0; i < 4; ++i)
    {
        std::ranges::fill(piece, 0.0F);
        track.mix(piece);
        away.insert(away.end(), piece.begin(), piece.end());
    }
    EXPECT_TRUE(track.silent());
    EXPECT_LT(steepestOf(away), steepest(kRate, 0.5) * 1.2);
    EXPECT_EQ(away.back(), 0.0F);
    const int then = reads;
    track.mix(piece);
    EXPECT_EQ(reads, then);
}

TEST(SoundTrack, FarFromItsPictureItJumpsWithoutAClick)
{
    video::SoundTrack track(std::make_unique<Tone>(30.0), kRate);
    track.setGain(1.0F);
    std::vector<float> all;
    std::vector<float> piece(7680);
    for (int n = 0; n < 50; ++n)
    {
        const double at = (n * 0.08) + (n >= 25 ? 9.0 : 0.0);
        track.follow(at, 30.0, 1.0);
        std::ranges::fill(piece, 0.0F);
        track.mix(piece);
        all.insert(all.end(), piece.begin(), piece.end());
    }
    EXPECT_LT(std::abs(track.late()), 0.02);
    EXPECT_LT(steepestOf(all), steepest(kRate, 0.5) * 1.4);
}

TEST(SoundTrack, GoesAsFastAsThePicture)
{
    for (const double speed : {0.25, 2.0, 4.0})
    {
        video::SoundTrack track(std::make_unique<Tone>(10.0, 96'000.0), kRate);
        track.setGain(1.0F);
        EXPECT_LT(listen(track, 20.0, 10.0, 0.03, speed).worst, 0.1) << speed;
        EXPECT_FALSE(track.dead());
    }
}

TEST(Sound, LoudTogetherIsBentNotCut)
{
    std::vector<float> samples = {0.5F, -0.5F, 1.4F, -3.0F};
    video::soften(samples);
    EXPECT_EQ(samples[0], 0.5F);
    EXPECT_LE(samples[2], 1.0F);
    EXPECT_GE(samples[3], -1.0F);
    EXPECT_GT(samples[2], 0.9F);
}

// ---- who is heard -----------------------------------------------------------------------------------------

TEST(Sound, OneMonitorIsHeardForEachVideo)
{
    using List = std::vector<video::Sounding>;
    using Heard = std::vector<std::size_t>;
    const auto heard = [](const List& monitors) { return video::heardMonitors(monitors); };
    EXPECT_EQ(heard(List{{"a", false, true}, {"a", true, true}, {"a", false, true}}), (Heard{1}));
    EXPECT_EQ(heard(List{{"a", false, true}, {"b", true, true}}), (Heard{0, 1}));
    EXPECT_EQ(heard(List{{"a", false, true}, {"a", true, false}}), (Heard{0})) << "the main one is paused";
    EXPECT_EQ(heard(List{{"", true, true}, {"a", false, false}}), Heard{}) << "a picture makes no sound";
}

TEST(Sound, IsSilentWhenNobodyListens)
{
    EXPECT_FALSE(video::silentNow({}, false));
    EXPECT_TRUE(video::silentNow({}, true));
    EXPECT_TRUE(video::silentNow({.locked = true}, false));
    EXPECT_TRUE(video::silentNow({.displayOff = true}, false));
    EXPECT_TRUE(video::silentNow({.batterySaver = true}, false));
    EXPECT_FALSE(video::silentNow({.onBattery = true}, false)) << "only the energy saver";
}

TEST(Sound, GivesWayToAnotherAppAndComesBack)
{
    video::GiveWay way;
    EXPECT_FALSE(way.tell(true)) << "a notice is not music";
    EXPECT_FALSE(way.tell(false));
    EXPECT_FALSE(way.tell(true));
    EXPECT_TRUE(way.tell(true));
    EXPECT_TRUE(way.tell(false)) << "between two songs";
    EXPECT_TRUE(way.tell(false));
    EXPECT_TRUE(way.tell(true));
    for (int i = 0; i < 3; ++i)
    {
        EXPECT_TRUE(way.tell(false));
    }
    EXPECT_FALSE(way.tell(false));
    way.begin(true);
    EXPECT_TRUE(way.gave()) << "it played before the wallpaper did";
}

TEST(Sound, ThePictureIsWhereItsClockSays)
{
    const auto now = video::Clock::now();
    const video::PictureTime time{1.0, now, 2.0, 10.0};
    EXPECT_NEAR(time.positionAt(now + 2s), 5.0, 1e-9);
    EXPECT_NEAR(time.positionAt(now + 5s), 1.0, 1e-9);
    EXPECT_NEAR(time.positionAt(now - 1s), 9.0, 1e-9);
    EXPECT_EQ(video::gainOf(0), 0.0F);
    EXPECT_EQ(video::gainOf(100), 1.0F);
    EXPECT_EQ(video::gainOf(900), 1.0F);
}

} // namespace

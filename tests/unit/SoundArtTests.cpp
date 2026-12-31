#include "rmw/domain/RiceParser.hpp"
#include "rmw/domain/RiceWriter.hpp"
#include "rmw/domain/SoundArt.hpp"
#include "rmw/domain/SoundFiles.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

// The sounds Ricing Manager makes ([sounds] pack): files Windows plays, one for every event.
namespace
{

using namespace rmw::domain;

constexpr std::size_t kHeader = 44;

std::vector<int> samplesOf(const std::vector<std::byte>& wave)
{
    std::vector<int> samples;
    for (std::size_t i = kHeader; i + 1 < wave.size(); i += 2)
    {
        const auto low = std::to_integer<std::uint32_t>(wave[i]);
        const auto high = std::to_integer<std::uint32_t>(wave[i + 1]);
        samples.push_back(static_cast<std::int16_t>(static_cast<std::uint16_t>(low | (high << 8U))));
    }
    return samples;
}

TEST(SoundArt, EverySoundIsAFileWindowsPlays)
{
    EXPECT_EQ(soundPacks().size(), 6u);
    for (const SoundPack pack : soundPacks())
    {
        std::vector<std::vector<std::byte>> all;
        for (std::size_t i = 0; i < kSoundEventCount; ++i)
        {
            const auto event = static_cast<SoundEvent>(i);
            const std::string name = std::string(toString(pack)) + ", " + std::string(riceName(event));
            auto wave = soundArt(pack, event);
            const auto format = validateWaveFile(wave);
            ASSERT_TRUE(format.has_value()) << name << ": " << format.error().message();
            EXPECT_EQ(format->encoding, 1) << name;
            EXPECT_EQ(format->channels, 1) << name;
            EXPECT_EQ(format->sampleRate, 44100u) << name;
            EXPECT_EQ(format->bitsPerSample, 16) << name;
            EXPECT_EQ(format->dataBytes + kHeader, wave.size()) << name;
            EXPECT_GE(format->seconds(), 0.05) << name;
            EXPECT_LE(format->seconds(), 1.61) << name;

            const auto samples = samplesOf(wave);
            ASSERT_GT(samples.size(), 100u) << name;
            int peak = 0;
            std::int64_t sum = 0;
            for (const int sample : samples)
            {
                peak = std::max(peak, std::abs(sample));
                sum += sample;
            }
            EXPECT_LT(peak, 23000) << name << ": never near the top";
            EXPECT_GT(peak, 100) << name << ": heard";
            EXPECT_LT(std::abs(sum / static_cast<std::int64_t>(samples.size())), 20)
                << name << ": around zero";
            // Nothing clicks: it comes out of silence and goes back to it.
            EXPECT_EQ(samples.front(), 0) << name;
            EXPECT_EQ(samples.back(), 0) << name;
            for (std::size_t n = 0; n < 20; ++n)
            {
                EXPECT_LT(std::abs(samples[samples.size() - 1 - n]), 40) << name;
            }
            EXPECT_EQ(std::ranges::find(all, wave), all.end()) << name << ": like another one of its pack";
            all.push_back(std::move(wave));
        }
    }
    EXPECT_EQ(soundArt(SoundPack::Aero, SoundEvent::Unlock), soundArt(SoundPack::Aero, SoundEvent::Unlock));
}

TEST(SoundArt, OpeningAFolderIsBarelyHeard)
{
    const auto peakOf = [](SoundPack pack, SoundEvent event) {
        int peak = 0;
        for (const int sample : samplesOf(soundArt(pack, event)))
        {
            peak = std::max(peak, std::abs(sample));
        }
        return peak;
    };
    for (const SoundPack pack : soundPacks())
    {
        EXPECT_LT(peakOf(pack, SoundEvent::Navigating) * 2, peakOf(pack, SoundEvent::Notification))
            << toString(pack);
    }
}

TEST(SoundArt, ASampleOfAPackIsOneFile)
{
    for (const SoundPack pack : soundPacks())
    {
        const auto format = validateWaveFile(soundPackSample(pack));
        ASSERT_TRUE(format.has_value()) << toString(pack);
        EXPECT_GT(format->seconds(), 1.0) << toString(pack);
        EXPECT_LT(format->seconds(), 5.0) << toString(pack);
    }
}

constexpr std::string_view kHead = "schema = 1\n[meta]\nname = \"Heard\"\n";

TEST(SoundArt, ARiceAsksForAPackByName)
{
    for (const SoundPack pack : soundPacks())
    {
        Diagnostics diagnostics;
        const auto rice = parseRice(
            std::string(kHead) + "[sounds]\npack = \"" + std::string(toString(pack)) + "\"\n", diagnostics);
        ASSERT_TRUE(rice.has_value()) << diagnostics.errorSummary("rice.toml");
        ASSERT_TRUE(rice->sounds.has_value());
        EXPECT_EQ(rice->sounds->pack, pack);
        const std::string written = writeRice(*rice);
        const auto again = parseRice(written, diagnostics);
        ASSERT_TRUE(again.has_value()) << written;
        EXPECT_EQ(again->sounds->pack, pack) << written;
        EXPECT_EQ(writeRice(*again), written);
    }
    Diagnostics diagnostics;
    EXPECT_FALSE(parseRice(std::string(kHead) + "[sounds]\npack = \"trumpets\"\n", diagnostics).has_value());
    EXPECT_NE(diagnostics.errorSummary("rice.toml").find("glass"), std::string::npos)
        << "it says which there are";
}

TEST(SoundArt, AnOwnFileComesBeforeThePackAndThePackBeforeTheScheme)
{
    using From = HeardSound::From;
    std::optional<SoundsConfig> sounds;
    EXPECT_EQ(heardSound(sounds, SoundEvent::Mail).from, From::Windows);
    sounds.emplace();
    EXPECT_EQ(heardSound(sounds, SoundEvent::Mail).from, From::Windows);
    sounds->scheme = SoundScheme::None;
    EXPECT_EQ(heardSound(sounds, SoundEvent::Mail).from, From::Silence);
    sounds->pack = SoundPack::Drops;
    EXPECT_EQ(heardSound(sounds, SoundEvent::Mail).from, From::Pack);
    EXPECT_EQ(heardSound(sounds, SoundEvent::Mail).pack, SoundPack::Drops);
    sounds->events = {{SoundEvent::Mail, "assets/sounds/mail.wav"}, {SoundEvent::Beep, ""}};
    EXPECT_EQ(heardSound(sounds, SoundEvent::Mail).from, From::File);
    EXPECT_EQ(heardSound(sounds, SoundEvent::Mail).file, "assets/sounds/mail.wav");
    EXPECT_EQ(heardSound(sounds, SoundEvent::Beep).from, From::Silence) << "silent on purpose";
    EXPECT_EQ(heardSound(sounds, SoundEvent::Unlock).from, From::Pack);
}

} // namespace

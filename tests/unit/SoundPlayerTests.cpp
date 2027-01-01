#include "rmw/audio/SoundPlayer.hpp"
#include "rmw/audio/VideoSound.hpp"

#include "TempDir.hpp"
#include "ToneVideo.hpp"

#include <gtest/gtest.h>

#include <windows.h>

#include <mfapi.h>
#include <psapi.h>

#include <objbase.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <iostream>
#include <mutex>
#include <numbers>
#include <thread>
#include <utility>

namespace
{

using namespace rmw;
using namespace std::chrono_literals;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

constexpr double kTone = 500.0;

// What a made-up device heard, at the pace of a real one.
struct Heard
{
    std::mutex mutex;
    std::vector<float> samples;
    std::atomic<bool> there = true;
    std::atomic<int> opened = 0;
    std::atomic<int> starts = 0;
    std::atomic<int> gone = 0; // outputs given back
    std::function<void()> changed;

    [[nodiscard]] std::vector<float> take()
    {
        const std::scoped_lock lock(mutex);
        return std::exchange(samples, {});
    }
    void change()
    {
        std::function<void()> tell;
        {
            const std::scoped_lock lock(mutex);
            tell = changed;
        }
        tell();
    }
};

class MadeUpOutput final : public audio::SoundOutput
{
public:
    MadeUpOutput(std::shared_ptr<Heard> heard, std::function<void()> changed)
        : m_heard(std::move(heard))
    {
        const std::scoped_lock lock(m_heard->mutex);
        m_heard->changed = std::move(changed);
    }
    ~MadeUpOutput() override { ++m_heard->gone; }
    MadeUpOutput(const MadeUpOutput&) = delete;
    MadeUpOutput& operator=(const MadeUpOutput&) = delete;
    MadeUpOutput(MadeUpOutput&&) = delete;
    MadeUpOutput& operator=(MadeUpOutput&&) = delete;

    [[nodiscard]] bool open() override
    {
        ++m_heard->opened;
        m_waiting = 0.0;
        return m_heard->there;
    }
    void close() noexcept override { m_runs = false; }
    [[nodiscard]] double rate() const noexcept override { return 48'000.0; }
    [[nodiscard]] std::optional<std::size_t> room() override
    {
        drain();
        return m_heard->there ? std::optional(static_cast<std::size_t>(11'520.0 - m_waiting)) : std::nullopt;
    }
    [[nodiscard]] double ahead() override
    {
        drain();
        return m_waiting / rate();
    }
    [[nodiscard]] bool write(std::span<const float> stereo) override
    {
        m_waiting += static_cast<double>(stereo.size() / 2);
        const std::scoped_lock lock(m_heard->mutex);
        m_heard->samples.insert(m_heard->samples.end(), stereo.begin(), stereo.end());
        return true;
    }
    [[nodiscard]] bool start() override
    {
        ++m_heard->starts;
        m_last = Clock::now();
        m_runs = true;
        return true;
    }
    void stop() noexcept override { m_runs = false; }

private:
    void drain()
    {
        const auto now = Clock::now();
        if (m_runs)
        {
            m_waiting = std::max(0.0, m_waiting - (std::chrono::duration<double>(now - m_last).count() * rate()));
        }
        m_last = now;
    }

    std::shared_ptr<Heard> m_heard;
    double m_waiting = 0.0;
    Clock::time_point m_last = Clock::now();
    bool m_runs = false;
};

double loudest(const std::vector<float>& samples)
{
    double most = 0.0;
    for (const float value : samples)
    {
        most = std::max(most, static_cast<double>(std::abs(value)));
    }
    return most;
}

double steepest(const std::vector<float>& samples)
{
    double most = 0.0;
    for (std::size_t i = 2; i < samples.size(); i += 2)
    {
        most = std::max(most, static_cast<double>(std::abs(samples[i] - samples[i - 2])));
    }
    return most;
}

class SoundPlayer : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)));
        m_com = true;
        if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE)))
        {
            GTEST_SKIP() << "this Windows has no Media Foundation";
        }
        m_mf = true;
    }
    void TearDown() override
    {
        if (m_mf)
        {
            MFShutdown();
        }
        if (m_com)
        {
            CoUninitialize();
        }
    }
    // Empty: this Windows cannot encode one.
    fs::path video(const wchar_t* name, double seconds, double tone, UINT32 rate = 48'000)
    {
        const fs::path file = m_folder.path() / name;
        const HRESULT hr = test::writeToneVideo(file.c_str(), seconds, tone, rate);
        if (FAILED(hr))
        {
            ADD_FAILURE() << "no test video: 0x" << std::hex << static_cast<unsigned long>(hr);
            return {};
        }
        return file;
    }
    audio::SoundParts parts()
    {
        audio::SoundParts parts;
        parts.output = [this](std::function<void()> changed) {
            return std::make_unique<MadeUpOutput>(m_heard, std::move(changed));
        };
        parts.others = [this] {
            ++m_looks;
            return m_others.load();
        };
        return parts;
    }
    static bool until(const auto& what, std::chrono::milliseconds time = 5s)
    {
        for (const auto end = Clock::now() + time; Clock::now() < end; std::this_thread::sleep_for(10ms))
        {
            if (what())
            {
                return true;
            }
        }
        return what();
    }

    test::TempDir m_folder;
    std::shared_ptr<Heard> m_heard = std::make_shared<Heard>();
    std::atomic<bool> m_others = false;
    std::atomic<int> m_looks = 0;
    bool m_com = false;
    bool m_mf = false;
};

TEST_F(SoundPlayer, AVideoSaysWhetherItHasASound)
{
    const auto loud = video(L"loud.mp4", 1.0, kTone);
    const auto mute = video(L"mute.mp4", 1.0, 0.0);
    ASSERT_FALSE(loud.empty() || mute.empty());
    const auto yes = audio::videoHasSound(loud);
    ASSERT_TRUE(yes.has_value()) << yes.error().toString();
    EXPECT_TRUE(*yes);
    const auto no = audio::videoHasSound(mute);
    ASSERT_TRUE(no.has_value()) << no.error().toString();
    EXPECT_FALSE(*no);
    EXPECT_FALSE(audio::videoHasSound(m_folder.path() / L"none.mp4").has_value());
}

TEST_F(SoundPlayer, TheToneComesOutOfTheFile)
{
    for (const UINT32 rate : {44'100U, 48'000U})
    {
        const auto file = video(rate == 48'000U ? L"a.mp4" : L"b.mp4", 2.0, kTone, rate);
        ASSERT_FALSE(file.empty());
        auto source = audio::openVideoSound(file);
        ASSERT_TRUE(source.has_value()) << source.error().toString();
        EXPECT_EQ((*source)->rate(), rate);
        std::vector<float> all(static_cast<std::size_t>(rate) * 2 * 3);
        const std::size_t frames = (*source)->read(all);
        EXPECT_NEAR(static_cast<double>(frames) / rate, 2.0, 0.08);
        int crossings = 0;
        for (std::size_t i = rate; i < static_cast<std::size_t>(rate) * 3; i += 2) // one second in the middle
        {
            crossings += all[i] < 0.0F && all[i + 2] >= 0.0F ? 1 : 0;
        }
        EXPECT_NEAR(crossings, kTone, 3.0);
        EXPECT_NEAR(loudest(all), 0.49, 0.06);
        // A seek lands where it was told to: the same samples as the first time.
        ASSERT_TRUE((*source)->seek(1.0));
        std::vector<float> again(2000);
        ASSERT_EQ((*source)->read(again), 1000U);
        double apart = 0.0;
        for (std::size_t i = 400; i < again.size(); ++i)
        {
            apart = std::max(apart, static_cast<double>(std::abs(again[i] - all[(rate * std::size_t{2}) + i])));
        }
        EXPECT_LT(apart, 0.08);
        ASSERT_TRUE((*source)->seek(30.0));
        EXPECT_EQ((*source)->read(again), 0U);
    }
}

TEST_F(SoundPlayer, PlaysAroundTheTurnWithoutAClickAndStopsSoftly)
{
    const auto file = video(L"turn.mp4", 1.3, kTone);
    ASSERT_FALSE(file.empty());
    const auto clock = std::make_shared<video::PictureClock>();
    {
        audio::SoundPlayer player(parts());
        player.want({{file, 1.0F, clock}}, false);
        std::this_thread::sleep_for(300ms);
        EXPECT_TRUE(m_heard->take().empty()) << "its picture is not there yet";
        clock->set({0.0, Clock::now(), 1.0, 1.3});
        std::this_thread::sleep_for(4s);
        EXPECT_EQ(player.state(), audio::SoundState::Playing);
        player.want({}, false);
        ASSERT_TRUE(until([&] { return player.state() == audio::SoundState::Idle; }));
    }
    const auto samples = m_heard->take();
    EXPECT_GT(samples.size(), 48'000U * 2 * 3);
    EXPECT_NEAR(loudest(samples), 0.49, 0.06);
    EXPECT_LT(steepest(samples), 2.0 * std::numbers::pi * kTone / 48'000.0 * 0.5 * 1.5);
    EXPECT_LT(std::abs(samples.back()), 0.001F);
    // Silent for 10 ms anywhere after it began and before it stopped: a gap.
    std::size_t longest = 0;
    std::size_t now = 0;
    for (std::size_t i = 48'000; i < samples.size() - 96'000; i += 2)
    {
        now = std::abs(samples[i]) < 0.003F ? now + 1 : 0;
        longest = std::max(longest, now);
    }
    EXPECT_LT(longest, 480U);
    EXPECT_EQ(m_heard->opened, 1);
    EXPECT_EQ(m_looks, 0) << "nobody asked it to give way";
}

// What this process has used of the processor, in seconds, and holds of memory, in MB.
std::pair<double, double> spent()
{
    FILETIME made{};
    FILETIME ended{};
    FILETIME kernel{};
    FILETIME user{};
    GetProcessTimes(GetCurrentProcess(), &made, &ended, &kernel, &user);
    const auto seconds = [](const FILETIME& time) {
        return static_cast<double>((static_cast<std::uint64_t>(time.dwHighDateTime) << 32U) | time.dwLowDateTime) *
               1e-7;
    };
    PROCESS_MEMORY_COUNTERS_EX memory{};
    memory.cb = sizeof(memory);
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory));
    return {seconds(kernel) + seconds(user), static_cast<double>(memory.PrivateUsage) / (1024.0 * 1024.0)};
}

TEST_F(SoundPlayer, CostsLittle)
{
    const auto file = video(L"cost.mp4", 20.0, kTone);
    ASSERT_FALSE(file.empty());
    std::this_thread::sleep_for(1s); // the encoder's threads go
    const auto before = spent();
    audio::SoundPlayer player(parts());
    player.want({{file, 1.0F, nullptr}}, true);
    std::this_thread::sleep_for(2s);
    const auto begun = spent();
    std::this_thread::sleep_for(8s);
    const auto later = spent();
    const double processor = (later.first - begun.first) / 8.0 * 100.0;
    player.want({}, true);
    ASSERT_TRUE(until([&] { return player.state() == audio::SoundState::Idle; }));
    std::this_thread::sleep_for(1s);
    const auto quiet = spent();
    std::this_thread::sleep_for(3s);
    const double resting = (spent().first - quiet.first) / 3.0 * 100.0;
    std::cout << "sound: " << processor << "% of one processor, " << later.second - before.second
              << " MB more; asked for nothing: " << resting << "%\n";
    EXPECT_LT(processor, 5.0);
    EXPECT_LT(later.second - before.second, 40.0);
    EXPECT_LT(resting, 1.0);
}

TEST_F(SoundPlayer, GivesWayAndComesBack)
{
    const auto file = video(L"way.mp4", 2.0, kTone);
    ASSERT_FALSE(file.empty());
    audio::SoundPlayer player(parts());
    m_others = true;
    player.want({{file, 1.0F, nullptr}}, true);
    ASSERT_TRUE(until([&] { return player.state() == audio::SoundState::GaveWay; }));
    EXPECT_TRUE(m_heard->take().empty()) << "what played before is not interrupted";
    m_others = false;
    ASSERT_TRUE(until([&] { return player.state() == audio::SoundState::Playing; }, 12s));
    m_others = true;
    ASSERT_TRUE(until([&] { return player.state() == audio::SoundState::GaveWay; }, 6s));
}

TEST_F(SoundPlayer, WithoutAnOutputItWaitsForOne)
{
    const auto file = video(L"none.mp4", 2.0, kTone);
    ASSERT_FALSE(file.empty());
    audio::SoundPlayer player(parts());
    m_heard->there = false;
    player.want({{file, 1.0F, nullptr}}, false);
    ASSERT_TRUE(until([&] { return player.state() == audio::SoundState::NoOutput; }));
    std::this_thread::sleep_for(1500ms);
    EXPECT_EQ(m_heard->opened, 1) << "asked once, not again and again";
    m_heard->there = true;
    m_heard->change();
    ASSERT_TRUE(until([&] { return player.state() == audio::SoundState::Playing; }));
    // Another one is the default now: on through it.
    const int before = m_heard->opened;
    m_heard->change();
    ASSERT_TRUE(until([&] { return m_heard->opened > before; }));
    std::this_thread::sleep_for(300ms);
    EXPECT_EQ(player.state(), audio::SoundState::Playing);
}

TEST_F(SoundPlayer, AVideoWithoutSoundCostsNothing)
{
    const auto file = video(L"mute.mp4", 1.0, 0.0);
    ASSERT_FALSE(file.empty());
    audio::SoundPlayer player(parts());
    player.want({{file, 1.0F, nullptr}}, true);
    std::this_thread::sleep_for(3s);
    EXPECT_EQ(player.state(), audio::SoundState::Idle);
    EXPECT_EQ(m_heard->opened, 0);
    EXPECT_LE(m_looks, 1);
}

TEST(DefaultOutput, AsksWindowsWithoutTrouble)
{
    // With or without a sound card (the test machines have none), and never stuck.
    ASSERT_TRUE(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)));
    {
        const auto output = audio::defaultOutput([] {});
        const bool there = output->open();
        EXPECT_EQ(output->room().has_value(), there);
        if (there)
        {
            EXPECT_GT(*output->room(), 4'800U);
            const std::vector<float> silence(960, 0.0F);
            EXPECT_TRUE(output->write(silence));
            EXPECT_TRUE(output->start());
            EXPECT_GE(output->ahead(), 0.0);
        }
        static_cast<void>(audio::othersPlay());
        RecordProperty("device", there ? "yes" : "no");
    }
    CoUninitialize();
}

} // namespace

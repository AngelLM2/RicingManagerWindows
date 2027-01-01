#pragma once

#include "rmw/audio/Output.hpp"
#include "rmw/base/Error.hpp"
#include "rmw/video/Sound.hpp"

#include <condition_variable>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace rmw::audio
{

// A video that is to be heard.
struct SoundWish
{
    std::filesystem::path file;
    float gain = 1.0F;
    // Where its picture is: the sound keeps to it, and waits while it has none. Null: it plays by itself.
    std::shared_ptr<const video::PictureClock> picture;

    friend bool operator==(const SoundWish&, const SoundWish&) = default;
};

enum class SoundState : std::uint8_t
{
    Idle,     // nothing is to be heard
    Playing,  // it is heard
    GaveWay,  // another app plays
    NoOutput, // this PC has nowhere to play it
};
[[nodiscard]] std::string_view toString(SoundState state) noexcept;

// What the player stands on; the tests put their own.
struct SoundParts
{
    std::function<std::unique_ptr<SoundOutput>(std::function<void()> changed)> output = defaultOutput;
    std::function<Result<std::unique_ptr<video::SoundSource>>(const std::filesystem::path&)> open;
    std::function<bool()> others = othersPlay;
};

// Plays the sound of the videos it is told of, each file once, mixed. Everything happens on a thread of its
// own, which begins with the first wish, sleeps without an end while there is none, and gives the device and
// the decoders back a little after the last. The caller started Media Foundation.
class SoundPlayer
{
public:
    explicit SoundPlayer(SoundParts parts = {});
    ~SoundPlayer(); // fades out first (a few tenths of a second)
    SoundPlayer(const SoundPlayer&) = delete;
    SoundPlayer& operator=(const SoundPlayer&) = delete;
    SoundPlayer(SoundPlayer&&) = delete;
    SoundPlayer& operator=(SoundPlayer&&) = delete;

    // What is heard from now on; what is not in the list fades out. `giveWay`: silent while another app plays.
    void want(std::vector<SoundWish> wishes, bool giveWay);
    [[nodiscard]] SoundState state() const;

private:
    struct Work;
    void run(const std::stop_token& stop);
    void say(SoundState state);

    SoundParts m_parts;
    mutable std::mutex m_mutex;
    std::condition_variable_any m_wake;
    std::vector<SoundWish> m_wishes;
    bool m_giveWay = true;
    bool m_changed = false; // wishes or device, not looked at yet
    bool m_otherDevice = false;
    SoundState m_state = SoundState::Idle;
    std::jthread m_thread; // last: stops first
};

} // namespace rmw::audio

#pragma once

#include "rmw/providers/Windows.hpp"

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace rmw::providers
{

struct MediaState
{
    bool session = false; // something can be controlled
    bool playing = false;
    std::string title;
    std::string artist;
    std::string album;
    std::string app; // the player's app id ("Spotify.exe", a Store app's AppUserModelID)
    // With MediaDetails::Full or Large only:
    std::shared_ptr<const IconPixels> cover; // small; null when the player gives none
    double positionSeconds = 0.0;            // at `at`; it goes on while `playing`
    double lengthSeconds = 0.0;              // 0: the player does not say
    std::chrono::system_clock::time_point at;
    // The player's last word on it, as it gave it (when: the epoch, if it did not say).
    double saidSeconds = 0.0;
    std::chrono::system_clock::time_point saidAt;

    friend bool operator==(const MediaState&, const MediaState&) = default;
};

// `next`, told after `before`: when the player has said nothing new of where the song is (it was only paused,
// or its cover came), it goes on from where it was. Taken as it is, it went back to the last place it had
// said.
[[nodiscard]] MediaState goingOn(const MediaState& before, MediaState next,
                                 std::chrono::system_clock::time_point now);

enum class MediaDetails : std::uint8_t
{
    Words, // what plays, and whether it does
    Full,  // the cover and how far it is, too
    Large, // the same, with a cover for a widget of the desktop
};

// What Windows is playing (what shows in the volume flyout's media controls), through the system
// media transport controls. Every WinRT call goes to another process and may take its time, so
// none runs on the caller's thread: they run on pool threads.
class MediaWatcher
{
public:
    // `changed` runs on a pool thread. It may run once more while the watcher is being destroyed:
    // capture only what outlives it (a shared handle).
    explicit MediaWatcher(std::function<void(const MediaState&)> changed,
                          MediaDetails details = MediaDetails::Words);
    ~MediaWatcher();
    MediaWatcher(const MediaWatcher&) = delete;
    MediaWatcher& operator=(const MediaWatcher&) = delete;
    MediaWatcher(MediaWatcher&&) = delete;
    MediaWatcher& operator=(MediaWatcher&&) = delete;

    void toggle();
    void play();
    void pause();
    void next();
    void previous();

    struct Shared;

private:
    std::shared_ptr<Shared> m_shared;
};

} // namespace rmw::providers

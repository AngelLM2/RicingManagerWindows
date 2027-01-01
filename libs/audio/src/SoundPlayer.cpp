#include "rmw/audio/SoundPlayer.hpp"

#include "rmw/audio/VideoSound.hpp"
#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"

#include <windows.h>

#include <wil/resource.h>

#include <objbase.h>

#include <algorithm>
#include <chrono>
#include <exception>
#include <map>
#include <optional>
#include <set>
#include <utility>

namespace rmw::audio
{
namespace
{

using namespace std::chrono_literals;
using video::Clock;

constexpr auto kFill = 80ms;          // between two looks at the device while something is heard
constexpr auto kLook = 1s;            // at the other apps, while it is heard
constexpr auto kLookAway = 2s;        // and while it gave way to them
constexpr auto kNoPicture = 250ms;    // the picture is not there yet
constexpr auto kDrained = 300ms;      // what was written last was heard by then
constexpr auto kDeviceKept = 5s;      // after the last sound
constexpr auto kDecoderKept = 30s;    // a window over the desktop comes and goes
constexpr auto kNoOutput = 60s;       // Windows says when there is one; this is for when it does not
constexpr auto kLastWords = 700ms;    // at the end: the fade, and what the device still holds

} // namespace

std::string_view toString(SoundState state) noexcept
{
    switch (state)
    {
    case SoundState::Idle:
        return "idle";
    case SoundState::Playing:
        return "playing";
    case SoundState::GaveWay:
        return "another app plays";
    case SoundState::NoOutput:
        return "no output";
    }
    return "idle";
}

SoundPlayer::SoundPlayer(SoundParts parts)
    : m_parts(std::move(parts))
{
    if (!m_parts.open)
    {
        m_parts.open = openVideoSound;
    }
}

SoundPlayer::~SoundPlayer()
{
    m_thread.request_stop();
    m_wake.notify_all();
    if (m_thread.joinable())
    {
        m_thread.join();
    }
}

void SoundPlayer::want(std::vector<SoundWish> wishes, bool giveWay)
{
    {
        const std::scoped_lock lock(m_mutex);
        if (m_wishes == wishes && m_giveWay == giveWay)
        {
            return;
        }
        m_wishes = std::move(wishes);
        m_giveWay = giveWay;
        m_changed = true;
        if (!m_thread.joinable())
        {
            if (m_wishes.empty())
            {
                return;
            }
            m_thread = std::jthread([this](const std::stop_token& stop) {
                try
                {
                    run(stop);
                }
                catch (const std::exception& e)
                {
                    log::warn("sound: {}", e.what());
                    say(SoundState::Idle);
                }
            });
        }
    }
    m_wake.notify_all();
}

SoundState SoundPlayer::state() const
{
    const std::scoped_lock lock(m_mutex);
    return m_state;
}

void SoundPlayer::say(SoundState state)
{
    {
        const std::scoped_lock lock(m_mutex);
        if (std::exchange(m_state, state) == state)
        {
            return;
        }
    }
    log::info("sound: {}", toString(state)); // once for each change
}

void SoundPlayer::run(const std::stop_token& stop)
{
    const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    const auto leave = wil::scope_exit([com] {
        if (com)
        {
            CoUninitialize();
        }
    });

    struct Track
    {
        std::unique_ptr<video::SoundTrack> sound;
        std::shared_ptr<const video::PictureClock> picture;
        Clock::time_point heard;
    };
    std::map<std::filesystem::path, Track> tracks;
    std::set<std::filesystem::path> broken; // files that do not play: said once
    std::unique_ptr<SoundOutput> output;
    bool open = false;
    bool runs = false;
    bool none = false; // this PC has no output now
    Clock::time_point openedAt{};
    Clock::time_point lastHeard = Clock::now();
    Clock::time_point lastLook{};
    std::optional<Clock::time_point> endBy;
    video::GiveWay way;
    std::vector<float> piece;

    const auto closeOutput = [&] {
        if (output)
        {
            output->close();
        }
        open = false;
        runs = false;
    };

    const auto needOutput = [&] {
        if (!output)
        {
            output = m_parts.output([this] {
                {
                    const std::scoped_lock lock(m_mutex);
                    m_otherDevice = true;
                    m_changed = true;
                }
                m_wake.notify_all();
            });
        }
    };

    for (;;)
    {
        std::vector<SoundWish> wishes;
        bool giveWay = false;
        bool otherDevice = false;
        {
            const std::scoped_lock lock(m_mutex);
            wishes = m_wishes;
            giveWay = m_giveWay;
            m_changed = false;
            otherDevice = std::exchange(m_otherDevice, false);
        }
        const auto now = Clock::now();
        const bool ending = stop.stop_requested();
        if (ending)
        {
            wishes.clear();
            endBy = endBy.value_or(now + kLastWords);
        }
        if (otherDevice)
        {
            closeOutput(); // the next one is asked for below
            none = false;
            openedAt = {};
        }

        if (wishes.empty() || !giveWay)
        {
            way.reset();
            lastLook = {};
        }
        else if (lastLook == Clock::time_point{})
        {
            lastLook = now;
            way.begin(m_parts.others());
        }
        else if (!none && now - lastLook >= (way.gave() ? kLookAway : kLook))
        {
            lastLook = now;
            static_cast<void>(way.tell(m_parts.others()));
        }

        // The files that are to be heard, and how loud.
        bool waiting = false; // for a picture
        for (auto& [file, track] : tracks)
        {
            track.sound->setGain(0.0F);
        }
        for (const SoundWish& wish : wishes)
        {
            if (way.gave() || none || broken.contains(wish.file))
            {
                continue;
            }
            if (wish.picture && !wish.picture->get())
            {
                waiting = true;
                continue;
            }
            auto known = tracks.find(wish.file);
            if (known == tracks.end())
            {
                auto source = m_parts.open(wish.file);
                if (!source)
                {
                    broken.insert(wish.file);
                    if (source.error().code() != ErrorCode::Unsupported) // a video without sound is no news
                    {
                        log::warn("sound: {}: {}", utf16To8Lossy(wish.file.filename().native()),
                                  source.error().toString());
                    }
                    continue;
                }
                needOutput();
                known = tracks
                            .emplace(wish.file,
                                     Track{std::make_unique<video::SoundTrack>(std::move(*source), output->rate()),
                                           wish.picture, now})
                            .first;
            }
            known->second.picture = wish.picture;
            known->second.sound->setGain(wish.gain);
        }
        std::erase_if(broken, [&](const auto& file) {
            return std::ranges::find(wishes, file, &SoundWish::file) == wishes.end();
        });
        std::erase_if(tracks, [&](auto& entry) {
            Track& track = entry.second;
            if (track.sound->dead())
            {
                broken.insert(entry.first);
                return true;
            }
            if (!track.sound->silent())
            {
                track.heard = now;
            }
            return none || now - track.heard > kDecoderKept;
        });

        const bool audible =
            std::ranges::any_of(tracks, [](const auto& entry) { return !entry.second.sound->silent(); });
        Clock::duration wait = kFill;
        bool forever = false;
        if (audible)
        {
            lastHeard = now;
            if (!open)
            {
                needOutput();
                // One that opens and goes away at once is as good as none.
                open = now - openedAt > 2s && output->open();
                openedAt = now;
                none = !open;
                if (none)
                {
                    say(SoundState::NoOutput);
                    if (ending)
                    {
                        break;
                    }
                    continue;
                }
            }
            auto room = output->room();
            if (room && *room > 0)
            {
                piece.assign(*room * 2, 0.0F);
                const double ahead = output->ahead();
                const auto heardAt =
                    now + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(ahead));
                for (auto& [file, track] : tracks)
                {
                    const auto picture = track.picture ? track.picture->get() : std::nullopt;
                    if (picture)
                    {
                        track.sound->follow(picture->positionAt(heardAt), picture->duration, picture->speed);
                    }
                    track.sound->mix(piece);
                }
                video::soften(piece);
                if (!output->write(piece))
                {
                    room.reset();
                }
            }
            if (!room || (!runs && !(runs = output->start())))
            {
                closeOutput(); // unplugged: Windows names another one, or none
                continue;
            }
            say(SoundState::Playing);
        }
        else
        {
            // The last of the fade is still in the device.
            if (runs && now - lastHeard > kDrained)
            {
                output->stop();
                runs = false;
            }
            if (output && !none && now - lastHeard > kDeviceKept && !waiting)
            {
                closeOutput();
                output.reset();
            }
            say(none && !wishes.empty() ? SoundState::NoOutput
                : way.gave()            ? SoundState::GaveWay
                                        : SoundState::Idle);
            if (ending && !runs)
            {
                break;
            }
            // Nothing to be heard, or none of it has a sound.
            const bool nothing = std::ranges::all_of(
                wishes, [&](const SoundWish& wish) { return broken.contains(wish.file); });
            wait = runs                          ? Clock::duration(100ms)
                   : waiting                     ? Clock::duration(kNoPicture)
                   : way.gave() && !nothing      ? Clock::duration(kLookAway)
                   : none && !wishes.empty()     ? Clock::duration(kNoOutput)
                   : output                      ? Clock::duration(kDeviceKept)
                                                 : Clock::duration(kDecoderKept);
            forever = nothing && !runs && !none && !output && tracks.empty();
        }
        if (ending)
        {
            if (now >= *endBy)
            {
                break;
            }
            std::this_thread::sleep_for(std::min<Clock::duration>(wait, kFill));
            continue;
        }
        std::unique_lock lock(m_mutex);
        if (forever)
        {
            m_wake.wait(lock, stop, [this] { return m_changed; });
        }
        else if (!m_wake.wait_for(lock, stop, wait, [this] { return m_changed; }) && none)
        {
            none = false; // asked again, quietly
            openedAt = {};
        }
    }
    if (output)
    {
        output->stop();
    }
    say(SoundState::Idle);
}

} // namespace rmw::audio

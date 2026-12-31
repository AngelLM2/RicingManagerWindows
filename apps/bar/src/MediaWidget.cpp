#include "MediaWidget.hpp"

#include "AppFaces.hpp"
#include "Tooltip.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/providers/Media.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <mutex>
#include <string>

// What Windows is playing (providers::MediaWatcher talks to the media service on pool threads).
// Only plain values are handed to the bar's loop.
namespace rmw::barapp
{
namespace
{

using slint::interpreter::Value;

// The cover as it is drawn: its middle square, `side` pixels, with round corners (the renderer does not clip
// a picture to them).
slint::Image coverImage(const providers::IconPixels& cover, int side)
{
    const int square = std::min(cover.width, cover.height);
    providers::IconPixels middle{square, square, {}};
    const int left = (cover.width - square) / 2;
    const int top = (cover.height - square) / 2;
    for (int y = 0; y < square; ++y)
    {
        const auto from =
            cover.rgba.begin() + ((static_cast<std::ptrdiff_t>(top + y) * cover.width) + left) * 4;
        middle.rgba.insert(middle.rgba.end(), from, from + (static_cast<std::ptrdiff_t>(square) * 4));
    }
    middle = providers::shrinkPixels(middle, std::max(side, 8));
    const double radius = middle.width * 0.21; // 6 of 28 px
    const double inner = (middle.width / 2.0) - radius;
    for (int y = 0; y < middle.height; ++y)
    {
        for (int x = 0; x < middle.width; ++x)
        {
            const double dx = std::max(0.0, std::abs(x + 0.5 - (middle.width / 2.0)) - inner);
            const double dy = std::max(0.0, std::abs(y + 0.5 - (middle.height / 2.0)) - inner);
            const double solid = std::clamp(radius + 0.5 - std::hypot(dx, dy), 0.0, 1.0);
            auto& alpha =
                middle.rgba[(((static_cast<std::size_t>(y) * static_cast<std::size_t>(middle.width)) +
                              static_cast<std::size_t>(x)) *
                             4) +
                            3];
            alpha = static_cast<std::uint8_t>(std::lround(alpha * solid));
        }
    }
    return imageFromPixels(middle);
}

class MediaProvider final : public Provider
{
public:
    MediaProvider(const bar::Slot& slot, const Instance& instance)
        : m_prefix(slot.prefix)
        , m_instance(instance)
        , m_owner(std::make_shared<Owner>())
        , m_watcher([owner = m_owner](const providers::MediaState& state) { publish(owner, state); },
                    providers::MediaDetails::Full)
    {
        m_owner->provider = this;
        show({});
        const auto command = [this](void (providers::MediaWatcher::*action)()) {
            return [this, action](std::span<const Value>) {
                (m_watcher.*action)();
                return Value();
            };
        };
        instance->set_callback(m_prefix + "-toggle", command(&providers::MediaWatcher::toggle));
        instance->set_callback(m_prefix + "-next", command(&providers::MediaWatcher::next));
        instance->set_callback(m_prefix + "-previous", command(&providers::MediaWatcher::previous));
        instance->set_callback(m_prefix + "-hover", [this](std::span<const Value> arguments) {
            if (!arguments.empty() && arguments[0].to_bool().value_or(false))
            {
                Tooltip::instance().rest([this] {
                    return m_state.artist.empty() ? m_state.title : m_state.title + "\r\n" + m_state.artist;
                });
            }
            else
            {
                Tooltip::instance().hide();
            }
            return Value();
        });
    }

    ~MediaProvider() override
    {
        Tooltip::instance().hide();
        const std::scoped_lock lock(m_owner->mutex);
        m_owner->provider = nullptr;
    }
    MediaProvider(const MediaProvider&) = delete;
    MediaProvider& operator=(const MediaProvider&) = delete;
    MediaProvider(MediaProvider&&) = delete;
    MediaProvider& operator=(MediaProvider&&) = delete;

private:
    struct Owner
    {
        std::mutex mutex;
        MediaProvider* provider = nullptr; // UI thread only, and only while it lives
    };

    // Hands plain values to the UI thread; Slint objects are touched only there.
    static void publish(const std::shared_ptr<Owner>& owner, const providers::MediaState& state)
    {
        slint::invoke_from_event_loop([owner, state] {
            MediaProvider* provider = nullptr;
            {
                const std::scoped_lock lock(owner->mutex);
                provider = owner->provider;
            }
            if (provider != nullptr)
            {
                provider->show(state);
            }
        });
    }

    void show(const providers::MediaState& state)
    {
        const bool newCover = state.cover != m_state.cover || !m_told;
        if (!state.title.empty() && (state.title != m_state.title || newCover))
        {
            // For the tests; never what plays.
            log::info("media: {} shows a track (cover {}x{}, {:.0f} s long)", m_prefix,
                      state.cover ? state.cover->width : 0, state.cover ? state.cover->height : 0,
                      state.lengthSeconds);
        }
        m_state = state;
        m_told = true;
        if (auto instance = m_instance.lock())
        {
            if (m_state.title.empty())
            {
                m_state.title = m_state.artist; // some players only say who
            }
            if (newCover)
            {
                const slint::Image cover = m_state.cover
                                               ? coverImage(*m_state.cover, AppFaces::coverSideIn(*instance))
                                               : slint::Image();
                (*instance)->set_property(m_prefix + "-cover", Value(cover));
                (*instance)->set_property(m_prefix + "-has-cover", Value(cover.size().width > 0));
            }
            (*instance)->set_property(m_prefix + "-title", Value(slint::SharedString(m_state.title)));
            (*instance)->set_property(m_prefix + "-playing", Value(m_state.playing));
            (*instance)->set_property(m_prefix + "-shown", Value(!m_state.title.empty()));
        }
        showProgress();
        // The line goes on by itself while it plays: players only say where they are now and then.
        if (m_state.playing && m_state.lengthSeconds > 0.0)
        {
            m_timer.start(slint::TimerMode::Repeated, kProgressEvery, [this] { showProgress(); });
        }
        else
        {
            m_timer.stop();
        }
    }

    void showProgress()
    {
        double done = -1.0; // the player does not say how long it is
        if (m_state.lengthSeconds > 0.0)
        {
            double position = m_state.positionSeconds;
            if (m_state.playing)
            {
                const std::chrono::duration<double> since = std::chrono::system_clock::now() - m_state.at;
                position += std::clamp(since.count(), 0.0, m_state.lengthSeconds);
            }
            done = std::clamp(position / m_state.lengthSeconds, 0.0, 1.0);
        }
        if (auto instance = m_instance.lock())
        {
            (*instance)->set_property(m_prefix + "-progress", Value(done));
        }
    }

    static constexpr auto kProgressEvery = std::chrono::seconds(2); // 44 px for a song: a pixel every 5 s

    std::string m_prefix;
    slint::ComponentWeakHandle<slint::interpreter::ComponentInstance> m_instance;
    std::shared_ptr<Owner> m_owner;
    providers::MediaState m_state;
    bool m_told = false;
    slint::Timer m_timer;
    providers::MediaWatcher m_watcher; // last: stops before the rest goes away
};

} // namespace

std::unique_ptr<Provider> makeMediaProvider(const bar::Slot& slot, const Instance& instance)
{
    return std::make_unique<MediaProvider>(slot, instance);
}

} // namespace rmw::barapp

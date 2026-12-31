#include "rmw/providers/Media.hpp"

#include "rmw/base/Log.hpp"

#include <windows.h>

#include <objbase.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>

#include <algorithm>
#include <atomic>
#include <mutex>

namespace rmw::providers
{

using winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSession;
using winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionManager;
using winrt::Windows::Media::Control::GlobalSystemMediaTransportControlsSessionPlaybackStatus;

struct MediaWatcher::Shared
{
    std::mutex mutex;
    bool alive = true;
    std::function<void(const MediaState&)> listener;
    MediaDetails details = MediaDetails::Words;
    std::atomic<std::uint64_t> turns{0}; // refreshes begun
    MediaState last;                     // what was told: a change of the time alone keeps the rest
    GlobalSystemMediaTransportControlsSessionManager manager{nullptr};
    GlobalSystemMediaTransportControlsSession session{nullptr};
    GlobalSystemMediaTransportControlsSessionManager::CurrentSessionChanged_revoker sessionChanged;
    GlobalSystemMediaTransportControlsSessionManager::SessionsChanged_revoker sessionsChanged;
    GlobalSystemMediaTransportControlsSession::MediaPropertiesChanged_revoker propertiesChanged;
    GlobalSystemMediaTransportControlsSession::PlaybackInfoChanged_revoker playbackChanged;
    GlobalSystemMediaTransportControlsSession::TimelinePropertiesChanged_revoker timelineChanged;

    GlobalSystemMediaTransportControlsSession current()
    {
        const std::scoped_lock lock(mutex);
        return session;
    }

    void detach()
    {
        const std::scoped_lock lock(mutex);
        sessionChanged.revoke();
        sessionsChanged.revoke();
        propertiesChanged.revoke();
        playbackChanged.revoke();
        timelineChanged.revoke();
        session = nullptr;
        manager = nullptr;
    }
};

namespace
{

using Shared = MediaWatcher::Shared;

// Runs `work` on a thread-pool thread, in the multithreaded apartment.
void background(std::function<void()> work)
{
    auto task = std::make_unique<std::function<void()>>(std::move(work));
    const BOOL submitted = TrySubmitThreadpoolCallback(
        [](PTP_CALLBACK_INSTANCE, void* context) {
            const std::unique_ptr<std::function<void()>> run(static_cast<std::function<void()>*>(context));
            const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
            try
            {
                (*run)();
            }
            catch (const winrt::hresult_error& e)
            {
                log::warn("media: {:#x}", static_cast<unsigned>(e.code().value));
            }
            catch (const std::exception& e)
            {
                log::warn("media: {}", e.what());
            }
            if (com)
            {
                CoUninitialize();
            }
        },
        task.get(), nullptr);
    if (submitted != FALSE)
    {
        [[maybe_unused]] auto* handedOver = task.release();
    }
}

void publish(const std::shared_ptr<Shared>& shared, MediaState state)
{
    std::function<void(const MediaState&)> listener;
    {
        const std::scoped_lock lock(shared->mutex);
        if (!shared->alive)
        {
            return;
        }
        listener = shared->listener;
        state = goingOn(shared->last, std::move(state), std::chrono::system_clock::now());
        shared->last = state;
    }
    if (listener)
    {
        listener(state);
    }
}

constexpr std::uint32_t kCoverSide = 96;       // drawn at up to 36 logical px
constexpr std::uint32_t kLargeCoverSide = 400; // and on the desktop at up to 180

// The cover, made small. Pool thread; null when there is none or it does not decode.
std::shared_ptr<const IconPixels> coverOf(
    const winrt::Windows::Storage::Streams::IRandomAccessStreamReference& picture, std::uint32_t side)
{
    using namespace winrt::Windows::Graphics::Imaging;
    if (!picture)
    {
        return nullptr;
    }
    try
    {
        const auto stream = picture.OpenReadAsync().get();
        const auto decoder = BitmapDecoder::CreateAsync(stream).get();
        const std::uint32_t width = decoder.PixelWidth();
        const std::uint32_t height = decoder.PixelHeight();
        if (width == 0 || height == 0)
        {
            return nullptr;
        }
        const double scale = std::min(1.0, static_cast<double>(side) / std::min(width, height));
        BitmapTransform transform;
        transform.InterpolationMode(BitmapInterpolationMode::Fant);
        transform.ScaledWidth(std::clamp(static_cast<std::uint32_t>(width * scale), 1U, 4 * side));
        transform.ScaledHeight(std::clamp(static_cast<std::uint32_t>(height * scale), 1U, 4 * side));
        const auto data = decoder
                              .GetPixelDataAsync(BitmapPixelFormat::Rgba8, BitmapAlphaMode::Straight,
                                                 transform, ExifOrientationMode::IgnoreExifOrientation,
                                                 ColorManagementMode::DoNotColorManage)
                              .get()
                              .DetachPixelData();
        auto cover = std::make_shared<IconPixels>();
        cover->width = static_cast<int>(transform.ScaledWidth());
        cover->height = static_cast<int>(transform.ScaledHeight());
        cover->rgba.assign(data.begin(), data.end());
        const std::size_t expected = std::size_t{4} * transform.ScaledWidth() * transform.ScaledHeight();
        return cover->rgba.size() == expected ? cover : nullptr;
    }
    catch (const winrt::hresult_error& e)
    {
        log::info("media: no cover ({:#x})", static_cast<unsigned>(e.code().value));
        return nullptr;
    }
}

void readTimeline(const GlobalSystemMediaTransportControlsSession& session, MediaState& state)
{
    const auto timeline = session.GetTimelineProperties();
    if (!timeline)
    {
        return;
    }
    const auto seconds = [](winrt::Windows::Foundation::TimeSpan span) {
        return std::chrono::duration<double>(span).count();
    };
    state.lengthSeconds = std::max(0.0, seconds(timeline.EndTime()) - seconds(timeline.StartTime()));
    state.positionSeconds = std::max(0.0, seconds(timeline.Position()) - seconds(timeline.StartTime()));
    const auto now = std::chrono::system_clock::now();
    const auto at = winrt::clock::to_sys(timeline.LastUpdatedTime());
    // Some players never say when: as if it were now.
    const bool told = at <= now && now - at <= std::chrono::hours(24);
    state.at = told ? std::chrono::time_point_cast<std::chrono::system_clock::duration>(at) : now;
    state.saidSeconds = state.positionSeconds;
    state.saidAt = told ? state.at : std::chrono::system_clock::time_point{};
}

// Pool thread.
void refresh(const std::shared_ptr<Shared>& shared)
{
    // Tracks skipped fast are read side by side: only the last one that was asked for is told.
    const std::uint64_t turn = ++shared->turns;
    const auto session = shared->current();
    if (!session)
    {
        publish(shared, {});
        return;
    }
    MediaState state;
    state.session = true;
    state.playing = session.GetPlaybackInfo().PlaybackStatus() ==
                    GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
    state.app = winrt::to_string(session.SourceAppUserModelId());
    const auto properties = session.TryGetMediaPropertiesAsync().get();
    state.title = winrt::to_string(properties.Title());
    state.artist = winrt::to_string(properties.Artist());
    state.album = winrt::to_string(properties.AlbumTitle());
    if (shared->details != MediaDetails::Words)
    {
        state.cover = coverOf(properties.Thumbnail(),
                              shared->details == MediaDetails::Large ? kLargeCoverSide : kCoverSide);
        readTimeline(session, state);
    }
    if (shared->turns.load() == turn)
    {
        publish(shared, state);
    }
}

// Pool thread: only the time moved (players say it every few seconds, and at every jump).
void refreshTimeline(const std::shared_ptr<Shared>& shared)
{
    const auto session = shared->current();
    if (!session)
    {
        return;
    }
    MediaState state;
    {
        const std::scoped_lock lock(shared->mutex);
        state = shared->last;
    }
    if (state.session)
    {
        readTimeline(session, state);
        publish(shared, state);
    }
}

// The one Windows would control; where it names none (seen on Windows 10), one that plays, or any.
GlobalSystemMediaTransportControlsSession sessionOf(
    const GlobalSystemMediaTransportControlsSessionManager& manager)
{
    if (auto current = manager.GetCurrentSession())
    {
        return current;
    }
    GlobalSystemMediaTransportControlsSession found{nullptr};
    for (const auto& session : manager.GetSessions())
    {
        const auto info = session.GetPlaybackInfo();
        const bool playing =
            info && info.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
        if (playing)
        {
            return session;
        }
        if (!found)
        {
            found = session;
        }
    }
    return found;
}

// Pool thread: a player opened, closed or took over.
void follow(const std::shared_ptr<Shared>& shared)
{
    {
        const std::scoped_lock lock(shared->mutex);
        if (!shared->alive || !shared->manager)
        {
            return;
        }
        shared->propertiesChanged.revoke();
        shared->playbackChanged.revoke();
        shared->timelineChanged.revoke();
        auto session = sessionOf(shared->manager);
        shared->session = session;
        if (session)
        {
            const auto changed = [weak = std::weak_ptr(shared)](auto&&, auto&&) {
                if (auto alive = weak.lock())
                {
                    refresh(alive);
                }
            };
            shared->propertiesChanged = session.MediaPropertiesChanged(winrt::auto_revoke, changed);
            shared->playbackChanged = session.PlaybackInfoChanged(winrt::auto_revoke, changed);
            if (shared->details != MediaDetails::Words)
            {
                shared->timelineChanged = session.TimelinePropertiesChanged(
                    winrt::auto_revoke, [weak = std::weak_ptr(shared)](auto&&, auto&&) {
                        if (auto alive = weak.lock())
                        {
                            refreshTimeline(alive);
                        }
                    });
            }
        }
    }
    refresh(shared);
}

// Pool thread.
void attach(const std::shared_ptr<Shared>& shared)
{
    auto manager = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
    {
        const std::scoped_lock lock(shared->mutex);
        if (!shared->alive)
        {
            return;
        }
        shared->manager = manager;
        const auto changed = [weak = std::weak_ptr(shared)](auto&&, auto&&) {
            if (auto alive = weak.lock())
            {
                follow(alive);
            }
        };
        shared->sessionChanged = manager.CurrentSessionChanged(winrt::auto_revoke, changed);
        shared->sessionsChanged = manager.SessionsChanged(winrt::auto_revoke, changed);
        log::info("media: listening ({} player(s))", manager.GetSessions().Size());
    }
    follow(shared);
}

template <class Action>
void command(const std::shared_ptr<Shared>& shared, Action action)
{
    background([shared, action] {
        if (auto session = shared->current())
        {
            action(session);
        }
    });
}

} // namespace

MediaWatcher::MediaWatcher(std::function<void(const MediaState&)> changed, MediaDetails details)
    : m_shared(std::make_shared<Shared>())
{
    m_shared->details = details;
    m_shared->listener = std::move(changed);
    background([shared = m_shared] { attach(shared); });
}

MediaWatcher::~MediaWatcher()
{
    {
        const std::scoped_lock lock(m_shared->mutex);
        m_shared->alive = false;
        m_shared->listener = nullptr;
    }
    // Unsubscribing talks to the media service too: not on this thread.
    background([shared = m_shared] { shared->detach(); });
}

void MediaWatcher::toggle()
{
    command(m_shared, [](const auto& session) { session.TryTogglePlayPauseAsync(); });
}

void MediaWatcher::play()
{
    command(m_shared, [](const auto& session) { session.TryPlayAsync(); });
}

void MediaWatcher::pause()
{
    command(m_shared, [](const auto& session) { session.TryPauseAsync(); });
}

void MediaWatcher::next()
{
    command(m_shared, [](const auto& session) { session.TrySkipNextAsync(); });
}

void MediaWatcher::previous()
{
    command(m_shared, [](const auto& session) { session.TrySkipPreviousAsync(); });
}

} // namespace rmw::providers

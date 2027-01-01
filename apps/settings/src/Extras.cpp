// The pages' parts that came with 3.4: the video's sound (Wallpaper) and the graphics card (Settings).
#include "Extras.hpp"

#include "SettingsApp.hpp"

#include "rmw/audio/VideoSound.hpp"
#include "rmw/base/Log.hpp"
#include "rmw/json/Json.hpp"
#include "rmw/platform/GraphicsAdapters.hpp"

#include <windows.h>

#include <mfapi.h>

#include <algorithm>
#include <chrono>
#include <utility>

namespace rmw::settingsapp
{
namespace
{

using namespace std::chrono_literals;
using ipc::Json;

constexpr auto kHearFor = 12s;
constexpr auto kHearLook = 250ms;
constexpr int kFixedChoices = 3; // automatic, saves energy, fastest; then the cards by their names

slint::SharedString shared(const std::string& value)
{
    return {std::string_view(value)};
}

} // namespace

void VideoHearing::play(std::filesystem::path file, float gain)
{
    stop();
    if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE)))
    {
        log::warn("settings: no Media Foundation: the video's sound cannot be heard");
        return;
    }
    m_file = std::move(file);
    m_player = std::make_unique<audio::SoundPlayer>();
    setGain(gain);
}

void VideoHearing::setGain(float gain)
{
    if (m_player)
    {
        m_player->want({{m_file, gain, nullptr}}, false);
    }
}

void VideoHearing::stop()
{
    if (m_player)
    {
        m_player.reset(); // fades out
        MFShutdown();
    }
}

void SettingsApp::bindExtras()
{
    const auto& api = m_ui->global<Api>();
    api.on_video_hear([this] {
        if (m_extras.hearing.on())
        {
            stopHearing();
            return;
        }
        if (m_extras.heard.empty())
        {
            return;
        }
        const auto& api = m_ui->global<Api>();
        stopSound();
        m_extras.hearing.play(m_extras.heard,
                              video::gainOf(static_cast<std::uint32_t>(std::max(api.get_video_volume(), 5))));
        api.set_video_heard(m_extras.hearing.on());
        m_hearingOver.start(slint::TimerMode::Repeated, kHearLook,
                            [this, end = std::chrono::steady_clock::now() + kHearFor] {
                                const bool nowhere = m_extras.hearing.noOutput();
                                if (nowhere)
                                {
                                    refused("no-output");
                                }
                                // Another page, or long enough.
                                if (nowhere || std::chrono::steady_clock::now() >= end ||
                                    m_ui->global<Api>().get_page() != Page::Wallpapers)
                                {
                                    stopHearing();
                                }
                            });
    });
    api.on_video_volume_moved([this](float volume) {
        m_extras.hearing.setGain(video::gainOf(static_cast<std::uint32_t>(std::clamp(volume, 0.0F, 100.0F))));
    });
    api.on_wallpaper_unmute([this] {
        if (m_ui->global<Api>().get_wallpaper_muted())
        {
            call("action.run", Json{{"name", "wallpaper.sound"}, {"params", Json::object()}}, [this](Reply reply) {
                if (!reply)
                {
                    failed(reply.error());
                }
                refreshStatus();
            });
        }
    });
    api.on_graphics_chosen([this](int choice) {
        if (!m_settings || !m_extras.cards)
        {
            return;
        }
        domain::GraphicsSettings wanted;
        if (choice < kFixedChoices)
        {
            wanted.use = static_cast<domain::GraphicsUse>(std::max(choice, 0));
        }
        else
        {
            wanted = domain::namedCard(m_extras.choices, static_cast<std::size_t>(choice - kFixedChoices));
        }
        if (wanted != m_settings->graphics)
        {
            m_settings->graphics = std::move(wanted);
            saveSettings();
            showGraphics(false);
        }
    });
}

void SettingsApp::stopHearing()
{
    m_hearingOver.stop();
    m_extras.hearing.stop();
    m_ui->global<Api>().set_video_heard(false);
}

void SettingsApp::showVideoSound(const domain::Rice& rice)
{
    const auto& api = m_ui->global<Api>();
    std::vector<std::filesystem::path> videos;
    for (const auto& rule : rice.wallpaper ? rice.wallpaper->monitors : std::vector<domain::MonitorWallpaper>())
    {
        if (rule.kind == domain::WallpaperKind::Video && !rule.source.empty())
        {
            videos.push_back(settings::assetPath(m_edit->folder, rule.source));
        }
    }
    const domain::WallpaperPolicy policy = rice.wallpaper ? rice.wallpaper->policy : domain::WallpaperPolicy{};
    api.set_video_sound(!policy.mute.value_or(true));
    api.set_video_volume(static_cast<int>(policy.volume.value_or(video::kDefaultVolume)));
    api.set_video_gives_way(policy.quietForOthers.value_or(true));
    api.set_has_video(!videos.empty());
    if (m_extras.looked && videos == m_extras.videos)
    {
        return;
    }
    stopHearing();
    m_extras.looked = true;
    m_extras.videos = videos;
    m_extras.heard.clear();
    api.set_video_has_sound(-1);
    if (videos.empty())
    {
        return;
    }
    // Opening a video is work: on the worker thread, and the answer counts if they are still the ones shown.
    background(
        [videos]() -> Reply {
            for (std::size_t i = 0; i < videos.size(); ++i)
            {
                const auto sound = audio::videoHasSound(videos[i]);
                if (sound && *sound)
                {
                    return Json(i);
                }
                if (!sound)
                {
                    log::warn("settings: the sound of a video: {}", sound.error().toString());
                }
            }
            return Json(-1);
        },
        [this, videos](Reply reply) {
            if (videos != m_extras.videos || !reply)
            {
                return;
            }
            const auto which = reply->get<std::int64_t>();
            if (which >= 0 && which < static_cast<std::int64_t>(videos.size()))
            {
                m_extras.heard = videos[static_cast<std::size_t>(which)];
            }
            m_ui->global<Api>().set_video_has_sound(which >= 0 ? 1 : 0);
        },
        false);
}

void SettingsApp::keepVideoSound(domain::WallpaperPolicy& policy) const
{
    const auto& api = m_ui->global<Api>();
    const auto volume = static_cast<std::uint32_t>(std::clamp(api.get_video_volume(), 0, 100));
    const bool mute = !api.get_video_sound();
    // What was never said and is as it would be stays unsaid: the file does not change for nothing.
    if (policy.mute || !mute)
    {
        policy.mute = mute;
    }
    if (policy.volume || volume != video::kDefaultVolume)
    {
        policy.volume = volume;
    }
    if (policy.quietForOthers || !api.get_video_gives_way())
    {
        policy.quietForOthers = api.get_video_gives_way();
    }
}

void SettingsApp::refreshGraphics()
{
    if (m_extras.askingCards)
    {
        return;
    }
    m_extras.askingCards = true;
    const auto found = std::make_shared<Result<domain::GraphicsCards>>();
    background(
        [found]() -> Reply {
            *found = platform::graphicsCards();
            return Json();
        },
        [this, found](const Reply&) {
            m_extras.askingCards = false;
            if (!*found)
            {
                log::warn("settings: graphics cards: {}", found->error().toString());
            }
            m_extras.cards = *found ? **found : domain::GraphicsCards{};
            m_extras.choices = domain::usableCards(m_extras.cards->fastest);
            showGraphics(true);
        },
        false);
}

void SettingsApp::showGraphics(bool names)
{
    const auto& api = m_ui->global<Api>();
    const Json live = json::memberOr(m_status, "video", Json::object());
    api.set_wallpaper_muted(json::boolOr(live, "muted", false));
    if (!m_extras.cards || !m_settings)
    {
        return;
    }
    const auto& cards = m_extras.choices;
    const domain::GraphicsSettings& wanted = m_settings->graphics;
    if (names) // not at every look at the core: the list may be open
    {
        const auto& words = m_ui->global<Words>();
        const auto labels = std::make_shared<slint::VectorModel<slint::SharedString>>();
        for (int i = 0; i < kFixedChoices; ++i)
        {
            labels->push_back(words.invoke_graphics(i));
        }
        for (const auto& card : cards)
        {
            labels->push_back(shared(card.name));
        }
        api.set_graphics_labels(labels);
    }
    int shown = static_cast<int>(wanted.use);
    bool gone = false;
    if (wanted.use == domain::GraphicsUse::Card)
    {
        const auto chosen = domain::chooseCard(*m_extras.cards, wanted);
        gone = chosen.gone;
        const auto at = chosen.card ? std::ranges::find(cards, chosen.card->luid, &domain::GraphicsCard::luid)
                                    : cards.end();
        shown = at == cards.end() ? 0 : kFixedChoices + static_cast<int>(at - cards.begin());
    }
    const bool bare = std::ranges::all_of(cards, &domain::GraphicsCard::software);
    api.set_graphics_count(bare ? 0 : static_cast<int>(cards.size()));
    api.set_graphics_only(cards.empty() ? slint::SharedString() : shared(cards.front().name));
    api.set_graphics_choice(shown);
    const bool running = json::boolOr(live, "running", false);
    api.set_graphics_in_use(running ? shared(json::stringOr(live, "adapter", "")) : slint::SharedString());
    api.set_graphics_note(shared(gone                                                     ? "gone"
                                 : running && json::boolOr(live, "instead", false) ? "instead"
                                                                                          : ""));
}

} // namespace rmw::settingsapp

#pragma once

#include "rmw/audio/SoundPlayer.hpp"
#include "rmw/domain/GraphicsCards.hpp"

#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

namespace rmw::settingsapp
{

// The sound of a video, heard from the page that sets it. Nothing of it is loaded until the button is
// pressed, and nothing stays afterwards.
class VideoHearing
{
public:
    VideoHearing() = default;
    ~VideoHearing() { stop(); }
    VideoHearing(const VideoHearing&) = delete;
    VideoHearing& operator=(const VideoHearing&) = delete;
    VideoHearing(VideoHearing&&) = delete;
    VideoHearing& operator=(VideoHearing&&) = delete;

    void play(std::filesystem::path file, float gain);
    void setGain(float gain);
    void stop();
    [[nodiscard]] bool on() const noexcept { return m_player != nullptr; }
    // This PC has nowhere to play it.
    [[nodiscard]] bool noOutput() const { return m_player && m_player->state() == audio::SoundState::NoOutput; }

private:
    std::filesystem::path m_file;
    std::unique_ptr<audio::SoundPlayer> m_player;
};

// What the two pages of 3.4 know: the sound of the look's videos, and the graphics cards.
struct Extras
{
    VideoHearing hearing;
    std::vector<std::filesystem::path> videos; // of the rice being edited, looked into
    std::filesystem::path heard;               // the first of them with a sound
    bool looked = false;
    std::optional<domain::GraphicsCards> cards;
    std::vector<domain::GraphicsCard> choices; // the real ones, in the order of the list
    bool askingCards = false;
};

} // namespace rmw::settingsapp

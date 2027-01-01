#pragma once

#include "rmw/video/Playback.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

// The sound of a video wallpaper without Windows: who is heard, how loud, how it loops and how it
// keeps up with the picture. rmw::audio reads the files and plays what this mixes.
namespace rmw::video
{

// ---- where the picture is ----------------------------------------------------------------------

// The picture was at `position` seconds of the file at `at`, and goes on at `speed`.
struct PictureTime
{
    double position = 0.0;
    Clock::time_point at;
    double speed = 1.0;
    double duration = 0.0; // of the file; 0: unknown

    // Where it is at `when`, past the end counted from the start again.
    [[nodiscard]] double positionAt(Clock::time_point when) const noexcept;
};

// Written by the thread that shows the picture, read by the one that plays the sound.
class PictureClock
{
public:
    void set(const PictureTime& time)
    {
        const std::scoped_lock lock(m_mutex);
        m_time = time;
    }
    void stop()
    {
        const std::scoped_lock lock(m_mutex);
        m_time.reset();
    }
    [[nodiscard]] std::optional<PictureTime> get() const
    {
        const std::scoped_lock lock(m_mutex);
        return m_time;
    }

private:
    mutable std::mutex m_mutex;
    std::optional<PictureTime> m_time;
};

// ---- who is heard --------------------------------------------------------------------------------

// What one monitor shows, as its sound sees it.
struct Sounding
{
    std::string file;     // "" for anything but a video
    bool primary = false; // the main monitor
    bool playing = false; // its picture moves now

    friend bool operator==(const Sounding&, const Sounding&) = default;
};
// The monitors that are heard, one for each video: the main one when it plays it, else the first
// that does.
[[nodiscard]] std::vector<std::size_t> heardMonitors(std::span<const Sounding> monitors);

// Whether the whole PC is one where a wallpaper makes no sound now, whatever its picture does.
// `fullscreen`: on any monitor.
[[nodiscard]] bool silentNow(const SessionState& session, bool fullscreen) noexcept;

// The volume of the page (0..100) as the samples are multiplied by: even steps to the ear.
[[nodiscard]] float gainOf(std::uint32_t volume) noexcept;

// Another app plays: the wallpaper gives way, and comes back once the app has been quiet a while.
// Told at every look at the meters; one short sound (a notice) is not a reason.
class GiveWay
{
public:
    [[nodiscard]] bool tell(bool othersPlay) noexcept;
    // Before the first sound of ours: whoever plays already is not interrupted.
    void begin(bool othersPlay) noexcept
    {
        reset();
        m_gave = othersPlay;
    }
    [[nodiscard]] bool gave() const noexcept { return m_gave; }
    void reset() noexcept { *this = {}; }

private:
    int m_heard = 0; // looks in a row
    int m_quiet = 0;
    bool m_gave = false;
};

// ---- the sound itself ------------------------------------------------------------------------------

// The sound of a file, decoded: stereo, interleaved.
class SoundSource
{
public:
    SoundSource() = default;
    virtual ~SoundSource() = default;
    SoundSource(const SoundSource&) = delete;
    SoundSource& operator=(const SoundSource&) = delete;
    SoundSource(SoundSource&&) = delete;
    SoundSource& operator=(SoundSource&&) = delete;

    [[nodiscard]] virtual double rate() const noexcept = 0; // frames a second
    // Up to stereo.size() / 2 frames; how many. 0: the end.
    virtual std::size_t read(std::span<float> stereo) = 0;
    // The next frame read is the one at `seconds`. False: it cannot.
    virtual bool seek(double seconds) = 0;
};

// The sound without an end: its tail melts into its start, so the turn is neither a click nor a gap.
class EndlessSound
{
public:
    explicit EndlessSound(std::unique_ptr<SoundSource> source);

    [[nodiscard]] double rate() const noexcept { return m_rate; }
    // The picture's length: where it turns, the sound turns too. 0: where the sound ends.
    void setLength(double seconds) noexcept { m_length = seconds; }
    // How far into the file the next turn lands: what the sound was late by.
    void setLate(double seconds) noexcept { m_late = seconds; }
    // False: the file has no sound after all (nothing could be read).
    [[nodiscard]] bool read(std::span<float> stereo);
    void jump(double seconds);
    // Where the next frame read is, in seconds of the file.
    [[nodiscard]] double position() const noexcept;
    [[nodiscard]] std::uint64_t turns() const noexcept { return m_turns; }

private:
    [[nodiscard]] std::size_t ahead() const noexcept { return (m_ahead.size() - m_given) / 2; }
    void fill(std::size_t frames);
    void turn();

    std::unique_ptr<SoundSource> m_source;
    double m_rate;
    double m_length = 0.0;
    double m_late = 0.0;
    // From this frame of m_ahead on, they are the ones from `file` of the file on.
    struct Mark
    {
        std::size_t index = 0;
        std::int64_t file = 0;
    };
    std::vector<Mark> m_marks{Mark{}};
    std::vector<float> m_ahead; // read, not given yet (from m_given on)
    std::size_t m_given = 0;
    std::int64_t m_next = 0;   // the frame of the file the source gives next
    std::vector<float> m_head; // the first of the file, kept: the turn needs them at once
    bool m_headWhole = false;
    bool m_over = false; // the sound ended before the picture: silence until that turns
    bool m_dead = false;
    std::uint64_t m_turns = 0;
};

// One video's sound on its way to the speakers: at the device's rate, at its volume, with soft starts
// and stops, kept together with the picture.
class SoundTrack
{
public:
    SoundTrack(std::unique_ptr<SoundSource> source, double outputRate);

    // 0: it fades out, then costs nothing.
    void setGain(float gain) noexcept { m_wanted = gain; }
    // Where the picture will be when the next frame mixed is heard; none: on its own.
    void follow(std::optional<double> position, double length, double speed) noexcept;
    // Adds itself to `stereo`.
    void mix(std::span<float> stereo);
    [[nodiscard]] bool silent() const noexcept { return m_wanted <= 0.0F && m_gain <= 0.0F; }
    [[nodiscard]] bool dead() const noexcept { return m_dead; }
    // How far the picture was ahead of the sound at the last follow(), in seconds.
    [[nodiscard]] double late() const noexcept { return m_late; }
    [[nodiscard]] double position() const noexcept;
    [[nodiscard]] std::uint64_t turns() const noexcept { return m_sound.turns(); }

private:
    EndlessSound m_sound;
    double m_outputRate;
    float m_wanted = 0.0F;
    float m_gain = 0.0F;
    float m_cut = 1.0F; // goes to 0 and back around a jump
    std::optional<double> m_jumpTo;
    double m_speed = 1.0;
    double m_late = 0.0;
    bool m_started = false;
    bool m_dead = false;
    std::vector<float> m_in; // frames of the file around the one being made
    double m_at = 1.0;       // between m_in's second frame and its third
};

// Several videos at once may be too much: bent, never cut off.
void soften(std::span<float> stereo) noexcept;

} // namespace rmw::video

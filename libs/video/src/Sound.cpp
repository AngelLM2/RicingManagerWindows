#include "rmw/video/Sound.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace rmw::video
{
namespace
{

constexpr double kHead = 0.35;         // seconds of the start kept for the turn
constexpr double kMelt = 0.015;        // the tail and the start together
constexpr double kEdge = 0.06;         // an encoder's silence at either end: not part of the sound
constexpr float kNothing = 0.0005F;    // quieter than this is that silence
constexpr double kMostLate = 0.1;      // further apart than this: a jump
constexpr double kShort = 0.08;        // a sound that ends this little before its picture turns at once
constexpr double kClose = 0.008;       // closer than this: together
constexpr double kBend = 0.005;        // how much faster or slower it catches up
constexpr double kFade = 0.3;          // seconds of a start or a stop
constexpr double kCut = 0.03;          // around a jump
constexpr std::size_t kPiece = 1024;   // frames read at once
constexpr int kLooksHeard = 2;
constexpr int kLooksQuiet = 4;

std::size_t framesOf(double seconds, double rate) noexcept
{
    return static_cast<std::size_t>(std::max(0.0, std::round(seconds * rate)));
}

// Through four frames in a row, `t` of the way from the second to the third.
float between(float a, float b, float c, float d, float t) noexcept
{
    const float slope = 0.5F * (c - a);
    const float e = b - c;
    const float f = slope + e;
    const float g = f + e + (0.5F * (d - b));
    return ((((g * t) - (f + g)) * t + slope) * t) + b;
}

float toward(float value, float target, float step) noexcept
{
    return value < target ? std::min(value + step, target) : std::max(value - step, target);
}

} // namespace

double PictureTime::positionAt(Clock::time_point when) const noexcept
{
    const double now = position + (std::chrono::duration<double>(when - at).count() * speed);
    if (duration <= 0.0)
    {
        return std::max(0.0, now);
    }
    const double turned = std::fmod(now, duration);
    return turned < 0.0 ? turned + duration : turned;
}

std::vector<std::size_t> heardMonitors(std::span<const Sounding> monitors)
{
    std::vector<std::size_t> heard;
    for (std::size_t i = 0; i < monitors.size(); ++i)
    {
        const Sounding& one = monitors[i];
        if (one.file.empty() || !one.playing)
        {
            continue;
        }
        const auto same = std::ranges::find_if(
            heard, [&](std::size_t other) { return monitors[other].file == one.file; });
        if (same == heard.end())
        {
            heard.push_back(i);
        }
        else if (one.primary)
        {
            *same = i;
        }
    }
    return heard;
}

bool silentNow(const SessionState& session, bool fullscreen) noexcept
{
    return fullscreen || session.locked || session.displayOff || session.suspending || session.batterySaver;
}

float gainOf(std::uint32_t volume) noexcept
{
    const float part = static_cast<float>(std::min(volume, 100U)) / 100.0F;
    return part * part;
}

bool GiveWay::tell(bool othersPlay) noexcept
{
    m_heard = othersPlay ? std::min(m_heard + 1, kLooksHeard) : 0;
    m_quiet = othersPlay ? 0 : std::min(m_quiet + 1, kLooksQuiet);
    if (m_heard >= kLooksHeard)
    {
        m_gave = true;
    }
    else if (m_quiet >= kLooksQuiet)
    {
        m_gave = false;
    }
    return m_gave;
}

// ---- EndlessSound ------------------------------------------------------------------------------------

EndlessSound::EndlessSound(std::unique_ptr<SoundSource> source)
    : m_source(std::move(source))
    , m_rate(std::max(1.0, m_source->rate()))
{
}

double EndlessSound::position() const noexcept
{
    const auto after = std::ranges::upper_bound(m_marks, m_given / 2, {}, &Mark::index);
    const Mark mark = after == m_marks.begin() ? Mark{} : *(after - 1);
    return static_cast<double>(mark.file + static_cast<std::int64_t>((m_given / 2) - mark.index)) / m_rate;
}

void EndlessSound::jump(double seconds)
{
    const double to = std::max(0.0, seconds);
    m_ahead.clear();
    m_given = 0;
    m_next = static_cast<std::int64_t>(framesOf(to, m_rate));
    m_marks.assign(1, Mark{0, m_next});
    m_over = false;
    if (!m_source->seek(to))
    {
        m_dead = true;
    }
}

// Reads on until there are `frames` ahead, or the end: then turns.
void EndlessSound::fill(std::size_t frames)
{
    std::vector<float> piece(kPiece * 2);
    int nothing = 0;
    const auto end = m_length > 0.0 ? static_cast<std::int64_t>(framesOf(m_length, m_rate)) : 0;
    while (!m_dead && ahead() < frames)
    {
        std::size_t room = kPiece;
        if (end > 0)
        {
            room = static_cast<std::size_t>(
                std::clamp<std::int64_t>(end - m_next, 0, static_cast<std::int64_t>(kPiece)));
        }
        const std::size_t got = room > 0 ? m_source->read(std::span(piece).first(room * 2)) : 0;
        if (got == 0)
        {
            const std::size_t before = ahead();
            turn();
            nothing = ahead() > before ? 0 : nothing + 1;
            m_dead = m_dead || nothing > 2; // it turns and turns, and there is nothing to play
            continue;
        }
        nothing = 0;
        // The start is kept as it goes by.
        const std::size_t most = framesOf(kHead, m_rate);
        const auto kept = static_cast<std::int64_t>(m_head.size() / 2);
        if (!m_headWhole && m_next == kept)
        {
            const std::size_t take = std::min(got, most - static_cast<std::size_t>(kept));
            m_head.insert(m_head.end(), piece.begin(), piece.begin() + static_cast<std::ptrdiff_t>(take * 2));
            m_headWhole = m_head.size() / 2 >= most;
        }
        m_ahead.insert(m_ahead.end(), piece.begin(), piece.begin() + static_cast<std::ptrdiff_t>(got * 2));
        m_next += static_cast<std::int64_t>(got);
    }
}

void EndlessSound::turn()
{
    const auto quiet = [](const std::vector<float>& of, std::size_t frame) {
        return std::abs(of[frame * 2]) < kNothing && std::abs(of[(frame * 2) + 1]) < kNothing;
    };
    const std::size_t melt = framesOf(kMelt, m_rate);
    const auto end = static_cast<std::int64_t>(framesOf(m_length, m_rate));
    const auto little = m_over ? 0 : static_cast<std::int64_t>(framesOf(kShort, m_rate));
    if (m_length > 0.0 && end - m_next > little)
    {
        // The sound is over well before the picture: it ends softly, and silence goes on to the turn.
        const std::size_t fading = std::exchange(m_over, true) ? 0 : std::min(melt, ahead());
        for (std::size_t i = 0; i < fading; ++i)
        {
            const float left = static_cast<float>(i) / static_cast<float>(fading);
            m_ahead[m_ahead.size() - (i * 2) - 1] *= left;
            m_ahead[m_ahead.size() - (i * 2) - 2] *= left;
        }
        const auto silence = std::min(static_cast<std::size_t>(end - m_next), framesOf(0.5, m_rate));
        m_ahead.insert(m_ahead.end(), silence * 2, 0.0F);
        m_next += static_cast<std::int64_t>(silence);
        return; // a little at a time: the picture may go on for minutes
    }
    ++m_turns;
    if (!m_over)
    {
        for (std::size_t edge = framesOf(kEdge, m_rate); edge > 0 && ahead() > melt; --edge)
        {
            if (!quiet(m_ahead, (m_ahead.size() / 2) - 1))
            {
                break;
            }
            m_ahead.resize(m_ahead.size() - 2);
        }
    }

    if (!m_headWhole && m_next > static_cast<std::int64_t>(m_head.size() / 2))
    {
        // It began in the middle and never saw its start: read now.
        m_head.resize(framesOf(kHead, m_rate) * 2);
        std::size_t have = 0;
        if (m_source->seek(0.0))
        {
            while (have < m_head.size() / 2)
            {
                const std::size_t got = m_source->read(std::span(m_head).subspan(have * 2));
                if (got == 0)
                {
                    break;
                }
                have += got;
            }
        }
        m_head.resize(have * 2);
    }
    m_headWhole = true;
    m_over = false;
    const std::size_t head = m_head.size() / 2;
    std::size_t from = 0;
    while (from < std::min(head / 2, framesOf(kEdge, m_rate)) && quiet(m_head, from))
    {
        ++from;
    }
    from = std::max(from, std::min(framesOf(m_late, m_rate), head / 2));
    m_late = 0.0;

    const std::size_t together = std::min({melt, ahead(), head - from});
    const std::size_t tail = m_ahead.size() - (together * 2);
    m_marks.push_back({tail / 2, static_cast<std::int64_t>(from)});
    for (std::size_t i = 0; i < together; ++i)
    {
        const float in = static_cast<float>(i + 1) / static_cast<float>(together + 1);
        for (std::size_t side = 0; side < 2; ++side)
        {
            float& mixed = m_ahead[tail + (i * 2) + side];
            mixed = (mixed * (1.0F - in)) + (m_head[((from + i) * 2) + side] * in);
        }
    }
    m_ahead.insert(m_ahead.end(), m_head.begin() + static_cast<std::ptrdiff_t>((from + together) * 2),
                   m_head.end());
    m_next = static_cast<std::int64_t>(head);
    if (!m_source->seek(static_cast<double>(head) / m_rate))
    {
        m_dead = true;
    }
}

bool EndlessSound::read(std::span<float> stereo)
{
    const std::size_t frames = stereo.size() / 2;
    // Always enough ahead to melt and to leave out the silence at the end.
    fill(frames + framesOf(kEdge + kMelt, m_rate));
    const std::size_t have = std::min(frames, ahead());
    const auto first = m_ahead.begin() + static_cast<std::ptrdiff_t>(m_given);
    std::copy(first, first + static_cast<std::ptrdiff_t>(have * 2), stereo.begin());
    std::fill(stereo.begin() + static_cast<std::ptrdiff_t>(have * 2), stereo.end(), 0.0F);
    m_given += have * 2;
    if (m_given > m_ahead.size() / 2)
    {
        m_ahead.erase(m_ahead.begin(), m_ahead.begin() + static_cast<std::ptrdiff_t>(m_given));
        for (Mark& mark : m_marks)
        {
            const std::size_t gone = m_given / 2;
            mark = mark.index >= gone ? Mark{mark.index - gone, mark.file}
                                      : Mark{0, mark.file + static_cast<std::int64_t>(gone - mark.index)};
        }
        const auto last = std::ranges::find_if(m_marks, [](const Mark& mark) { return mark.index > 0; });
        m_marks.erase(m_marks.begin(), last - 1); // those that went by, but the one it is in
        m_given = 0;
    }
    return !m_dead || have > 0;
}

// ---- SoundTrack --------------------------------------------------------------------------------------

SoundTrack::SoundTrack(std::unique_ptr<SoundSource> source, double outputRate)
    : m_sound(std::move(source))
    , m_outputRate(std::max(1.0, outputRate))
{
}

double SoundTrack::position() const noexcept
{
    const double unread = (static_cast<double>(m_in.size()) / 2.0) - m_at;
    return m_sound.position() - (m_in.empty() ? 0.0 : unread / m_sound.rate());
}

void SoundTrack::follow(std::optional<double> position, double length, double speed) noexcept
{
    m_speed = std::clamp(speed, 0.25, 4.0);
    m_sound.setLength(length);
    if (!position)
    {
        m_late = 0.0;
        m_sound.setLate(0.0);
        return;
    }
    if (!m_started || silent() || (m_gain <= 0.0F && m_wanted > 0.0F))
    {
        m_jumpTo = position; // nobody hears it yet
        m_cut = 0.0F;
        return;
    }
    double late = *position - this->position();
    if (length > 0.0)
    {
        late = std::remainder(late, length); // across the turn
    }
    m_late = late;
    m_sound.setLate(std::clamp(late, 0.0, kMostLate));
    m_jumpTo = std::abs(late) > kMostLate ? position : std::nullopt;
}

void SoundTrack::mix(std::span<float> stereo)
{
    if (silent() || m_dead)
    {
        return;
    }
    const std::size_t frames = stereo.size() / 2;
    const auto fade = static_cast<float>(1.0 / (kFade * m_outputRate));
    const auto cut = static_cast<float>(1.0 / (kCut * m_outputRate));
    double bend = 0.0;
    if (std::abs(m_late) > kClose)
    {
        bend = std::clamp(m_late, -kBend, kBend);
    }
    const double step = m_sound.rate() / m_outputRate * m_speed * (1.0 + bend);
    for (std::size_t i = 0; i < frames; ++i)
    {
        if (m_jumpTo && m_cut <= 0.0F)
        {
            // What was mixed of this piece already went by.
            m_sound.jump(*m_jumpTo + (static_cast<double>(i) / m_outputRate * m_speed));
            m_jumpTo.reset();
            m_in.clear();
            m_at = 1.0;
            m_late = 0.0;
        }
        const auto whole = static_cast<std::size_t>(m_at);
        if (whole + 3 > m_in.size() / 2)
        {
            // On by a piece: what is left to make, as long as the file has it at this pace.
            const std::size_t gone = std::min(whole - 1, m_in.size() / 2);
            m_in.erase(m_in.begin(), m_in.begin() + static_cast<std::ptrdiff_t>(gone * 2));
            m_at -= static_cast<double>(gone);
            const std::size_t old = m_in.size();
            const auto more = static_cast<std::size_t>(static_cast<double>(frames - i) * step) + 16;
            m_in.resize(old + (std::min<std::size_t>(more, 4096) * 2));
            if (!m_sound.read(std::span(m_in).subspan(old)))
            {
                m_dead = true;
                return;
            }
            m_started = true;
        }
        const auto at = static_cast<std::size_t>(m_at);
        const auto part = static_cast<float>(m_at - static_cast<double>(at));
        m_cut = toward(m_cut, m_jumpTo ? 0.0F : 1.0F, cut);
        m_gain = toward(m_gain, m_wanted, fade);
        for (std::size_t side = 0; side < 2; ++side)
        {
            const float* f = m_in.data() + ((at - 1) * 2) + side;
            stereo[(i * 2) + side] += between(f[0], f[2], f[4], f[6], part) * m_gain * m_cut;
        }
        m_at += step;
        if (silent())
        {
            return;
        }
    }
}

void soften(std::span<float> stereo) noexcept
{
    constexpr float kStraight = 0.85F;
    for (float& value : stereo)
    {
        const float loud = std::abs(value);
        if (loud > kStraight)
        {
            const float over = (loud - kStraight) / (1.0F - kStraight);
            value = std::copysign(kStraight + ((1.0F - kStraight) * std::tanh(over)), value);
        }
    }
}

} // namespace rmw::video

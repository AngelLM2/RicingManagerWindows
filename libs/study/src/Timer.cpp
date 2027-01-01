#include "rmw/study/Timer.hpp"

#include <algorithm>
#include <utility>

namespace rmw::study
{
namespace
{

constexpr Seconds kMinute = 60;
// A focus whose end was missed by more than this was not one: the PC slept, or was off.
constexpr Seconds kMissed = 90;

} // namespace

std::string_view toString(Phase phase) noexcept
{
    switch (phase)
    {
    case Phase::Focus:
        return "focus";
    case Phase::Rest:
        return "rest";
    case Phase::LongRest:
        return "long-rest";
    case Phase::Idle:
        break;
    }
    return "idle";
}

Lengths sane(Lengths lengths) noexcept
{
    lengths.focus = std::clamp(lengths.focus, 1, 180);
    lengths.rest = std::clamp(lengths.rest, 1, 60);
    lengths.longRest = std::clamp(lengths.longRest, 1, 120);
    lengths.rounds = std::clamp(lengths.rounds, 2, 12);
    return lengths;
}

Seconds Timer::whole() const noexcept
{
    switch (m_phase)
    {
    case Phase::Rest:
        return m_lengths.rest * kMinute;
    case Phase::LongRest:
        return m_lengths.longRest * kMinute;
    case Phase::Focus:
    case Phase::Idle:
        break;
    }
    return m_lengths.focus * kMinute;
}

Seconds Timer::left(Seconds now) const noexcept
{
    if (m_phase == Phase::Idle)
    {
        return whole();
    }
    return m_held || m_waits ? m_left : std::clamp<Seconds>(m_ends - now, 0, whole());
}

std::optional<Seconds> Timer::due() const noexcept
{
    return m_phase == Phase::Idle || m_held || m_waits ? std::nullopt : std::optional(m_ends);
}

std::optional<Seconds> Timer::since() const noexcept
{
    return m_phase == Phase::Focus && !m_held && !m_waits ? std::optional(m_since) : std::nullopt;
}

Phase Timer::restAfter() const noexcept
{
    return m_round >= m_lengths.rounds ? Phase::LongRest : Phase::Rest;
}

void Timer::begin(Phase phase, Seconds now, Events& events)
{
    m_phase = phase;
    m_held = false;
    m_waits = false;
    m_ends = now + whole();
    if (phase == Phase::Focus)
    {
        m_since = now;
        events.push_back({Event::Kind::FocusBegan, now, now, m_subject});
    }
    else
    {
        events.push_back({Event::Kind::RestBegan, now, now, m_subject});
    }
}

void Timer::endFocus(Seconds at, Events& events)
{
    if (const auto from = since())
    {
        events.push_back({Event::Kind::FocusEnded, *from, std::max(at, *from), m_subject});
    }
}

Events Timer::focus(const std::string& subject, Seconds now)
{
    Events events = tick(now);
    if (m_phase == Phase::Focus && !m_waits)
    {
        if (subject == m_subject)
        {
            if (m_held)
            {
                Events more = resume(now);
                events.insert(events.end(), more.begin(), more.end());
            }
            return events;
        }
        // Another subject, the same focus: it goes on from where it is.
        const Seconds rest = left(now);
        endFocus(now, events);
        m_subject = subject;
        m_held = false;
        m_ends = now + rest;
        m_since = now;
        events.push_back({Event::Kind::FocusBegan, now, now, m_subject});
        return events;
    }
    if (m_phase == Phase::LongRest)
    {
        m_round = 0;
    }
    m_subject = subject;
    begin(Phase::Focus, now, events);
    return events;
}

Events Timer::pause(Seconds now)
{
    Events events = tick(now);
    if (m_phase == Phase::Idle || m_held || m_waits)
    {
        return events;
    }
    m_left = left(now);
    endFocus(now, events);
    m_held = true;
    return events;
}

Events Timer::resume(Seconds now)
{
    Events events = tick(now);
    if (m_phase == Phase::Idle || (!m_held && !m_waits))
    {
        return events;
    }
    if (m_waits)
    {
        begin(m_phase, now, events);
        return events;
    }
    m_held = false;
    m_ends = now + m_left;
    if (m_phase == Phase::Focus)
    {
        m_since = now;
        events.push_back({Event::Kind::FocusBegan, now, now, m_subject});
    }
    return events;
}

Events Timer::skip(Seconds now)
{
    Events events = tick(now);
    switch (m_phase)
    {
    case Phase::Idle:
        break;
    case Phase::Focus:
        endFocus(now, events);
        // (A focus cut short is no round.)
        begin(Phase::Rest, now, events);
        break;
    case Phase::LongRest:
        m_round = 0;
        [[fallthrough]];
    case Phase::Rest:
        begin(Phase::Focus, now, events);
        break;
    }
    return events;
}

Events Timer::stop(Seconds now)
{
    Events events = tick(now);
    if (m_phase == Phase::Idle)
    {
        return events;
    }
    endFocus(now, events);
    m_phase = Phase::Idle;
    m_held = m_waits = false;
    m_round = 0;
    events.push_back({Event::Kind::Stopped, now, now, m_subject});
    return events;
}

Events Timer::tick(Seconds now)
{
    Events events;
    // (More than one may have gone by: a rest that begins and ends while nobody looks.)
    for (int i = 0; i < 2 * m_lengths.rounds + 2; ++i)
    {
        const auto ends = due();
        if (!ends || now < *ends)
        {
            break;
        }
        const Seconds at = *ends;
        const bool missed = now - at > kMissed;
        if (m_phase == Phase::Focus)
        {
            endFocus(at, events);
            ++m_round;
            events.push_back({Event::Kind::RoundDone, at, at, m_subject});
            const Phase next = restAfter();
            if (m_lengths.restsByItself)
            {
                begin(next, at, events);
            }
            else
            {
                m_phase = next;
                m_waits = true;
                m_left = whole();
            }
        }
        else
        {
            if (m_phase == Phase::LongRest)
            {
                m_round = 0;
            }
            events.push_back({Event::Kind::RestOver, at, at, m_subject});
            // Nobody was there as it ended: the next focus waits for them, whatever they chose.
            if (m_lengths.focusesByItself && !missed)
            {
                begin(Phase::Focus, at, events);
            }
            else
            {
                m_phase = Phase::Focus;
                m_waits = true;
                m_left = whole();
            }
        }
    }
    return events;
}

json::Json Timer::toJson() const
{
    return {{"phase", toString(m_phase)}, {"held", m_held},   {"waits", m_waits}, {"ends", m_ends},
            {"left", m_left},             {"since", m_since}, {"round", m_round}, {"subject", m_subject}};
}

Events Timer::restore(const json::Json& kept, Seconds seen, Seconds now)
{
    if (!kept.is_object())
    {
        return {};
    }
    const std::string phase = json::stringOr(kept, "phase", "idle");
    m_phase = phase == "focus"       ? Phase::Focus
              : phase == "rest"      ? Phase::Rest
              : phase == "long-rest" ? Phase::LongRest
                                     : Phase::Idle;
    m_held = json::boolOr(kept, "held", false);
    m_waits = json::boolOr(kept, "waits", false);
    m_round = static_cast<int>(std::clamp<std::int64_t>(json::intOr(kept, "round", 0), 0, m_lengths.rounds));
    m_subject = json::stringOr(kept, "subject", "");
    m_ends = json::intOr(kept, "ends", 0);
    m_since = json::intOr(kept, "since", 0);
    m_left = std::clamp<Seconds>(json::intOr(kept, "left", 0), 0, whole());
    if (m_phase == Phase::Idle || m_held || m_waits)
    {
        return {};
    }
    // What it says has to make sense: the file may have been written by hand, or the clock moved.
    if (m_ends - now > whole() || m_since > now || (m_phase == Phase::Focus && m_ends - m_since > whole() + kMinute))
    {
        m_phase = Phase::Idle;
        return {};
    }
    if (now - seen <= kMissed)
    {
        return tick(now); // the program was replaced, or started again: it goes on
    }
    // The PC was off meanwhile.
    const Seconds last = std::clamp(seen, m_since, std::max(m_since, now));
    Events events = tick(last);
    Events more = pause(last);
    events.insert(events.end(), more.begin(), more.end());
    return events;
}

} // namespace rmw::study

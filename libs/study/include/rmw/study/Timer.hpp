#pragma once

#include "rmw/json/Json.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// Focus, a rest, focus again: the timer of the studies. It reads no clock: every call says what time it is
// (seconds since 1970, UTC), so that the PC may sleep, its clock may move and a test may run a day in a moment.
namespace rmw::study
{

using Seconds = std::int64_t;

enum class Phase : std::uint8_t
{
    Idle,
    Focus,
    Rest,
    LongRest,
};
[[nodiscard]] std::string_view toString(Phase phase) noexcept; // "idle", "focus", "rest", "long-rest"

// How long each one is, in minutes.
struct Lengths
{
    int focus = 25;
    int rest = 5;
    int longRest = 15;
    int rounds = 4;           // focuses until the long rest
    bool restsByItself = true;   // the rest begins as the focus ends; else it waits for the person
    bool focusesByItself = false; // and the next focus as the rest ends

    friend bool operator==(const Lengths&, const Lengths&) = default;
};
[[nodiscard]] Lengths sane(Lengths lengths) noexcept;

// What happened, for what follows it: the journal, Toggl, Discord, a sound.
struct Event
{
    enum class Kind : std::uint8_t
    {
        FocusBegan,  // a stretch of focus: also after a pause
        FocusEnded,  // from `start` to `end`: a pause, the end of it or the person's stop
        RoundDone,   // a whole focus went by
        RestBegan,
        RestOver,
        Stopped,
    };
    Kind kind = Kind::Stopped;
    Seconds start = 0;
    Seconds end = 0;
    std::string subject;

    friend bool operator==(const Event&, const Event&) = default;
};
using Events = std::vector<Event>;

class Timer
{
public:
    void set(Lengths lengths) noexcept { m_lengths = sane(lengths); }
    [[nodiscard]] const Lengths& lengths() const noexcept { return m_lengths; }

    // A focus on `subject` begins; one that runs on another subject ends here and goes on with the new one.
    [[nodiscard]] Events focus(const std::string& subject, Seconds now);
    [[nodiscard]] Events pause(Seconds now);
    [[nodiscard]] Events resume(Seconds now);
    [[nodiscard]] Events skip(Seconds now); // to what comes next
    [[nodiscard]] Events stop(Seconds now);
    // Time went by (at due(), or whenever): what ended, ended when it was to end, not now.
    [[nodiscard]] Events tick(Seconds now);

    [[nodiscard]] Phase phase() const noexcept { return m_phase; }
    [[nodiscard]] bool held() const noexcept { return m_held; }
    // It waits for the person: a rest or a focus that does not begin by itself.
    [[nodiscard]] bool waits() const noexcept { return m_waits; }
    [[nodiscard]] const std::string& subject() const noexcept { return m_subject; }
    [[nodiscard]] int round() const noexcept { return m_round; } // focuses done since the last long rest
    [[nodiscard]] Seconds left(Seconds now) const noexcept;
    [[nodiscard]] Seconds whole() const noexcept; // how long this phase is
    // When tick() has something to do; nothing while it is held, waits or is idle.
    [[nodiscard]] std::optional<Seconds> due() const noexcept;
    // When the stretch of focus that runs began.
    [[nodiscard]] std::optional<Seconds> since() const noexcept;

    [[nodiscard]] json::Json toJson() const;
    // As it was when the PC was switched off. A focus nobody was there for does not count: it is held at the
    // last moment it is known to have run (`seen`).
    [[nodiscard]] Events restore(const json::Json& kept, Seconds seen, Seconds now);

private:
    void begin(Phase phase, Seconds now, Events& events);
    void endFocus(Seconds at, Events& events);
    [[nodiscard]] Phase restAfter() const noexcept;

    Lengths m_lengths;
    Phase m_phase = Phase::Idle;
    bool m_held = false;
    bool m_waits = false;
    Seconds m_ends = 0;  // while it runs
    Seconds m_left = 0;  // while it is held or waits
    Seconds m_since = 0; // of the stretch of focus that runs
    int m_round = 0;
    std::string m_subject;
};

} // namespace rmw::study

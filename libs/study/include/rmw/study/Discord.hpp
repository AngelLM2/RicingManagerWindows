#pragma once

#include "rmw/json/Json.hpp"
#include "rmw/study/Timer.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// What Discord shows under the person's name: the words they choose, for when they study, when they rest and,
// if they want, for the rest of the day. Discord's program on this PC is asked for it over a pipe of its own
// (https://docs.discord.com/developers/topics/rpc); nothing is signed in to and nothing is read from it.
namespace rmw::study::discord
{

// Discord begins the line with it.
enum class Kind : std::uint8_t
{
    Playing = 0,
    Listening = 2,
    Watching = 3,
    Competing = 5,
};
[[nodiscard]] std::string_view toString(Kind kind) noexcept; // "playing"...
[[nodiscard]] std::optional<Kind> kindFrom(std::string_view name) noexcept;

// One moment of the day, as they want it shown.
struct Card
{
    bool shown = true;
    Kind kind = Kind::Playing;
    std::string name;   // of what is played, heard or seen; empty: the application's own
    std::string first;  // two lines, with {subject}, {today} and {round} in them
    std::string second;
    bool clock = true; // the time that is left, or that went by
    int days = 0;      // ... counted from so many days ago; 0: as it is

    friend bool operator==(const Card&, const Card&) = default;
};

inline constexpr int kMostDays = 9'999;

struct Settings
{
    bool on = false;
    Card focus;
    Card rest;
    Card other{.shown = false}; // neither: what they want to say anyway

    friend bool operator==(const Settings&, const Settings&) = default;
};
[[nodiscard]] Settings defaults(bool portuguese);
[[nodiscard]] json::Json toJson(const Settings& settings);
[[nodiscard]] Settings settingsFrom(const json::Json& kept, const Settings& otherwise);

// What is going on, for the words.
struct Moment
{
    Phase phase = Phase::Idle;
    bool runs = false;    // neither held nor waiting
    std::string subject;  // its name
    Seconds today = 0;    // studied
    int round = 1;
    Seconds began = 0;    // of the phase (or of this session on the PC)
    Seconds ends = 0;
    bool portuguese = false;
};

// What is asked to be shown; nothing: the person's line goes away.
struct Activity
{
    Kind kind = Kind::Playing;
    std::string name; // empty: the application's
    std::string first;
    std::string second;
    Seconds began = 0; // 0: no clock
    Seconds ends = 0;  // 0: it counts up

    friend bool operator==(const Activity&, const Activity&) = default;
};
[[nodiscard]] std::optional<Activity> activityFor(const Settings& settings, const Moment& moment);
// "{subject}" and its like, in either language, by what they are; what is empty takes its dash with it.
[[nodiscard]] std::string filled(std::string_view words, const Moment& moment);

// ---- the pipe

enum class Opcode : std::uint32_t
{
    Handshake = 0,
    Frame = 1,
    Close = 2,
    Ping = 3,
    Pong = 4,
};
[[nodiscard]] std::string packed(Opcode opcode, std::string_view body);
struct Packet
{
    Opcode opcode = Opcode::Frame;
    std::string body;
};
// The first whole packet of `bytes`, taken out of them. An error: this is no Discord.
[[nodiscard]] Result<std::optional<Packet>> unpack(std::string& bytes);

// Letters of an application's number, as Discord's developer page gives it.
[[nodiscard]] bool looksLikeApp(std::string_view id) noexcept;
[[nodiscard]] std::string hello(std::string_view app);
[[nodiscard]] std::string show(const std::optional<Activity>& activity, std::uint32_t process, std::uint64_t number);

// Discord takes few changes at a time: the last one is what counts, a little later.
class Pace
{
public:
    // When it may be sent, if `now` it wants to be.
    [[nodiscard]] Seconds at(Seconds now) const noexcept;
    void sent(Seconds now);

private:
    std::vector<Seconds> m_last;
};

} // namespace rmw::study::discord

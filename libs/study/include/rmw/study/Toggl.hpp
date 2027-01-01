#pragma once

#include "rmw/study/Journal.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// What Toggl Track is asked and what it answers (https://engineering.toggl.com/docs/track/), without the
// internet: the requests as text, and the answers read with care. A free account has few requests an hour, so
// a stretch costs two: one as it begins, one as it ends.
namespace rmw::study::toggl
{

struct Request
{
    std::string method; // "GET", "POST", "PATCH", "PUT"
    std::string path;   // on api.track.toggl.com
    std::string body;
};
inline constexpr std::string_view kHost = "api.track.toggl.com";

// The header that says who asks. The key is a secret: what holds this is wiped by who sends it.
[[nodiscard]] std::string authorization(std::string_view key);
// It looks like one (letters and digits, 32 of them): before anything is asked with it.
[[nodiscard]] bool looksLikeKey(std::string_view key) noexcept;

struct Project
{
    std::int64_t id = 0;
    std::int64_t workspace = 0;
    std::string name;

    friend bool operator==(const Project&, const Project&) = default;
};
struct Account
{
    std::string name;
    std::int64_t workspace = 0;
    std::vector<Project> projects; // the ones in use

    friend bool operator==(const Account&, const Account&) = default;
};

[[nodiscard]] Request who(); // whose key it is, and their projects
[[nodiscard]] Request start(const Account& account, const Stretch& stretch, std::int64_t project);
[[nodiscard]] Request stop(const Account& account, const Stretch& stretch); // with when it ended
[[nodiscard]] Request whole(const Account& account, const Stretch& stretch, std::int64_t project);
[[nodiscard]] Request look(const Stretch& stretch); // the ones of around then, to find one sent without an answer

[[nodiscard]] std::optional<Account> accountFrom(std::string_view body);
[[nodiscard]] std::optional<std::int64_t> entryFrom(std::string_view body);
// The one of look()'s answer that began when this stretch did.
[[nodiscard]] std::optional<std::int64_t> sameIn(std::string_view body, const Stretch& stretch);

enum class Answer : std::uint8_t
{
    Good,
    BadKey,  // the key does not work (any more)
    Full,    // too many requests: later
    Gone,    // what it was about is not there
    Refused, // it will not be taken, now or later
    Trouble, // theirs, or the way there: later
};
[[nodiscard]] Answer read(int status) noexcept; // 0: nobody answered
// How long until another try, after `failures` in a row.
[[nodiscard]] Seconds wait(Answer answer, int failures) noexcept;

// What to ask for the stretch that waits.
enum class Step : std::uint8_t
{
    Start,
    Stop,
    Whole,
    Look,
};
[[nodiscard]] Step stepFor(const Stretch& stretch) noexcept;
// What becomes of it, given the answer (and the entry it says).
struct Next
{
    Sent sent = Sent::Waits;
    std::int64_t entry = 0;
};
[[nodiscard]] Next after(const Stretch& stretch, Step step, Answer answer, std::optional<std::int64_t> entry,
                         bool asked) noexcept; // `asked`: it may have got there

// "2027-01-02T03:04:05Z".
[[nodiscard]] std::string stamp(Seconds at);
[[nodiscard]] std::optional<Seconds> unstamp(std::string_view text) noexcept;

} // namespace rmw::study::toggl

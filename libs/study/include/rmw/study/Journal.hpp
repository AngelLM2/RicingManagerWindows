#pragma once

#include "rmw/domain/Color.hpp"
#include "rmw/study/Timer.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// What was studied, and of what: the person's subjects and every stretch of focus. Kept in <data>\study.json,
// theirs, never in a rice.
namespace rmw::study
{

struct Subject
{
    std::string id; // ours, made when it is added: a name may change
    std::string name;
    domain::Color color{0x7C, 0x6C, 0xF0, 255};
    std::int64_t project = 0; // of Toggl; 0: none

    friend bool operator==(const Subject&, const Subject&) = default;
};

// How a stretch stands with Toggl.
enum class Sent : std::uint8_t
{
    No,      // not connected then, or not to be sent
    Waits,   // to be sent
    Running, // it is being counted there: `entry`
    Ends,    // it ended here, and there not yet
    Unsure,  // it was sent and nobody answered: to be looked for before it is sent again
    Done,
};

struct Stretch
{
    Seconds start = 0;
    Seconds end = 0; // 0: it runs
    std::string subject;
    std::string name; // the subject's, then: it may be gone
    Sent sent = Sent::No;
    std::int64_t entry = 0; // Toggl's

    friend bool operator==(const Stretch&, const Stretch&) = default;
};

struct Share
{
    std::string subject;
    std::string name;
    Seconds seconds = 0;
};

struct Summary
{
    Seconds today = 0;
    Seconds all = 0;               // since the first one, those that are no longer kept one by one too
    std::array<Seconds, 7> week{}; // the last seven days, today the last one
    int streak = 0;                // days in a row up to today (or to yesterday, while today has none)
    std::vector<Share> shares;     // of those seven days, the most first
};

class Journal
{
public:
    [[nodiscard]] const std::vector<Subject>& subjects() const noexcept { return m_subjects; }
    [[nodiscard]] const Subject* subject(std::string_view id) const noexcept;
    // Its id; an empty one when there is no room or the name says nothing. The same name is the same subject.
    std::string add(std::string_view name, std::optional<domain::Color> color = std::nullopt);
    bool rename(std::string_view id, std::string_view name);
    bool paint(std::string_view id, const domain::Color& color);
    bool link(std::string_view id, std::int64_t project);
    bool remove(std::string_view id); // what was studied of it stays

    void began(const Event& event, bool send);
    void ended(const Event& event);
    [[nodiscard]] const std::vector<Stretch>& stretches() const noexcept { return m_stretches; }
    // The next one Toggl has to hear of, the oldest first; its place, for change().
    [[nodiscard]] std::optional<std::size_t> waiting() const noexcept;
    void change(std::size_t place, Sent sent, std::int64_t entry);
    void forgetToggl(); // disconnected: nothing waits any more

    // `offset`: of the local clock, seconds to add to UTC.
    [[nodiscard]] Summary summary(Seconds now, Seconds offset) const;

    [[nodiscard]] json::Json toJson() const;
    // What is not as it should be is left out.
    [[nodiscard]] static Journal fromJson(const json::Json& kept);

private:
    void trim();

    std::vector<Subject> m_subjects;
    std::vector<Stretch> m_stretches; // by when they began
    std::int64_t m_next = 1;
    Seconds m_before = 0; // of the stretches that made room for others
};

// The colors a subject may be given by itself, one after the other.
[[nodiscard]] domain::Color colorOfSubject(std::size_t number) noexcept;
// Without what does not show, and no longer than a name is.
[[nodiscard]] std::string cleanName(std::string_view name);

} // namespace rmw::study

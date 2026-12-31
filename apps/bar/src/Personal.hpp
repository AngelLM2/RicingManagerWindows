#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace rmw::barapp
{

// What the person writes into the desktop's widgets and the island: theirs, not the rice's (a rice is given
// away). Text is UTF-8, a day is "2026-12-31".
struct Habit
{
    std::string name;
    std::vector<std::string> days; // done on
};

struct TaskItem
{
    std::string text;
    bool done = false;
};

struct Countdown
{
    std::string title;
    std::string day;
    std::string since; // when it was written: where its ring starts
};

struct WeatherPlace
{
    std::string name;
    double latitude = 0.0;
    double longitude = 0.0;
};

struct PersonalData
{
    std::vector<Habit> habits;
    std::vector<TaskItem> tasks;
    std::map<int, Countdown> countdowns; // by the widget's number among the countdowns
    std::map<int, std::string> notes;
    std::optional<WeatherPlace> place;
    std::vector<std::string> photos; // files, or folders of them; none: the user's Pictures
    std::string waterDay;
    int water = 0;
    int waterGoal = 8;
    std::vector<std::string> shelf; // files left in the island
    int timerMinutes = 25;
    bool lyrics = false; // the words of what plays may be asked for (Lyrics.hpp)
};

// <data>\widgets.json, read once and written a moment after each change. UI thread.
class Personal
{
public:
    static Personal& instance();
    Personal(const Personal&) = delete;
    Personal& operator=(const Personal&) = delete;
    Personal(Personal&&) = delete;
    Personal& operator=(Personal&&) = delete;

    void open(std::filesystem::path file);
    [[nodiscard]] const PersonalData& data() const noexcept { return m_data; }
    // Changes it, tells whoever shows it, and writes it down.
    void change(const std::function<void(PersonalData&)>& how);
    [[nodiscard]] std::size_t subscribe(std::function<void()> changed);
    void unsubscribe(std::size_t id);
    void save(); // now
    void shutdown();

private:
    Personal() = default;
    ~Personal() = default;

    std::filesystem::path m_file;
    PersonalData m_data;
    std::map<std::size_t, std::function<void()>> m_subscribers;
    std::size_t m_next = 1;
    bool m_waiting = false; // a save is on its way
    bool m_dirty = false;
};

[[nodiscard]] std::string personalToJson(const PersonalData& data);
// What is not as it should be is left out: the file is the user's, and may have been written by hand.
[[nodiscard]] PersonalData personalFromJson(std::string_view text);

} // namespace rmw::barapp

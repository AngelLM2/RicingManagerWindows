#include "Personal.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/json/Json.hpp"
#include "rmw/platform/FileSystem.hpp"

#include <slint.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <span>
#include <string_view>
#include <system_error>

namespace rmw::barapp
{
namespace
{

using json::Json;

constexpr std::uint64_t kMaxBytes = std::uint64_t{1} << 20;
constexpr std::size_t kMaxText = 400;
constexpr std::size_t kMaxNote = 4'000;
constexpr std::size_t kMaxHabits = 24;
constexpr std::size_t kMaxDays = 400;
constexpr std::size_t kMaxTasks = 200;
constexpr std::size_t kMaxFiles = 200;
constexpr auto kSaveDelay = std::chrono::milliseconds(400);

std::string textOr(const Json& object, std::string_view key, std::size_t most = kMaxText)
{
    return std::string(utf8Prefix(json::stringOr(object, key, ""), most));
}

std::vector<std::string> textsOr(const Json& object, std::string_view key, std::size_t count,
                                 std::size_t most = kMaxText)
{
    std::vector<std::string> out;
    const Json list = json::memberOr(object, key, Json::array());
    if (list.is_array())
    {
        for (const auto& entry : list)
        {
            if (entry.is_string() && out.size() < count)
            {
                out.emplace_back(utf8Prefix(entry.get<std::string>(), most));
            }
        }
    }
    return out;
}

template <class Read>
void eachNumbered(const Json& object, Read read)
{
    if (!object.is_object())
    {
        return;
    }
    for (const auto& [key, value] : object.items())
    {
        int number = 0;
        if (std::from_chars(key.data(), key.data() + key.size(), number).ec == std::errc{} && number >= 0 &&
            number < 100)
        {
            read(number, value);
        }
    }
}

} // namespace

std::string personalToJson(const PersonalData& data)
{
    Json habits = Json::array();
    for (const Habit& habit : data.habits)
    {
        habits.push_back({{"name", habit.name}, {"days", habit.days}});
    }
    Json tasks = Json::array();
    for (const TaskItem& task : data.tasks)
    {
        tasks.push_back({{"text", task.text}, {"done", task.done}});
    }
    Json countdowns = Json::object();
    for (const auto& [number, count] : data.countdowns)
    {
        countdowns[std::to_string(number)] = {
            {"title", count.title}, {"day", count.day}, {"since", count.since}};
    }
    Json notes = Json::object();
    for (const auto& [number, note] : data.notes)
    {
        notes[std::to_string(number)] = note;
    }
    Json place;
    if (data.place)
    {
        place = {{"name", data.place->name},
                 {"latitude", data.place->latitude},
                 {"longitude", data.place->longitude}};
    }
    return json::dumpPretty(
        {{"version", 1},
         {"habits", std::move(habits)},
         {"tasks", std::move(tasks)},
         {"countdowns", std::move(countdowns)},
         {"notes", std::move(notes)},
         {"place", std::move(place)},
         {"photos", data.photos},
         {"water", {{"day", data.waterDay}, {"glasses", data.water}, {"goal", data.waterGoal}}},
         {"shelf", data.shelf},
         {"timerMinutes", data.timerMinutes},
         {"lyrics", data.lyrics}});
}

PersonalData personalFromJson(std::string_view text)
{
    PersonalData data;
    const auto parsed = json::parse(text, {.maxBytes = kMaxBytes});
    if (!parsed || !parsed->is_object())
    {
        return data;
    }
    const Json& root = *parsed;
    if (const Json habits = json::memberOr(root, "habits", Json::array()); habits.is_array())
    {
        for (const auto& entry : habits)
        {
            Habit habit{textOr(entry, "name"), textsOr(entry, "days", kMaxDays, 10)};
            if (!habit.name.empty() && data.habits.size() < kMaxHabits)
            {
                data.habits.push_back(std::move(habit));
            }
        }
    }
    if (const Json tasks = json::memberOr(root, "tasks", Json::array()); tasks.is_array())
    {
        for (const auto& entry : tasks)
        {
            TaskItem task{textOr(entry, "text"), json::boolOr(entry, "done", false)};
            if (!task.text.empty() && data.tasks.size() < kMaxTasks)
            {
                data.tasks.push_back(std::move(task));
            }
        }
    }
    eachNumbered(json::memberOr(root, "countdowns", Json()), [&](int number, const Json& entry) {
        data.countdowns[number] = {textOr(entry, "title"), textOr(entry, "day", 10),
                                   textOr(entry, "since", 10)};
    });
    eachNumbered(json::memberOr(root, "notes", Json()), [&](int number, const Json& entry) {
        if (entry.is_string())
        {
            data.notes[number] = std::string(utf8Prefix(entry.get<std::string>(), kMaxNote));
        }
    });
    if (const Json place = json::memberOr(root, "place", Json()); place.is_object())
    {
        const Json latitude = json::memberOr(place, "latitude", Json());
        const Json longitude = json::memberOr(place, "longitude", Json());
        if (latitude.is_number() && longitude.is_number() && std::abs(latitude.get<double>()) <= 90.0 &&
            std::abs(longitude.get<double>()) <= 180.0)
        {
            data.place = WeatherPlace{textOr(place, "name"), latitude.get<double>(), longitude.get<double>()};
        }
    }
    data.photos = textsOr(root, "photos", kMaxFiles, 1'000);
    const Json water = json::memberOr(root, "water", Json::object());
    data.waterDay = textOr(water, "day", 10);
    data.water = static_cast<int>(std::clamp<std::int64_t>(json::intOr(water, "glasses", 0), 0, 99));
    data.waterGoal = static_cast<int>(std::clamp<std::int64_t>(json::intOr(water, "goal", 8), 1, 30));
    data.shelf = textsOr(root, "shelf", kMaxFiles, 1'000);
    data.timerMinutes =
        static_cast<int>(std::clamp<std::int64_t>(json::intOr(root, "timerMinutes", 25), 1, 600));
    data.lyrics = json::boolOr(root, "lyrics", false);
    return data;
}

Personal& Personal::instance()
{
    static Personal personal;
    return personal;
}

void Personal::open(std::filesystem::path file)
{
    m_file = std::move(file);
    auto bytes = platform::readFileLimited(m_file, kMaxBytes);
    if (bytes)
    {
        m_data =
            personalFromJson(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
    }
}

void Personal::change(const std::function<void(PersonalData&)>& how)
{
    how(m_data);
    m_dirty = true;
    if (!m_waiting)
    {
        m_waiting = true;
        slint::Timer::single_shot(kSaveDelay, [this] {
            m_waiting = false;
            save();
        });
    }
    const auto subscribers = m_subscribers; // one may unsubscribe
    for (const auto& [id, changed] : subscribers)
    {
        changed();
    }
}

void Personal::save()
{
    if (!m_dirty || m_file.empty())
    {
        return;
    }
    m_dirty = false;
    const std::string text = personalToJson(m_data);
    if (auto written =
            platform::writeFileAtomic(m_file, std::as_bytes(std::span(text)), platform::Durability::Cached);
        !written)
    {
        log::warn("widgets: cannot keep what was written in them: {}", written.error().toString());
    }
}

std::size_t Personal::subscribe(std::function<void()> changed)
{
    const std::size_t id = m_next++;
    m_subscribers.emplace(id, std::move(changed));
    return id;
}

void Personal::unsubscribe(std::size_t id)
{
    m_subscribers.erase(id);
}

void Personal::shutdown()
{
    m_subscribers.clear();
    save();
}

} // namespace rmw::barapp

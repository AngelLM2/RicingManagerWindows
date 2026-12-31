#include "Weather.hpp"

#include "rmw/base/Utf.hpp"
#include "rmw/json/Json.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace rmw::barapp
{
namespace
{

using json::Json;

double numberOf(const Json& value, double otherwise = 0.0)
{
    return value.is_number() ? value.get<double>() : otherwise;
}

double numberIn(const Json& object, std::string_view key, double otherwise = 0.0)
{
    return numberOf(json::memberOr(object, key, Json()), otherwise);
}

} // namespace

WeatherNow weatherFromJson(std::string_view text)
{
    WeatherNow now;
    const auto parsed = json::parse(text, {.maxBytes = std::size_t{1} << 20});
    if (!parsed || !parsed->is_object())
    {
        return now;
    }
    const Json current = json::memberOr(*parsed, "current", Json());
    if (!json::memberOr(current, "temperature_2m", Json()).is_number())
    {
        return now;
    }
    now.known = true;
    now.degrees = numberIn(current, "temperature_2m");
    now.code = static_cast<int>(numberIn(current, "weather_code"));
    now.day = numberIn(current, "is_day", 1.0) != 0.0;
    const Json daily = json::memberOr(*parsed, "daily", Json());
    const auto first = [&](std::string_view key) {
        const Json list = json::memberOr(daily, key, Json::array());
        return list.is_array() && !list.empty() ? numberOf(list.front(), now.degrees) : now.degrees;
    };
    now.highest = first("temperature_2m_max");
    now.lowest = first("temperature_2m_min");
    const Json hourly = json::memberOr(*parsed, "hourly", Json());
    const Json times = json::memberOr(hourly, "time", Json::array());
    const Json degrees = json::memberOr(hourly, "temperature_2m", Json::array());
    const Json codes = json::memberOr(hourly, "weather_code", Json::array());
    const Json days = json::memberOr(hourly, "is_day", Json::array());
    const std::string at = json::stringOr(current, "time", ""); // "2026-12-31T23:45", the place's own
    if (!times.is_array() || !degrees.is_array() || at.size() < 13)
    {
        return now;
    }
    int skipped = 0;
    for (std::size_t i = 0; i < times.size() && i < degrees.size() && now.hours.size() < 6; ++i)
    {
        const std::string time = times[i].is_string() ? times[i].get<std::string>() : std::string();
        if (time.size() < 13 || time.substr(0, 13) <= at.substr(0, 13) || skipped++ % 3 != 0)
        {
            continue;
        }
        const int hour = ((time[11] - '0') * 10) + (time[12] - '0');
        now.hours.push_back({std::clamp(hour, 0, 23),
                             codes.is_array() && i < codes.size() ? static_cast<int>(numberOf(codes[i])) : 0,
                             numberOf(degrees[i]),
                             !days.is_array() || i >= days.size() || numberOf(days[i], 1.0) != 0.0});
    }
    return now;
}

std::vector<WeatherPlace> placesFromJson(std::string_view text)
{
    std::vector<WeatherPlace> out;
    const auto parsed = json::parse(text, {.maxBytes = std::size_t{1} << 20});
    const Json results =
        parsed && parsed->is_object() ? json::memberOr(*parsed, "results", Json::array()) : Json::array();
    if (!results.is_array())
    {
        return out;
    }
    for (const auto& entry : results)
    {
        const Json latitude = json::memberOr(entry, "latitude", Json());
        const Json longitude = json::memberOr(entry, "longitude", Json());
        std::string name = json::stringOr(entry, "name", "");
        if (name.empty() || !latitude.is_number() || !longitude.is_number() || out.size() >= 5)
        {
            continue;
        }
        for (const char* const more : {"admin1", "country"})
        {
            if (const std::string where = json::stringOr(entry, more, ""); !where.empty() && where != name)
            {
                name += ", " + where;
            }
        }
        out.push_back({std::string(utf8Prefix(name, 120)), latitude.get<double>(), longitude.get<double>()});
    }
    return out;
}

std::string_view weatherIcon(int code, bool day) noexcept
{
    if (code <= 1)
    {
        return day ? "sun" : "moon";
    }
    if (code == 2)
    {
        return day ? "partly" : "cloud";
    }
    if (code == 3)
    {
        return "cloud";
    }
    if (code == 45 || code == 48)
    {
        return "fog";
    }
    if ((code >= 71 && code <= 77) || code == 85 || code == 86)
    {
        return "snow";
    }
    if (code >= 95)
    {
        return "storm";
    }
    return code >= 51 ? "rain" : "cloud";
}

std::string_view weatherWords(int code, bool day, bool portuguese) noexcept
{
    const auto say = [portuguese](std::string_view pt, std::string_view en) { return portuguese ? pt : en; };
    if (code == 0)
    {
        return day ? say("Ensolarado", "Sunny") : say("C\u00E9u limpo", "Clear");
    }
    if (code == 1)
    {
        return say("Quase limpo", "Mostly clear");
    }
    if (code == 2)
    {
        return say("Algumas nuvens", "Partly cloudy");
    }
    if (code == 3)
    {
        return say("Nublado", "Cloudy");
    }
    if (code == 45 || code == 48)
    {
        return say("Neblina", "Fog");
    }
    if (code >= 51 && code <= 57)
    {
        return say("Garoa", "Drizzle");
    }
    if (code == 65 || code == 67 || code == 82)
    {
        return say("Chuva forte", "Heavy rain");
    }
    if ((code >= 71 && code <= 77) || code == 85 || code == 86)
    {
        return say("Neve", "Snow");
    }
    if (code >= 95)
    {
        return say("Trovoada", "Thunderstorm");
    }
    return code >= 61 ? say("Chuva", "Rain") : say("Nublado", "Cloudy");
}

} // namespace rmw::barapp

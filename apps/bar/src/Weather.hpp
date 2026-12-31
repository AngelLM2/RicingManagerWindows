#pragma once

#include "Personal.hpp"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace rmw::barapp
{

// The weather widget's: open-meteo.com, which asks for no account and no key. Nothing goes there but the name
// typed into the search and the place chosen; and nothing at all while no weather widget is on the desktop or
// in the lock screen's picture.
struct WeatherHour
{
    int hour = 0; // 0..23, of the place
    int code = 0; // WMO's
    double degrees = 0.0;
    bool day = true;
};

struct WeatherNow
{
    bool known = false;
    double degrees = 0.0;
    int code = 0;
    bool day = true;
    double highest = 0.0;
    double lowest = 0.0;
    std::vector<WeatherHour> hours; // the next ones, three hours apart
};

[[nodiscard]] WeatherNow weatherFromJson(std::string_view text);
[[nodiscard]] std::vector<WeatherPlace> placesFromJson(std::string_view text);
// A line icon's name, and what a person calls it.
[[nodiscard]] std::string_view weatherIcon(int code, bool day) noexcept;
[[nodiscard]] std::string_view weatherWords(int code, bool day, bool portuguese) noexcept;

// Both ask on a thread of their own and answer on the UI thread; nothing found or no network: empty.
void askWeather(const WeatherPlace& place, bool fahrenheit, std::function<void(WeatherNow)> done);
void searchPlaces(const std::string& name, bool portuguese,
                  std::function<void(std::vector<WeatherPlace>, bool reached)> done);

} // namespace rmw::barapp

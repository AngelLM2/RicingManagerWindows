#include "Http.hpp"
#include "Weather.hpp"

#include <slint.h>

#include <format>
#include <optional>
#include <utility>

namespace rmw::barapp
{

void askWeather(const WeatherPlace& place, bool fahrenheit, std::function<void(WeatherNow)> done)
{
    // Two decimals: a kilometer or so. Where exactly the person lives is nobody's business.
    std::wstring path = std::format(
        L"/v1/forecast?latitude={:.2f}&longitude={:.2f}&current=temperature_2m,weather_code,is_day"
        L"&hourly=temperature_2m,weather_code,is_day&daily=temperature_2m_max,temperature_2m_min"
        L"&forecast_days=2&timezone=auto{}",
        place.latitude, place.longitude, fahrenheit ? L"&temperature_unit=fahrenheit" : L"");
    inBackground("weather", [path = std::move(path), done = std::move(done)]() mutable {
        const auto text = httpsGet(L"api.open-meteo.com", path, "weather");
        slint::invoke_from_event_loop([now = text ? weatherFromJson(*text) : WeatherNow{},
                                       done = std::move(done)]() mutable { done(std::move(now)); });
    });
}

void searchPlaces(const std::string& name, bool portuguese,
                  std::function<void(std::vector<WeatherPlace>, bool)> done)
{
    std::wstring path = L"/v1/search?count=5&format=json&language=" +
                        std::wstring(portuguese ? L"pt" : L"en") + L"&name=" + queryText(name);
    inBackground("weather", [path = std::move(path), done = std::move(done)]() mutable {
        const auto text = httpsGet(L"geocoding-api.open-meteo.com", path, "weather");
        slint::invoke_from_event_loop(
            [places = text ? placesFromJson(*text) : std::vector<WeatherPlace>{}, reached = text.has_value(),
             done = std::move(done)]() mutable { done(std::move(places), reached); });
    });
}

} // namespace rmw::barapp

#include "Weather.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"

#include <windows.h>

#include <wil/resource.h>

#include <slint.h>
#include <winhttp.h>

#include <format>
#include <optional>
#include <system_error>
#include <thread>
#include <utility>

namespace rmw::barapp
{
namespace
{

constexpr std::size_t kMaxAnswer = std::size_t{1} << 20;
constexpr int kTimeoutMs = 12'000;

using Handle = wil::unique_any<HINTERNET, decltype(&WinHttpCloseHandle), WinHttpCloseHandle>;

// A GET over HTTPS; what came, or nothing.
std::optional<std::string> get(const wchar_t* host, const std::wstring& path)
{
    const Handle session(WinHttpOpen(L"RicingManager", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session)
    {
        return std::nullopt;
    }
    WinHttpSetTimeouts(session.get(), kTimeoutMs, kTimeoutMs, kTimeoutMs, kTimeoutMs);
    const Handle connection(WinHttpConnect(session.get(), host, INTERNET_DEFAULT_HTTPS_PORT, 0));
    const Handle request(connection ? WinHttpOpenRequest(connection.get(), L"GET", path.c_str(), nullptr,
                                                         WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                         WINHTTP_FLAG_SECURE)
                                    : nullptr);
    DWORD status = 0;
    DWORD size = sizeof(status);
    if (!request ||
        WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0,
                           0) == FALSE ||
        WinHttpReceiveResponse(request.get(), nullptr) == FALSE ||
        WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX) == FALSE ||
        status != HTTP_STATUS_OK)
    {
        log::info("weather: no answer ({}, {})", status, GetLastError());
        return std::nullopt;
    }
    std::string text;
    for (;;)
    {
        DWORD waiting = 0;
        if (WinHttpQueryDataAvailable(request.get(), &waiting) == FALSE)
        {
            return std::nullopt;
        }
        if (waiting == 0)
        {
            return text;
        }
        if (text.size() + waiting > kMaxAnswer)
        {
            return std::nullopt;
        }
        const std::size_t before = text.size();
        text.resize(before + waiting);
        DWORD read = 0;
        if (WinHttpReadData(request.get(), text.data() + before, waiting, &read) == FALSE)
        {
            return std::nullopt;
        }
        text.resize(before + read);
    }
}

std::wstring escaped(std::string_view text)
{
    std::string out;
    for (const char c : text)
    {
        const auto byte = static_cast<unsigned char>(c);
        if ((byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || (byte >= '0' && byte <= '9'))
        {
            out += c;
        }
        else
        {
            out += std::format("%{:02X}", static_cast<unsigned>(byte));
        }
    }
    return utf8To16Lossy(out);
}

template <class Work>
void inBackground(Work work)
{
    try
    {
        std::thread([work = std::move(work)]() mutable {
            try
            {
                work();
            }
            catch (const std::exception& e)
            {
                log::warn("weather: {}", e.what());
            }
        }).detach();
    }
    catch (const std::system_error& e)
    {
        log::warn("weather: no thread: {}", e.what());
    }
}

} // namespace

void askWeather(const WeatherPlace& place, bool fahrenheit, std::function<void(WeatherNow)> done)
{
    // Two decimals: a kilometer or so. Where exactly the person lives is nobody's business.
    std::wstring path = std::format(
        L"/v1/forecast?latitude={:.2f}&longitude={:.2f}&current=temperature_2m,weather_code,is_day"
        L"&hourly=temperature_2m,weather_code,is_day&daily=temperature_2m_max,temperature_2m_min"
        L"&forecast_days=2&timezone=auto{}",
        place.latitude, place.longitude, fahrenheit ? L"&temperature_unit=fahrenheit" : L"");
    inBackground([path = std::move(path), done = std::move(done)]() mutable {
        const auto text = get(L"api.open-meteo.com", path);
        slint::invoke_from_event_loop([now = text ? weatherFromJson(*text) : WeatherNow{},
                                       done = std::move(done)]() mutable { done(std::move(now)); });
    });
}

void searchPlaces(const std::string& name, bool portuguese,
                  std::function<void(std::vector<WeatherPlace>, bool)> done)
{
    std::wstring path = L"/v1/search?count=5&format=json&language=" +
                        std::wstring(portuguese ? L"pt" : L"en") + L"&name=" + escaped(name);
    inBackground([path = std::move(path), done = std::move(done)]() mutable {
        const auto text = get(L"geocoding-api.open-meteo.com", path);
        slint::invoke_from_event_loop(
            [places = text ? placesFromJson(*text) : std::vector<WeatherPlace>{}, reached = text.has_value(),
             done = std::move(done)]() mutable { done(std::move(places), reached); });
    });
}

} // namespace rmw::barapp

#include "PanelSamples.hpp"

#include "rmw/base/Log.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmw::barapp
{
namespace
{

using namespace providers;
using namespace std::chrono_literals;

constexpr std::string_view kDoor = "janela azul"; // what lets one into the made-up networks

// The card stays as it was left from one opening to the next.
struct Air
{
    std::mutex mutex;
    WifiReading reading;
};
Air& air()
{
    static Air air;
    return air;
}

class SampleWifi final : public WifiPort
{
public:
    explicit SampleWifi(std::function<void()> nudge)
        : m_nudge(std::move(nudge))
    {
    }

    WifiReading read() override
    {
        // The answer of the router comes when it comes.
        if (m_answersAt && std::chrono::steady_clock::now() >= *m_answersAt)
        {
            m_answersAt.reset();
            m_news.push_back(m_answer);
            if (m_answer == WifiNews::Joined)
            {
                const std::scoped_lock lock(air().mutex);
                for (WifiSeen& one : air().reading.seen)
                {
                    one.joined = one.ssid == m_wanted;
                    if (one.joined && one.profile.empty())
                    {
                        one.profile = one.ssid;
                    }
                }
                air().reading.linked = true;
            }
            m_nudge();
        }
        const std::scoped_lock lock(air().mutex);
        return air().reading;
    }
    void scan() override {}
    Answer turn(bool on) override
    {
        const std::scoped_lock lock(air().mutex);
        air().reading.on = on;
        return Answer::Done;
    }
    Answer save(const Secret& profile) override
    {
        m_right = profile.view().find("<sharedKey>") == std::string_view::npos ||
                  profile.view().find(kDoor) != std::string_view::npos;
        return Answer::Done;
    }
    Answer join(const std::string& ssid, const std::string& /*profile*/) override
    {
        m_wanted = ssid;
        m_answer = std::exchange(m_right, true) ? WifiNews::Joined : WifiNews::WrongKey;
        m_answersAt = std::chrono::steady_clock::now() + 1500ms;
        return Answer::Done;
    }
    Answer leave() override
    {
        const std::scoped_lock lock(air().mutex);
        for (WifiSeen& one : air().reading.seen)
        {
            one.joined = false;
        }
        air().reading.linked = false;
        return Answer::Done;
    }
    Answer forget(const std::string& profile) override
    {
        const std::scoped_lock lock(air().mutex);
        for (WifiSeen& one : air().reading.seen)
        {
            if (one.profile == profile)
            {
                one.profile.clear();
                one.joined = false;
            }
        }
        return Answer::Done;
    }
    std::vector<WifiNews> news() override { return std::exchange(m_news, {}); }

private:
    std::function<void()> m_nudge;
    std::vector<WifiNews> m_news;
    std::string m_wanted;
    WifiNews m_answer = WifiNews::Changed;
    std::optional<std::chrono::steady_clock::time_point> m_answersAt;
    bool m_right = true;
};

class SampleRadios final : public RadioPort
{
public:
    std::optional<std::vector<Radio>> read() override { return radios(); }
    bool turn(RadioKind kind, bool on) override
    {
        for (Radio& radio : radios())
        {
            radio.on = radio.kind == kind ? on : radio.on;
        }
        return true;
    }

private:
    static std::vector<Radio>& radios()
    {
        static std::vector<Radio> all = {{RadioKind::Wifi, true}, {RadioKind::Bluetooth, true}};
        return all;
    }
};

class SampleLight final : public BrightnessPort
{
public:
    std::optional<int> read() override { return m_level; }
    bool set(int percent) override
    {
        m_level = percent;
        return true;
    }

private:
    int m_level = 70;
};

} // namespace

std::optional<ControlPanel::Ports> samplePorts()
{
    std::array<wchar_t, 16> value{};
    const DWORD length =
        GetEnvironmentVariableW(L"RMW_TEST_PANELS", value.data(), static_cast<DWORD>(value.size()));
    const std::wstring_view kind(value.data(), length < value.size() ? length : 0);
    if (kind != L"laptop" && kind != L"denied" && kind != L"off")
    {
        return std::nullopt;
    }
    log::warn("control panel: made-up networks, radios, light and battery (RMW_TEST_PANELS)");
    {
        const std::scoped_lock lock(air().mutex);
        air().reading = {
            true,
            kind != L"off",
            false,
            kind == L"denied",
            kind != L"off",
            {{"Casa da Ana", "Casa da Ana", 92, WifiKind::Wpa2, false, kind != L"off"},
             {"Vizinho do 42", "", 80, WifiKind::Wpa3, false, false},
             {"Padaria", "", 55, WifiKind::Open, false, false},
             {"Escrit\u00F3rio", "Escrit\u00F3rio", 48, WifiKind::Wpa2, false, false},
             {"Uma rede com um nome comprido que n\u00E3o cabe", "", 41, WifiKind::Wpa2, false, false},
             {"Empresa", "", 30, WifiKind::Company, false, false},
             {"Biblioteca", "", 22, WifiKind::Open, false, false},
             {"TV da sala", "", 12, WifiKind::Wpa2, false, false}}};
    }
    ControlPanel::Ports ports;
    ports.wifi = [](std::function<void()> nudge) { return std::make_unique<SampleWifi>(std::move(nudge)); };
    ports.radios = [] { return std::make_unique<SampleRadios>(); };
    ports.light = [] { return std::make_unique<SampleLight>(); };
    ports.outputs = &makeOutputPort;
    ports.power = [] { return PowerLook{true, 64, false, false, false, std::chrono::minutes(245)}; };
    return ports;
}

} // namespace rmw::barapp

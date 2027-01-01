#pragma once

#include "rmw/providers/Secret.hpp"

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmw::providers
{

// How a network lets people in.
enum class WifiKind : std::uint8_t
{
    Open,       // anybody
    OpenSecret, // anybody, and nobody reads the air (OWE)
    Wpa,        // a password
    Wpa2,
    Wpa3,
    Company, // a name and a password, a certificate: Windows' own page asks for those
    Other,   // old or unknown: Windows' own page knows
};
[[nodiscard]] constexpr bool asksPassword(WifiKind kind) noexcept
{
    return kind == WifiKind::Wpa || kind == WifiKind::Wpa2 || kind == WifiKind::Wpa3;
}

// A line of Windows' list: the same network may have several.
struct WifiSeen
{
    std::string ssid;    // its bytes, as they come through the air
    std::string profile; // Windows knows it under this name; "": it does not
    int quality = 0;     // 0..100
    WifiKind kind = WifiKind::Other;
    bool tkip = false; // an old WPA's cipher
    bool joined = false;
};

struct WifiNetwork
{
    std::string ssid;
    std::string name; // to be read: valid UTF-8, one line
    std::string profile;
    int bars = 0; // 0 far, 1, 2 near
    WifiKind kind = WifiKind::Other;
    bool tkip = false;
    bool joined = false;

    friend bool operator==(const WifiNetwork&, const WifiNetwork&) = default;
};

inline constexpr std::size_t kMostNetworks = 40;

// A row for each network: the one in use, then the near ones. Rows of the same nearness keep the order of
// their names: with the exact strength they changed places every few seconds.
[[nodiscard]] std::vector<WifiNetwork> arrangeNetworks(const std::vector<WifiSeen>& seen);
// What an SSID's bytes read as.
[[nodiscard]] std::string networkName(std::string_view ssid);
// Whether Windows takes it as a password at all: 8 to 63 plain characters, or the 64 of a key.
[[nodiscard]] bool goodPassword(std::string_view password) noexcept;
// The profile Windows joins it by (WLANProfile's XML). Nothing for a network that asks for more than a
// password.
[[nodiscard]] std::optional<Secret> wifiProfile(const WifiNetwork& network, std::string_view password);

struct WifiReading
{
    bool card = false;    // there is one, and its service runs
    bool on = false;      // its radio
    bool blocked = false; // off by a switch or a key of the PC: not ours to turn on
    bool denied = false;  // Windows keeps the networks to itself: the location is off
    bool linked = false;  // it is on some network (known even when `denied`)
    std::vector<WifiSeen> seen;
};

enum class WifiNews : std::uint8_t
{
    Changed,
    Joined,
    WrongKey,
    Failed,
};

// What is asked of Windows (Wifi.cpp), or of a made-up card (the tests).
class WifiPort
{
public:
    enum class Answer : std::uint8_t
    {
        Done, // or on its way: news() tells
        Refused,
        Failed,
    };

    virtual ~WifiPort() = default;
    WifiPort() = default;
    WifiPort(const WifiPort&) = delete;
    WifiPort& operator=(const WifiPort&) = delete;
    WifiPort(WifiPort&&) = delete;
    WifiPort& operator=(WifiPort&&) = delete;

    [[nodiscard]] virtual WifiReading read() = 0;
    virtual void scan() = 0;
    virtual Answer turn(bool on) = 0;
    virtual Answer save(const Secret& profile) = 0;
    virtual Answer join(const std::string& ssid, const std::string& profile) = 0;
    virtual Answer leave() = 0;
    virtual Answer forget(const std::string& profile) = 0;
    // What happened since it was last asked, in order.
    [[nodiscard]] virtual std::vector<WifiNews> news() = 0;
};
// The PC's first Wi-Fi card. `nudge` is called, on a thread of Windows', when there is news.
[[nodiscard]] std::unique_ptr<WifiPort> makeWifiPort(std::function<void()> nudge);

enum class WifiStep : std::uint8_t
{
    None,
    Joining,
    WrongKey, // ... as far as Windows can tell
    NoAnswer, // it did not let us in, or is too far
    Refused,  // Windows does not let this person change it
};

struct WifiState
{
    bool card = false;
    bool on = false;
    bool blocked = false;
    bool denied = false;
    bool linked = false;
    std::vector<WifiNetwork> networks;
    WifiStep step = WifiStep::None;
    std::string stepOf; // the network (ssid) it is about; "": the card
    unsigned tries = 0; // how many times it was asked to join one: whoever asked knows its own answer

    friend bool operator==(const WifiState&, const WifiState&) = default;
};

// The Wi-Fi as a person uses it, over a WifiPort: for a Workbench.
class WifiBrain
{
public:
    using Clock = std::chrono::steady_clock;

    WifiBrain(std::unique_ptr<WifiPort> port, std::function<void(const WifiState&)> tell,
              std::function<Clock::time_point()> now = &Clock::now);

    [[nodiscard]] std::chrono::milliseconds turn();
    // On its way into a network: a wrong password's profile is not left behind.
    [[nodiscard]] bool busy() const noexcept { return m_until.has_value(); }

    void power(bool on);
    // `password`: of a network that asks for one and is not known, or whose known one is wrong; else empty.
    void join(const std::string& ssid, const Secret& password);
    void leave();
    void forget(const std::string& ssid);

private:
    void hear();
    void end(WifiStep how);
    [[nodiscard]] const WifiNetwork* find(const std::string& ssid) const;

    std::unique_ptr<WifiPort> m_port;
    std::function<void(const WifiState&)> m_tell;
    std::function<Clock::time_point()> m_now;
    WifiState m_state;
    std::optional<WifiState> m_told;
    std::optional<Clock::time_point> m_scanned;
    std::optional<Clock::time_point> m_until; // how long the network it is joining has
    std::string m_made;                       // the profile made for it
};

} // namespace rmw::providers

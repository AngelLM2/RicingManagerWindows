#include "rmw/base/Utf.hpp"
#include "rmw/providers/Wifi.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <utility>

// What is known of Wi-Fi without asking Windows.
namespace rmw::providers
{

using namespace std::chrono_literals;

namespace
{

constexpr auto kLookEvery = 4s;
constexpr auto kScanEvery = 15s; // a scan takes some four seconds, and slows what is being downloaded
constexpr auto kJoinTakes = 25s;
constexpr std::size_t kMostSsid = 32; // bytes, by the standard

int barsOf(int quality) noexcept
{
    constexpr int kNear = 62;
    constexpr int kFair = 34;
    return quality >= kNear ? 2 : quality >= kFair ? 1 : 0;
}

// Text for XML, in a buffer that never grows (there may be a password in it).
void putXml(std::string& out, std::string_view text)
{
    for (const char c : text)
    {
        switch (c)
        {
        case '&':
            out += "&amp;";
            break;
        case '<':
            out += "&lt;";
            break;
        case '>':
            out += "&gt;";
            break;
        case '"':
            out += "&quot;";
            break;
        case '\'':
            out += "&apos;";
            break;
        default:
            out += c;
            break;
        }
    }
}

bool isKey(std::string_view password) noexcept
{
    return password.size() == 64 && std::ranges::all_of(password, [](char c) {
               return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
           });
}

} // namespace

std::string networkName(std::string_view ssid)
{
    std::string name;
    if (isValidUtf8(ssid))
    {
        name = ssid;
    }
    else
    {
        // An old router's own alphabet: what is ASCII of it.
        for (const char c : ssid)
        {
            name += static_cast<unsigned char>(c) < 0x80 ? c : '?';
        }
    }
    for (char& c : name)
    {
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F)
        {
            c = ' ';
        }
    }
    return name.find_first_not_of(' ') == std::string::npos ? std::string() : name;
}

std::vector<WifiNetwork> arrangeNetworks(const std::vector<WifiSeen>& seen)
{
    struct Row
    {
        WifiNetwork network;
        int quality = 0;
    };
    std::vector<Row> rows;
    for (const WifiSeen& one : seen)
    {
        std::string name = networkName(one.ssid);
        if (name.empty() || one.ssid.size() > kMostSsid)
        {
            continue; // one that hides its name
        }
        const auto known =
            std::ranges::find_if(rows, [&](const Row& row) { return row.network.ssid == one.ssid; });
        if (known == rows.end())
        {
            rows.push_back(
                {{one.ssid, std::move(name), one.profile, 0, one.kind, one.tkip, one.joined}, one.quality});
            continue;
        }
        // Windows lists a known network once more for its profile: that line says how it is joined.
        if (!one.profile.empty() && (known->network.profile.empty() || one.joined))
        {
            known->network.profile = one.profile;
            known->network.kind = one.kind;
            known->network.tkip = one.tkip;
        }
        known->network.joined = known->network.joined || one.joined;
        known->quality = std::max(known->quality, one.quality);
    }
    std::vector<WifiNetwork> out;
    for (Row& row : rows)
    {
        row.network.bars = barsOf(row.quality);
        out.push_back(std::move(row.network));
    }
    std::ranges::sort(out, [](const WifiNetwork& a, const WifiNetwork& b) {
        if (a.joined != b.joined)
        {
            return a.joined;
        }
        if (a.bars != b.bars)
        {
            return a.bars > b.bars;
        }
        return std::pair(a.name, a.ssid) < std::pair(b.name, b.ssid);
    });
    if (out.size() > kMostNetworks)
    {
        out.resize(kMostNetworks);
    }
    return out;
}

bool goodPassword(std::string_view password) noexcept
{
    return isKey(password) || (password.size() >= 8 && password.size() <= 63 &&
                               std::ranges::all_of(password, [](char c) { return c >= 0x20 && c < 0x7F; }));
}

std::optional<Secret> wifiProfile(const WifiNetwork& network, std::string_view password)
{
    const bool asks = asksPassword(network.kind);
    if (network.kind == WifiKind::Company || network.kind == WifiKind::Other ||
        (asks && !goodPassword(password)))
    {
        return std::nullopt;
    }
    std::string xml;
    xml.reserve(4096); // longer than it gets: 32 bytes of name and 64 of password, each six when written out
    const std::string name = network.profile.empty() ? network.name : network.profile;
    xml += "<?xml version=\"1.0\"?>\n"
           "<WLANProfile xmlns=\"http://www.microsoft.com/networking/WLAN/profile/v1\"><name>";
    putXml(xml, name.substr(0, 255));
    xml += "</name><SSIDConfig><SSID><hex>";
    for (const char c : network.ssid)
    {
        xml += std::format("{:02X}", static_cast<unsigned>(static_cast<unsigned char>(c)));
    }
    // The name may be another than the bytes say: the bytes alone are the network's.
    xml += "</hex></SSID></SSIDConfig><connectionType>ESS</connectionType><connectionMode>";
    // An open network is joined when somebody says so, never because one of that name is around.
    xml += asks ? "auto" : "manual";
    xml += "</connectionMode><MSM><security><authEncryption><authentication>";
    xml += network.kind == WifiKind::Wpa          ? "WPAPSK"
           : network.kind == WifiKind::Wpa2       ? "WPA2PSK"
           : network.kind == WifiKind::Wpa3       ? "WPA3SAE"
           : network.kind == WifiKind::OpenSecret ? "OWE"
                                                  : "open";
    xml += "</authentication><encryption>";
    xml += network.kind == WifiKind::Open ? "none" : asks && network.tkip ? "TKIP" : "AES";
    xml += "</encryption><useOneX>false</useOneX></authEncryption>";
    if (asks)
    {
        xml += "<sharedKey><keyType>";
        xml += isKey(password) ? "networkKey" : "passPhrase";
        xml += "</keyType><protected>false</protected><keyMaterial>";
        putXml(xml, password);
        xml += "</keyMaterial></sharedKey>";
    }
    xml += "</security></MSM></WLANProfile>";
    return Secret(std::move(xml));
}

// ---- as a person uses it ------------------------------------------------------------------------------

WifiBrain::WifiBrain(std::unique_ptr<WifiPort> port, std::function<void(const WifiState&)> tell,
                     std::function<Clock::time_point()> now)
    : m_port(std::move(port))
    , m_tell(std::move(tell))
    , m_now(std::move(now))
{
}

const WifiNetwork* WifiBrain::find(const std::string& ssid) const
{
    const auto found = std::ranges::find(m_state.networks, ssid, &WifiNetwork::ssid);
    return found == m_state.networks.end() ? nullptr : &*found;
}

std::chrono::milliseconds WifiBrain::turn()
{
    hear();
    const auto now = m_now();
    WifiReading reading = m_port ? m_port->read() : WifiReading{};
    m_state.card = reading.card;
    m_state.on = reading.on;
    m_state.blocked = reading.blocked;
    m_state.denied = reading.denied;
    m_state.linked = reading.linked;
    m_state.networks =
        reading.on && !reading.denied ? arrangeNetworks(reading.seen) : std::vector<WifiNetwork>{};
    if (m_until && now >= *m_until)
    {
        end(WifiStep::NoAnswer);
    }
    if (reading.card && reading.on && !m_until && (!m_scanned || now - *m_scanned >= kScanEvery))
    {
        m_scanned = now;
        m_port->scan(); // what it finds comes as news
    }
    if (!m_told || *m_told != m_state)
    {
        m_told = m_state;
        m_tell(m_state);
    }
    return m_until ? 1000ms : std::chrono::milliseconds(kLookEvery);
}

void WifiBrain::hear()
{
    if (!m_port)
    {
        return;
    }
    for (const WifiNews news : m_port->news())
    {
        if (!m_until)
        {
            continue; // somebody else's doing
        }
        switch (news)
        {
        case WifiNews::Joined:
            end(WifiStep::None);
            break;
        case WifiNews::WrongKey:
            end(WifiStep::WrongKey);
            break;
        case WifiNews::Failed:
            end(WifiStep::NoAnswer);
            break;
        case WifiNews::Changed:
            break;
        }
    }
}

void WifiBrain::end(WifiStep how)
{
    m_until.reset();
    m_state.step = how;
    if (how == WifiStep::None)
    {
        m_state.stepOf.clear();
    }
    else if (!m_made.empty())
    {
        // It never let us in: Windows would go on trying with that password.
        [[maybe_unused]] const auto gone = m_port->forget(m_made);
    }
    m_made.clear();
}

void WifiBrain::power(bool on)
{
    if (!m_port)
    {
        return;
    }
    m_state.stepOf.clear();
    m_state.step = m_port->turn(on) == WifiPort::Answer::Done ? WifiStep::None : WifiStep::Refused;
    m_scanned.reset();
}

void WifiBrain::join(const std::string& ssid, const Secret& password)
{
    if (!m_port)
    {
        return;
    }
    if (m_until)
    {
        end(WifiStep::NoAnswer); // the person thought better of the other one
    }
    ++m_state.tries;
    m_state.stepOf = ssid;
    const WifiNetwork* const network = find(ssid);
    if (network == nullptr)
    {
        m_state.step = WifiStep::NoAnswer; // out of reach since it was shown
        return;
    }
    std::string profile = network->profile;
    if (profile.empty() || !password.empty())
    {
        const auto xml = wifiProfile(*network, password.view());
        if (!xml)
        {
            m_state.step = asksPassword(network->kind) ? WifiStep::WrongKey : WifiStep::NoAnswer;
            return;
        }
        const WifiPort::Answer saved = m_port->save(*xml);
        if (saved != WifiPort::Answer::Done)
        {
            m_state.step = saved == WifiPort::Answer::Refused ? WifiStep::Refused : WifiStep::NoAnswer;
            return;
        }
        if (profile.empty())
        {
            profile = network->name;
            m_made = profile;
        }
    }
    m_until = m_now() + kJoinTakes;
    m_state.step = WifiStep::Joining;
    if (const auto answer = m_port->join(ssid, profile); answer != WifiPort::Answer::Done)
    {
        end(answer == WifiPort::Answer::Refused ? WifiStep::Refused : WifiStep::NoAnswer);
    }
}

void WifiBrain::leave()
{
    if (m_port)
    {
        m_state.step = WifiStep::None;
        m_state.stepOf.clear();
        [[maybe_unused]] const auto left = m_port->leave();
    }
}

void WifiBrain::forget(const std::string& ssid)
{
    const WifiNetwork* const network = find(ssid);
    if (network == nullptr || network->profile.empty() || !m_port)
    {
        return;
    }
    m_state.step = WifiStep::None;
    m_state.stepOf.clear();
    if (m_port->forget(network->profile) == WifiPort::Answer::Refused)
    {
        m_state.step = WifiStep::Refused;
        m_state.stepOf = ssid;
    }
}

} // namespace rmw::providers

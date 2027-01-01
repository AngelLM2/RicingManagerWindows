#include "rmw/providers/Wifi.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"

#include <windows.h>

#include <wil/resource.h>

#include <wlanapi.h>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <mutex>
#include <span>
#include <utility>

// Windows' Native Wifi. Nothing here writes a network's name or its password to the log.
namespace rmw::providers
{
namespace
{

// wlanapi.dll, looked for when it is wanted: a server without "Wireless LAN service" has none, and a bar
// linked to it would not start there.
struct Api
{
    wil::unique_hmodule library;
    decltype(&::WlanOpenHandle) open = nullptr;
    decltype(&::WlanCloseHandle) close = nullptr;
    decltype(&::WlanFreeMemory) free = nullptr;
    decltype(&::WlanEnumInterfaces) interfaces = nullptr;
    decltype(&::WlanQueryInterface) query = nullptr;
    decltype(&::WlanSetInterface) set = nullptr;
    decltype(&::WlanGetAvailableNetworkList) networks = nullptr;
    decltype(&::WlanScan) scan = nullptr;
    decltype(&::WlanConnect) connect = nullptr;
    decltype(&::WlanDisconnect) disconnect = nullptr;
    decltype(&::WlanSetProfile) setProfile = nullptr;
    decltype(&::WlanDeleteProfile) deleteProfile = nullptr;
    decltype(&::WlanRegisterNotification) notify = nullptr;

    bool load()
    {
        library.reset(LoadLibraryExW(L"wlanapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32));
        const auto take = [this](auto& function, const char* name) {
            function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(
                reinterpret_cast<void*>(GetProcAddress(library.get(), name)));
            return function != nullptr;
        };
        return library && take(open, "WlanOpenHandle") && take(close, "WlanCloseHandle") &&
               take(free, "WlanFreeMemory") && take(interfaces, "WlanEnumInterfaces") &&
               take(query, "WlanQueryInterface") && take(set, "WlanSetInterface") &&
               take(networks, "WlanGetAvailableNetworkList") && take(scan, "WlanScan") &&
               take(connect, "WlanConnect") && take(disconnect, "WlanDisconnect") &&
               take(setProfile, "WlanSetProfile") && take(deleteProfile, "WlanDeleteProfile") &&
               take(notify, "WlanRegisterNotification");
    }
};

WifiKind kindOf(DOT11_AUTH_ALGORITHM algorithm, bool secured) noexcept
{
    // By their numbers: older SDKs do not name the last ones.
    constexpr int kWpa3Company192 = 8;
    constexpr int kWpa3Sae = 9;
    constexpr int kOwe = 10;
    constexpr int kWpa3Company = 11;
    switch (static_cast<int>(algorithm))
    {
    case DOT11_AUTH_ALGO_80211_OPEN:
        return secured ? WifiKind::Other : WifiKind::Open; // with a key: WEP, which nobody should use
    case DOT11_AUTH_ALGO_WPA_PSK:
        return WifiKind::Wpa;
    case DOT11_AUTH_ALGO_RSNA_PSK:
        return WifiKind::Wpa2;
    case kWpa3Sae:
        return WifiKind::Wpa3;
    case kOwe:
        return WifiKind::OpenSecret;
    case DOT11_AUTH_ALGO_WPA:
    case DOT11_AUTH_ALGO_RSNA:
    case kWpa3Company192:
    case kWpa3Company:
        return WifiKind::Company;
    default:
        return WifiKind::Other;
    }
}

// Whether that reason is what a wrong password looks like. Windows does not say it in so many words: the
// router goes quiet in the middle of the handshake, or the exchange of keys runs out of time.
bool soundsLikeTheKey(DWORD reason) noexcept
{
    switch (reason)
    {
    case WLAN_REASON_CODE_MSMSEC_PSK_MISMATCH_SUSPECTED:
    case WLAN_REASON_CODE_MSMSEC_AUTH_START_TIMEOUT:
    case WLAN_REASON_CODE_MSMSEC_AUTH_SUCCESS_TIMEOUT:
    case WLAN_REASON_CODE_MSMSEC_KEY_START_TIMEOUT:
    case WLAN_REASON_CODE_MSMSEC_KEY_SUCCESS_TIMEOUT:
    case WLAN_REASON_CODE_MSMSEC_PROFILE_PASSPHRASE_CHAR:
    case WLAN_REASON_CODE_MSMSEC_PROFILE_PSK_LENGTH:
    case WLAN_REASON_CODE_MSM_SECURITY_MISSING:
    case WLAN_REASON_CODE_SECURITY_TIMEOUT:
        return true;
    default:
        return false;
    }
}

WifiPort::Answer answerOf(DWORD error) noexcept
{
    return error == ERROR_SUCCESS         ? WifiPort::Answer::Done
           : error == ERROR_ACCESS_DENIED ? WifiPort::Answer::Refused
                                          : WifiPort::Answer::Failed;
}

class WlanPort final : public WifiPort
{
public:
    explicit WlanPort(std::function<void()> nudge)
        : m_nudge(std::move(nudge))
    {
        DWORD version = 0;
        constexpr DWORD kVista = 2;
        if (!m_api.load() || m_api.open(kVista, nullptr, &version, &m_client) != ERROR_SUCCESS)
        {
            m_client = nullptr; // no such service here, or it is off
            return;
        }
        m_api.notify(m_client, WLAN_NOTIFICATION_SOURCE_ACM | WLAN_NOTIFICATION_SOURCE_MSM, TRUE, &heard,
                     this, nullptr, nullptr);
    }
    ~WlanPort() override
    {
        if (m_client != nullptr)
        {
            // Waits for the one being told now: after it nobody calls heard().
            m_api.notify(m_client, WLAN_NOTIFICATION_SOURCE_NONE, TRUE, nullptr, nullptr, nullptr, nullptr);
            m_api.close(m_client, nullptr);
        }
    }
    WlanPort(const WlanPort&) = delete;
    WlanPort& operator=(const WlanPort&) = delete;
    WlanPort(WlanPort&&) = delete;
    WlanPort& operator=(WlanPort&&) = delete;

    WifiReading read() override
    {
        WifiReading reading;
        if (!findCard(reading))
        {
            return reading;
        }
        readRadio(reading);
        if (!reading.on)
        {
            return reading;
        }
        WLAN_AVAILABLE_NETWORK_LIST* list = nullptr;
        const DWORD error = m_api.networks(m_client, &m_card, 0, nullptr, &list);
        const auto done = wil::scope_exit([&] { freed(list); });
        // Windows 11 keeps the names of the networks around for apps that may know where the PC is.
        reading.denied = error == ERROR_ACCESS_DENIED;
        if (error != ERROR_SUCCESS || list == nullptr)
        {
            return reading;
        }
        constexpr DWORD kMost = 512;
        for (const auto& network : std::span(&list->Network[0], std::min(list->dwNumberOfItems, kMost)))
        {
            WifiSeen seen;
            const auto length = std::min<std::size_t>(network.dot11Ssid.uSSIDLength, DOT11_SSID_MAX_LENGTH);
            seen.ssid.assign(reinterpret_cast<const char*>(&network.dot11Ssid.ucSSID[0]), length);
            if ((network.dwFlags & WLAN_AVAILABLE_NETWORK_HAS_PROFILE) != 0)
            {
                seen.profile = utf16To8Lossy(&network.strProfileName[0]);
            }
            seen.quality = static_cast<int>(std::min<WLAN_SIGNAL_QUALITY>(network.wlanSignalQuality, 100));
            seen.kind = kindOf(network.dot11DefaultAuthAlgorithm, network.bSecurityEnabled != FALSE);
            seen.tkip = network.dot11DefaultCipherAlgorithm == DOT11_CIPHER_ALGO_TKIP;
            seen.joined = (network.dwFlags & WLAN_AVAILABLE_NETWORK_CONNECTED) != 0;
            reading.seen.push_back(std::move(seen));
        }
        return reading;
    }

    void scan() override
    {
        if (m_hasCard)
        {
            m_api.scan(m_client, &m_card, nullptr, nullptr, nullptr);
        }
    }

    Answer turn(bool on) override
    {
        WLAN_RADIO_STATE* radio = nullptr;
        DWORD size = 0;
        if (!m_hasCard)
        {
            return Answer::Failed;
        }
        const DWORD error = m_api.query(m_client, &m_card, wlan_intf_opcode_radio_state, nullptr, &size,
                                        reinterpret_cast<void**>(&radio), nullptr);
        const auto done = wil::scope_exit([&] { freed(radio); });
        if (error != ERROR_SUCCESS || radio == nullptr)
        {
            return answerOf(error == ERROR_SUCCESS ? ERROR_GEN_FAILURE : error);
        }
        Answer answer = Answer::Done;
        for (const auto& each : phys(*radio))
        {
            WLAN_PHY_RADIO_STATE wanted{};
            wanted.dwPhyIndex = each.dwPhyIndex;
            wanted.dot11SoftwareRadioState = on ? dot11_radio_state_on : dot11_radio_state_off;
            const Answer one = answerOf(
                m_api.set(m_client, &m_card, wlan_intf_opcode_radio_state, sizeof(wanted), &wanted, nullptr));
            answer = one == Answer::Done ? answer : one;
        }
        return answer;
    }

    Answer save(const Secret& profile) override
    {
        if (!m_hasCard)
        {
            return Answer::Failed;
        }
        auto converted = utf8To16(profile.view());
        if (!converted)
        {
            return Answer::Failed;
        }
        const WideSecret xml(std::move(*converted));
        DWORD reason = 0;
        // For everybody who uses this PC, as Windows' own flyout does; for this person where only an
        // administrator may do that.
        DWORD error = m_api.setProfile(m_client, &m_card, 0, xml.c_str(), nullptr, TRUE, nullptr, &reason);
        if (error == ERROR_ACCESS_DENIED)
        {
            error = m_api.setProfile(m_client, &m_card, WLAN_PROFILE_USER, xml.c_str(), nullptr, TRUE,
                                     nullptr, &reason);
        }
        if (error != ERROR_SUCCESS)
        {
            log::warn("wi-fi: Windows did not take the profile ({}, reason {:#x})", error, reason);
        }
        return answerOf(error);
    }

    Answer join(const std::string& ssid, const std::string& profile) override
    {
        if (!m_hasCard || ssid.empty() || ssid.size() > DOT11_SSID_MAX_LENGTH)
        {
            return Answer::Failed;
        }
        const std::wstring name = utf8To16Lossy(profile);
        DOT11_SSID wanted{};
        wanted.uSSIDLength = static_cast<ULONG>(ssid.size());
        std::memcpy(&wanted.ucSSID[0], ssid.data(), ssid.size());
        WLAN_CONNECTION_PARAMETERS how{};
        how.wlanConnectionMode = wlan_connection_mode_profile;
        how.strProfile = name.c_str();
        how.pDot11Ssid = &wanted;
        how.dot11BssType = dot11_BSS_type_infrastructure;
        {
            const std::scoped_lock lock(m_mutex);
            m_news.clear(); // of before
        }
        const DWORD error = m_api.connect(m_client, &m_card, &how, nullptr);
        if (error != ERROR_SUCCESS)
        {
            log::warn("wi-fi: Windows did not start to connect ({})", error);
        }
        return answerOf(error);
    }

    Answer leave() override
    {
        return m_hasCard ? answerOf(m_api.disconnect(m_client, &m_card, nullptr)) : Answer::Failed;
    }

    Answer forget(const std::string& profile) override
    {
        return m_hasCard
                   ? answerOf(m_api.deleteProfile(m_client, &m_card, utf8To16Lossy(profile).c_str(), nullptr))
                   : Answer::Failed;
    }

    std::vector<WifiNews> news() override
    {
        const std::scoped_lock lock(m_mutex);
        return std::exchange(m_news, {});
    }

private:
    static std::span<const WLAN_PHY_RADIO_STATE> phys(const WLAN_RADIO_STATE& radio) noexcept
    {
        return {&radio.PhyRadioState[0], std::min<std::size_t>(radio.dwNumberOfPhys, WLAN_MAX_PHY_INDEX)};
    }

    void freed(void* memory) const noexcept
    {
        if (memory != nullptr)
        {
            m_api.free(memory);
        }
    }

    // The card in use, or the first one.
    bool findCard(WifiReading& reading)
    {
        m_hasCard = false;
        WLAN_INTERFACE_INFO_LIST* list = nullptr;
        if (m_client == nullptr || m_api.interfaces(m_client, nullptr, &list) != ERROR_SUCCESS)
        {
            return false;
        }
        const auto done = wil::scope_exit([&] { freed(list); });
        constexpr DWORD kMost = 16;
        for (const auto& card : std::span(&list->InterfaceInfo[0], std::min(list->dwNumberOfItems, kMost)))
        {
            const bool linked = card.isState == wlan_interface_state_connected;
            if (!m_hasCard || (linked && !reading.linked))
            {
                m_card = card.InterfaceGuid;
                m_hasCard = true;
                reading.linked = linked;
            }
        }
        reading.card = m_hasCard;
        return m_hasCard;
    }

    void readRadio(WifiReading& reading)
    {
        WLAN_RADIO_STATE* radio = nullptr;
        DWORD size = 0;
        const DWORD error = m_api.query(m_client, &m_card, wlan_intf_opcode_radio_state, nullptr, &size,
                                        reinterpret_cast<void**>(&radio), nullptr);
        const auto done = wil::scope_exit([&] { freed(radio); });
        if (error != ERROR_SUCCESS || radio == nullptr)
        {
            reading.on = true; // a card that does not tell is taken for one that is on: its list says more
            return;
        }
        bool hardware = false;
        for (const auto& each : phys(*radio))
        {
            const bool free = each.dot11HardwareRadioState != dot11_radio_state_off;
            hardware = hardware || free;
            reading.on = reading.on || (free && each.dot11SoftwareRadioState != dot11_radio_state_off);
        }
        reading.blocked = !hardware && radio->dwNumberOfPhys > 0;
    }

    // On a thread of Windows'.
    static void WINAPI heard(WLAN_NOTIFICATION_DATA* data, void* context)
    {
        auto* const self = static_cast<WlanPort*>(context);
        if (data == nullptr || self == nullptr)
        {
            return;
        }
        auto what = WifiNews::Changed;
        if (data->NotificationSource == WLAN_NOTIFICATION_SOURCE_ACM)
        {
            switch (data->NotificationCode)
            {
            case wlan_notification_acm_connection_complete:
            case wlan_notification_acm_connection_attempt_fail: {
                DWORD reason = WLAN_REASON_CODE_UNKNOWN;
                if (data->pData != nullptr &&
                    data->dwDataSize >= offsetof(WLAN_CONNECTION_NOTIFICATION_DATA, strProfileXml))
                {
                    reason =
                        static_cast<const WLAN_CONNECTION_NOTIFICATION_DATA*>(data->pData)->wlanReasonCode;
                }
                what = reason == WLAN_REASON_CODE_SUCCESS ? WifiNews::Joined
                       : soundsLikeTheKey(reason)         ? WifiNews::WrongKey
                                                          : WifiNews::Failed;
                if (what != WifiNews::Joined)
                {
                    log::info("wi-fi: it did not connect (reason {:#x})", reason);
                }
                break;
            }
            case wlan_notification_acm_scan_complete:
            case wlan_notification_acm_scan_list_refresh:
            case wlan_notification_acm_disconnected:
            case wlan_notification_acm_interface_arrival:
            case wlan_notification_acm_interface_removal:
            case wlan_notification_acm_profile_change:
                break;
            default:
                return; // nothing that shows
            }
        }
        else if (data->NotificationSource != WLAN_NOTIFICATION_SOURCE_MSM ||
                 data->NotificationCode != wlan_notification_msm_radio_state_change)
        {
            return;
        }
        {
            const std::scoped_lock lock(self->m_mutex);
            constexpr std::size_t kMost = 64;
            if (self->m_news.size() < kMost)
            {
                self->m_news.push_back(what);
            }
        }
        self->m_nudge();
    }

    Api m_api;
    HANDLE m_client = nullptr;
    GUID m_card{};
    bool m_hasCard = false;
    std::function<void()> m_nudge;
    std::mutex m_mutex;
    std::vector<WifiNews> m_news;
};

} // namespace

std::unique_ptr<WifiPort> makeWifiPort(std::function<void()> nudge)
{
    return std::make_unique<WlanPort>(std::move(nudge));
}

} // namespace rmw::providers

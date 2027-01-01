#include "rmw/providers/Brightness.hpp"

#include "rmw/base/Log.hpp"

#include <windows.h>

#include <wil/com.h>
#include <wil/resource.h>

#include <wbemidl.h>

#include <algorithm>
#include <format>
#include <utility>

namespace rmw::providers
{

using namespace std::chrono_literals;

namespace
{

constexpr long kAnswerMs = 3000;

// WMI's objects of the class that are active, one at a time; the first is taken: the PC's own screen.
class WmiBrightness final : public BrightnessPort
{
public:
    std::optional<int> read() override
    {
        const auto screen = first(L"SELECT CurrentBrightness FROM WmiMonitorBrightness WHERE Active=TRUE");
        if (!screen)
        {
            return std::nullopt;
        }
        wil::unique_variant value;
        if (FAILED(screen->Get(L"CurrentBrightness", 0, value.addressof(), nullptr, nullptr)))
        {
            return std::nullopt;
        }
        // A byte comes as VT_UI1.
        wil::unique_variant number;
        if (FAILED(VariantChangeType(number.addressof(), value.addressof(), 0, VT_I4)))
        {
            return std::nullopt;
        }
        return std::clamp(static_cast<int>(V_I4(&number)), 0, 100);
    }

    bool set(int percent) override
    {
        const auto screen = first(L"SELECT * FROM WmiMonitorBrightnessMethods WHERE Active=TRUE");
        wil::unique_variant path;
        wil::com_ptr<IWbemClassObject> methods;
        wil::com_ptr<IWbemClassObject> signature;
        wil::com_ptr<IWbemClassObject> arguments;
        const auto name = wil::make_bstr_nothrow(L"WmiMonitorBrightnessMethods");
        const auto method = wil::make_bstr_nothrow(L"WmiSetBrightness");
        if (!screen || !name || !method ||
            FAILED(screen->Get(L"__PATH", 0, path.addressof(), nullptr, nullptr)) || V_VT(&path) != VT_BSTR ||
            FAILED(m_services->GetObject(name.get(), 0, nullptr, methods.put(), nullptr)) ||
            FAILED(methods->GetMethod(method.get(), 0, signature.put(), nullptr)) || !signature ||
            FAILED(signature->SpawnInstance(0, arguments.put())))
        {
            return false;
        }
        // WMI takes an unsigned 32-bit number as VT_I4, and a byte as VT_UI1.
        VARIANT timeout{};
        V_VT(&timeout) = VT_I4;
        V_I4(&timeout) = 1; // second
        VARIANT level{};
        V_VT(&level) = VT_UI1;
        V_UI1(&level) = static_cast<BYTE>(std::clamp(percent, 0, 100));
        return SUCCEEDED(arguments->Put(L"Timeout", 0, &timeout, 0)) &&
               SUCCEEDED(arguments->Put(L"Brightness", 0, &level, 0)) &&
               SUCCEEDED(m_services->ExecMethod(V_BSTR(&path), method.get(), 0, nullptr, arguments.get(),
                                                nullptr, nullptr));
    }

private:
    bool connect()
    {
        if (m_services)
        {
            return true;
        }
        wil::com_ptr<IWbemLocator> locator;
        const auto space = wil::make_bstr_nothrow(L"ROOT\\WMI");
        if (!space ||
            FAILED(CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(locator.put()))) ||
            FAILED(locator->ConnectServer(space.get(), nullptr, nullptr, nullptr,
                                          WBEM_FLAG_CONNECT_USE_MAX_WAIT, nullptr, nullptr,
                                          m_services.put())))
        {
            return false;
        }
        // WMI works on the person's behalf: it has to be told that it may.
        CoSetProxyBlanket(m_services.get(), RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr,
                          RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);
        return true;
    }

    wil::com_ptr<IWbemClassObject> first(const wchar_t* query)
    {
        wil::com_ptr<IEnumWbemClassObject> found;
        wil::com_ptr<IWbemClassObject> object;
        const auto language = wil::make_bstr_nothrow(L"WQL");
        const auto words = wil::make_bstr_nothrow(query);
        if (!connect() || !language || !words ||
            FAILED(m_services->ExecQuery(language.get(), words.get(),
                                         WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr,
                                         found.put())))
        {
            return nullptr;
        }
        CoSetProxyBlanket(found.get(), RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr, RPC_C_AUTHN_LEVEL_CALL,
                          RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);
        ULONG count = 0;
        // "Not supported" comes from here on a desktop: nothing, like none.
        return found->Next(kAnswerMs, 1, object.put(), &count) == WBEM_S_NO_ERROR && count == 1 ? object
                                                                                                : nullptr;
    }

    wil::com_ptr<IWbemServices> m_services;
};

} // namespace

std::unique_ptr<BrightnessPort> makeBrightnessPort()
{
    return std::make_unique<WmiBrightness>();
}

PowerLook samplePower()
{
    PowerLook look;
    SYSTEM_POWER_STATUS status{};
    constexpr BYTE kNoBattery = 128;
    constexpr BYTE kUnknown = 255;
    constexpr BYTE kCharging = 8;
    if (GetSystemPowerStatus(&status) == FALSE || status.BatteryFlag == kUnknown ||
        (status.BatteryFlag & kNoBattery) != 0 || status.BatteryLifePercent > 100)
    {
        return look;
    }
    look.battery = true;
    look.percent = status.BatteryLifePercent;
    look.pluggedIn = status.ACLineStatus == 1;
    look.charging = (status.BatteryFlag & kCharging) != 0;
    look.saver = status.SystemStatusFlag == 1;
    if (!look.pluggedIn && status.BatteryLifeTime != static_cast<DWORD>(-1))
    {
        look.left =
            std::chrono::duration_cast<std::chrono::minutes>(std::chrono::seconds(status.BatteryLifeTime));
    }
    return look;
}

} // namespace rmw::providers

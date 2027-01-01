#include "rmw/providers/Radios.hpp"

#include "rmw/base/Log.hpp"

#include <windows.h>

#include <winrt/Windows.Devices.Radios.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>

#include <chrono>

namespace rmw::providers
{
namespace
{

namespace radios = winrt::Windows::Devices::Radios;
using namespace std::chrono_literals;

constexpr auto kAnswer = 4s;

// The answer, or nothing when it does not come in time: the question is taken back.
template <typename Operation>
auto answerOf(const Operation& asked) -> std::optional<decltype(asked.get())>
{
    if (asked.wait_for(kAnswer) != winrt::Windows::Foundation::AsyncStatus::Completed)
    {
        asked.Cancel();
        return std::nullopt;
    }
    return asked.GetResults();
}

RadioKind kindOf(radios::RadioKind kind) noexcept
{
    switch (kind)
    {
    case radios::RadioKind::WiFi:
        return RadioKind::Wifi;
    case radios::RadioKind::MobileBroadband:
        return RadioKind::Mobile;
    case radios::RadioKind::Bluetooth:
        return RadioKind::Bluetooth;
    default:
        return RadioKind::Other;
    }
}

class WindowsRadios final : public RadioPort
{
public:
    std::optional<std::vector<Radio>> read() override
    {
        try
        {
            const auto found = answerOf(radios::Radio::GetRadiosAsync());
            if (!found || !*found)
            {
                return std::nullopt;
            }
            std::vector<Radio> out;
            for (const auto& radio : *found)
            {
                // One that is off by a switch of the PC is not ours to turn.
                if (radio.State() != radios::RadioState::Disabled &&
                    radio.State() != radios::RadioState::Unknown)
                {
                    out.push_back({kindOf(radio.Kind()), radio.State() == radios::RadioState::On});
                }
            }
            return out;
        }
        catch (const winrt::hresult_error& e)
        {
            if (!m_said)
            {
                m_said = true;
                log::info("radios: not told ({:#x})", static_cast<unsigned>(e.code().value));
            }
            return std::nullopt;
        }
    }

    bool turn(RadioKind kind, bool on) override
    {
        try
        {
            // A desktop app is let; a policy of a company's may say no.
            if (answerOf(radios::Radio::RequestAccessAsync()) != radios::RadioAccessStatus::Allowed)
            {
                return false;
            }
            const auto found = answerOf(radios::Radio::GetRadiosAsync());
            if (!found || !*found)
            {
                return false;
            }
            bool done = true;
            for (const auto& radio : *found)
            {
                if (kindOf(radio.Kind()) == kind)
                {
                    done = answerOf(
                               radio.SetStateAsync(on ? radios::RadioState::On : radios::RadioState::Off)) ==
                               radios::RadioAccessStatus::Allowed &&
                           done;
                }
            }
            return done;
        }
        catch (const winrt::hresult_error& e)
        {
            log::warn("radios: not changed ({:#x})", static_cast<unsigned>(e.code().value));
            return false;
        }
    }

private:
    bool m_said = false;
};

} // namespace

std::unique_ptr<RadioPort> makeRadioPort()
{
    return std::make_unique<WindowsRadios>();
}

} // namespace rmw::providers

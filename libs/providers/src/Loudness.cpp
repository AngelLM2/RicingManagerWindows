#include "rmw/providers/Loudness.hpp"

#include <windows.h>

#include <wil/com.h>

#include <endpointvolume.h>
#include <mmdeviceapi.h>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace rmw::providers
{
namespace
{

using namespace std::chrono_literals;

constexpr auto kAskAgain = 20s;     // the person may have changed speakers
constexpr double kQuietest = -48.0; // decibels: silence, from here down

} // namespace

struct Loudness::State
{
    wil::com_ptr_nothrow<IAudioMeterInformation> meter;
    std::chrono::steady_clock::time_point asked;

    void find()
    {
        meter = nullptr;
        asked = std::chrono::steady_clock::now();
        wil::com_ptr_nothrow<IMMDeviceEnumerator> devices;
        wil::com_ptr_nothrow<IMMDevice> device;
        if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(devices.put()))) &&
            SUCCEEDED(devices->GetDefaultAudioEndpoint(eRender, eMultimedia, device.put())))
        {
            device->Activate(__uuidof(IAudioMeterInformation), CLSCTX_INPROC_SERVER, nullptr,
                             meter.put_void());
        }
    }
};

Loudness::Loudness()
    : m_state(std::make_unique<State>())
{
}

Loudness::~Loudness() = default;

std::optional<double> Loudness::now()
{
    if (std::chrono::steady_clock::now() - m_state->asked > kAskAgain)
    {
        m_state->find();
    }
    float peak = 0.0F;
    if (!m_state->meter || FAILED(m_state->meter->GetPeakValue(&peak)))
    {
        m_state->meter = nullptr; // unplugged, maybe: found again in a while
        return std::nullopt;
    }
    const double decibels = 20.0 * std::log10(std::max(static_cast<double>(peak), 1e-5));
    return std::clamp((decibels - kQuietest) / -kQuietest, 0.0, 1.0);
}

} // namespace rmw::providers

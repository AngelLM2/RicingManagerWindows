#include "rmw/audio/Output.hpp"

#include <windows.h>

#include <wil/com.h>
#include <wil/resource.h>

#include <audioclient.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <string>

namespace rmw::audio
{
namespace
{

constexpr float kHeard = 0.001F; // of the loudest there is: an app may hold the device and say nothing
constexpr int kMostSessions = 128;

std::filesystem::path programOf(DWORD process)
{
    const wil::unique_process_handle handle(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process));
    std::array<wchar_t, 1024> path{};
    auto size = static_cast<DWORD>(path.size());
    return handle && QueryFullProcessImageNameW(handle.get(), 0, path.data(), &size) != FALSE
               ? std::filesystem::path(std::wstring_view(path.data(), size))
               : std::filesystem::path();
}

// Our own programs (the pet's little sounds) do not silence the wallpaper; "Hear it" of the settings does.
bool ours(DWORD process)
{
    if (process == GetCurrentProcessId())
    {
        return true;
    }
    static const std::filesystem::path home = programOf(GetCurrentProcessId()).parent_path();
    const std::filesystem::path program = programOf(process);
    return !program.empty() && program.parent_path() == home && program.filename() != L"rmw-settings.exe";
}

} // namespace

bool othersPlay()
{
    wil::com_ptr_nothrow<IMMDeviceEnumerator> devices;
    wil::com_ptr_nothrow<IMMDevice> device;
    wil::com_ptr_nothrow<IAudioSessionManager2> manager;
    wil::com_ptr_nothrow<IAudioSessionEnumerator> sessions;
    int count = 0;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(devices.put()))) ||
        FAILED(devices->GetDefaultAudioEndpoint(eRender, eConsole, device.put())) ||
        FAILED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_INPROC_SERVER, nullptr,
                                manager.put_void())) ||
        FAILED(manager->GetSessionEnumerator(sessions.put())) || FAILED(sessions->GetCount(&count)))
    {
        return false;
    }
    for (int i = 0; i < std::min(count, kMostSessions); ++i)
    {
        wil::com_ptr_nothrow<IAudioSessionControl> control;
        AudioSessionState state = AudioSessionStateExpired;
        if (FAILED(sessions->GetSession(i, control.put())) || FAILED(control->GetState(&state)) ||
            state != AudioSessionStateActive)
        {
            continue;
        }
        const auto details = control.try_query<IAudioSessionControl2>();
        const auto meter = control.try_query<IAudioMeterInformation>();
        const auto volume = control.try_query<ISimpleAudioVolume>();
        float peak = 0.0F;
        BOOL muted = FALSE;
        DWORD process = 0;
        if (!details || !meter || details->IsSystemSoundsSession() == S_OK || // Windows' own beeps
            FAILED(meter->GetPeakValue(&peak)) || peak < kHeard ||
            (volume && SUCCEEDED(volume->GetMute(&muted)) && muted != FALSE))
        {
            continue;
        }
        if (SUCCEEDED(details->GetProcessId(&process)) && !ours(process))
        {
            return true;
        }
    }
    return false;
}

} // namespace rmw::audio

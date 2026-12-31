#include "rmw/providers/Mixer.hpp"

#include "rmw/base/Log.hpp"

#include <windows.h>

#include <wil/com.h>
#include <wil/resource.h>

#include <appmodel.h>
#include <audioclient.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace rmw::providers
{

using namespace std::chrono_literals;

struct Mixer::Shared
{
    // What is wanted of an app, or of everything: the last word counts, a slider says many.
    struct Wish
    {
        std::optional<float> level;
        bool toggles = false;
    };

    std::mutex mutex;
    std::condition_variable wake;
    std::map<std::wstring, Wish> wishes; // by identity
    Wish all;
    bool watching = false;
    bool alive = true;
    std::function<void(const MixerState&)> listener;
};

namespace
{

using Shared = Mixer::Shared;

constexpr auto kEvery = 800ms;

std::wstring identityOf(DWORD process)
{
    const wil::unique_process_handle handle(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process));
    if (!handle)
    {
        return {};
    }
    std::array<wchar_t, APPLICATION_USER_MODEL_ID_MAX_LENGTH> id{};
    auto length = static_cast<UINT32>(id.size());
    if (GetApplicationUserModelId(handle.get(), &length, id.data()) == ERROR_SUCCESS)
    {
        return id.data();
    }
    std::array<wchar_t, 1024> path{};
    auto size = static_cast<DWORD>(path.size());
    return QueryFullProcessImageNameW(handle.get(), 0, path.data(), &size) != FALSE
               ? std::wstring(path.data(), size)
               : std::wstring();
}

struct Session
{
    std::wstring identity;
    wil::com_ptr<ISimpleAudioVolume> volume;
    bool playing = false;
};

// Everything that plays through the default device now.
struct Device
{
    wil::com_ptr<IAudioEndpointVolume> volume;
    std::vector<Session> sessions;
};

std::optional<Device> look()
{
    wil::com_ptr<IMMDeviceEnumerator> devices;
    wil::com_ptr<IMMDevice> device;
    Device found;
    wil::com_ptr<IAudioSessionManager2> manager;
    wil::com_ptr<IAudioSessionEnumerator> sessions;
    int count = 0;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(devices.put()))) ||
        FAILED(devices->GetDefaultAudioEndpoint(eRender, eConsole, device.put())) ||
        FAILED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr,
                                found.volume.put_void())))
    {
        return std::nullopt;
    }
    if (FAILED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_INPROC_SERVER, nullptr,
                                manager.put_void())) ||
        FAILED(manager->GetSessionEnumerator(sessions.put())) || FAILED(sessions->GetCount(&count)))
    {
        return found; // the device alone
    }
    constexpr int kMostSessions = 128;
    for (int i = 0; i < std::min(count, kMostSessions); ++i)
    {
        wil::com_ptr<IAudioSessionControl> control;
        if (FAILED(sessions->GetSession(i, control.put())))
        {
            continue;
        }
        const auto details = control.try_query<IAudioSessionControl2>();
        auto volume = control.try_query<ISimpleAudioVolume>();
        AudioSessionState state = AudioSessionStateExpired;
        if (!details || !volume || FAILED(control->GetState(&state)) || state == AudioSessionStateExpired)
        {
            continue;
        }
        std::wstring identity;
        if (details->IsSystemSoundsSession() != S_OK)
        {
            DWORD process = 0;
            if (FAILED(details->GetProcessId(&process)) || process == 0)
            {
                continue;
            }
            identity = identityOf(process);
            if (identity.empty())
            {
                continue; // it ended, or is not ours to ask
            }
        }
        found.sessions.push_back({std::move(identity), std::move(volume), state == AudioSessionStateActive});
    }
    return found;
}

MixerState stateOf(const std::optional<Device>& device)
{
    MixerState state;
    if (!device)
    {
        return state;
    }
    state.device = true;
    BOOL muted = FALSE;
    device->volume->GetMasterVolumeLevelScalar(&state.level);
    device->volume->GetMute(&muted);
    state.muted = muted != FALSE;
    for (const Session& session : device->sessions)
    {
        MixerApp app{session.identity, 0.0F, false, session.playing};
        BOOL silent = FALSE;
        if (FAILED(session.volume->GetMasterVolume(&app.level)) || FAILED(session.volume->GetMute(&silent)))
        {
            continue;
        }
        app.muted = silent != FALSE;
        const auto known = std::ranges::find(state.apps, app.identity, &MixerApp::identity);
        if (known == state.apps.end())
        {
            state.apps.push_back(std::move(app));
        }
        else if (app.playing && !known->playing)
        {
            *known = std::move(app); // the one that is heard speaks for the app
        }
    }
    return state;
}

void grant(ISimpleAudioVolume& volume, const Shared::Wish& wish)
{
    if (wish.level)
    {
        volume.SetMasterVolume(*wish.level, nullptr);
        volume.SetMute(FALSE, nullptr);
    }
}

void run(const std::shared_ptr<Shared>& shared)
{
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
    {
        return;
    }
    std::optional<MixerState> told;
    for (;;)
    {
        std::map<std::wstring, Shared::Wish> wishes;
        Shared::Wish all;
        std::function<void(const MixerState&)> listener;
        {
            std::unique_lock lock(shared->mutex);
            const auto something = [&] {
                return !shared->alive || !shared->wishes.empty() || shared->all.level || shared->all.toggles;
            };
            if (shared->watching)
            {
                shared->wake.wait_for(lock, told ? kEvery : 0ms, something);
            }
            else
            {
                told.reset(); // whoever looks next is told at once
                shared->wake.wait(lock, [&] { return something() || shared->watching; });
            }
            if (!shared->alive)
            {
                break;
            }
            wishes.swap(shared->wishes);
            all = std::exchange(shared->all, {});
            listener = shared->listener;
        }
        try
        {
            const auto device = look();
            if (device)
            {
                if (all.level)
                {
                    device->volume->SetMasterVolumeLevelScalar(*all.level, nullptr);
                    device->volume->SetMute(FALSE, nullptr);
                }
                if (BOOL muted = FALSE; all.toggles && SUCCEEDED(device->volume->GetMute(&muted)))
                {
                    device->volume->SetMute(muted == FALSE ? TRUE : FALSE, nullptr);
                }
                for (const auto& [identity, wish] : wishes)
                {
                    // Every sound of the app goes the same way: as the first one is, or was.
                    std::optional<BOOL> silent;
                    for (const Session& session : device->sessions)
                    {
                        if (session.identity != identity)
                        {
                            continue;
                        }
                        grant(*session.volume, wish);
                        if (wish.toggles)
                        {
                            BOOL muted = FALSE;
                            if (!silent && SUCCEEDED(session.volume->GetMute(&muted)))
                            {
                                silent = muted == FALSE ? TRUE : FALSE;
                            }
                            session.volume->SetMute(silent.value_or(TRUE), nullptr);
                        }
                    }
                }
            }
            MixerState state = stateOf(device);
            if (listener && (!told || state != *told))
            {
                listener(state);
            }
            told = std::move(state);
        }
        catch (const std::exception& e)
        {
            log::warn("mixer: {}", e.what());
            told = MixerState{};
        }
    }
    CoUninitialize();
}

} // namespace

Mixer::Mixer(std::function<void(const MixerState&)> changed)
    : m_shared(std::make_shared<Shared>())
{
    m_shared->listener = std::move(changed);
    // Detached: if a call hangs, the owner must not hang waiting for it when it goes away.
    std::thread([shared = m_shared] { run(shared); }).detach();
}

Mixer::~Mixer()
{
    {
        const std::scoped_lock lock(m_shared->mutex);
        m_shared->alive = false;
        m_shared->listener = nullptr;
    }
    m_shared->wake.notify_all();
}

void Mixer::watch(bool on)
{
    {
        const std::scoped_lock lock(m_shared->mutex);
        m_shared->watching = on;
    }
    m_shared->wake.notify_all();
}

void Mixer::setLevel(float level)
{
    {
        const std::scoped_lock lock(m_shared->mutex);
        m_shared->all.level = std::clamp(level, 0.0F, 1.0F);
    }
    m_shared->wake.notify_all();
}

void Mixer::toggleMute()
{
    {
        const std::scoped_lock lock(m_shared->mutex);
        m_shared->all.toggles = !m_shared->all.toggles;
    }
    m_shared->wake.notify_all();
}

void Mixer::setLevel(const std::wstring& identity, float level)
{
    {
        const std::scoped_lock lock(m_shared->mutex);
        m_shared->wishes[identity].level = std::clamp(level, 0.0F, 1.0F);
    }
    m_shared->wake.notify_all();
}

void Mixer::toggleMute(const std::wstring& identity)
{
    {
        const std::scoped_lock lock(m_shared->mutex);
        auto& wish = m_shared->wishes[identity];
        wish.toggles = !wish.toggles;
    }
    m_shared->wake.notify_all();
}

} // namespace rmw::providers

#include "rmw/audio/Output.hpp"

#include <windows.h>

#include <wil/com.h>
#include <wrl/implements.h>

#include <audioclient.h>
#include <audiopolicy.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>

#include <algorithm>
#include <cstring>
#include <mutex>
#include <utility>

namespace rmw::audio
{
namespace
{

constexpr DWORD kRate = 48'000;
constexpr double kTicks = 1e7;
// Large, and filled a few times a second: a sound that starts a tenth of a second later is nothing here, and
// the processor sleeps in between.
constexpr REFERENCE_TIME kBuffer = 2'400'000; // 240 ms

// What Windows calls when the default device is another one.
class Listener final : public Microsoft::WRL::RuntimeClass<
                           Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IMMNotificationClient>
{
public:
    explicit Listener(std::function<void()> changed)
        : m_changed(std::move(changed))
    {
    }
    void leave()
    {
        const std::scoped_lock lock(m_mutex);
        m_changed = nullptr;
    }

    IFACEMETHODIMP OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR /*device*/) noexcept override
    {
        if (flow == eRender && role == eConsole)
        {
            const std::scoped_lock lock(m_mutex);
            if (m_changed)
            {
                m_changed();
            }
        }
        return S_OK;
    }
    IFACEMETHODIMP OnDeviceStateChanged(LPCWSTR /*device*/, DWORD /*state*/) noexcept override { return S_OK; }
    IFACEMETHODIMP OnDeviceAdded(LPCWSTR /*device*/) noexcept override { return S_OK; }
    IFACEMETHODIMP OnDeviceRemoved(LPCWSTR /*device*/) noexcept override { return S_OK; }
    IFACEMETHODIMP OnPropertyValueChanged(LPCWSTR /*device*/, const PROPERTYKEY /*key*/) noexcept override
    {
        return S_OK;
    }

private:
    std::mutex m_mutex;
    std::function<void()> m_changed;
};

class DefaultOutput final : public SoundOutput
{
public:
    explicit DefaultOutput(std::function<void()> changed)
        : m_listener(Microsoft::WRL::Make<Listener>(std::move(changed)))
    {
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(m_devices.put()))))
        {
            return;
        }
        m_listens =
            m_listener != nullptr && SUCCEEDED(m_devices->RegisterEndpointNotificationCallback(m_listener.Get()));
    }
    ~DefaultOutput() override
    {
        close();
        if (m_listener != nullptr)
        {
            m_listener->leave();
        }
        if (m_listens)
        {
            m_devices->UnregisterEndpointNotificationCallback(m_listener.Get());
        }
    }
    DefaultOutput(const DefaultOutput&) = delete;
    DefaultOutput& operator=(const DefaultOutput&) = delete;
    DefaultOutput(DefaultOutput&&) = delete;
    DefaultOutput& operator=(DefaultOutput&&) = delete;

    [[nodiscard]] bool open() override
    {
        close();
        wil::com_ptr_nothrow<IMMDevice> device;
        if (!m_devices || FAILED(m_devices->GetDefaultAudioEndpoint(eRender, eConsole, device.put())) ||
            FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr, m_client.put_void())))
        {
            close();
            return false;
        }
        WAVEFORMATEX format{};
        format.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
        format.nChannels = 2;
        format.nSamplesPerSec = kRate;
        format.wBitsPerSample = 32;
        format.nBlockAlign = 8;
        format.nAvgBytesPerSec = kRate * 8;
        // Not remembered by Windows: muted in the volume mixer today, it is not silent for no reason next month.
        constexpr DWORD kFlags = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY |
                                 AUDCLNT_STREAMFLAGS_NOPERSIST;
        if (FAILED(m_client->Initialize(AUDCLNT_SHAREMODE_SHARED, kFlags, kBuffer, 0, &format, nullptr)) ||
            FAILED(m_client->GetBufferSize(&m_frames)) ||
            FAILED(m_client->GetService(IID_PPV_ARGS(m_render.put()))))
        {
            close();
            return false;
        }
        REFERENCE_TIME latency = 0;
        m_latency = SUCCEEDED(m_client->GetStreamLatency(&latency)) ? static_cast<double>(latency) / kTicks : 0.0;
        wil::com_ptr_nothrow<IAudioSessionControl> session;
        if (SUCCEEDED(m_client->GetService(IID_PPV_ARGS(session.put()))))
        {
            session->SetDisplayName(L"Ricing Manager", nullptr); // in Windows' volume mixer
        }
        return true;
    }
    void close() noexcept override
    {
        stop();
        m_render.reset();
        m_client.reset();
        m_frames = 0;
    }
    [[nodiscard]] double rate() const noexcept override { return kRate; }
    [[nodiscard]] std::optional<std::size_t> room() override
    {
        UINT32 waiting = 0;
        if (!m_client || FAILED(m_client->GetCurrentPadding(&waiting)))
        {
            return std::nullopt;
        }
        return m_frames - std::min(waiting, m_frames);
    }
    [[nodiscard]] double ahead() override
    {
        UINT32 waiting = 0;
        if (!m_client || FAILED(m_client->GetCurrentPadding(&waiting)))
        {
            return 0.0;
        }
        return (static_cast<double>(waiting) / kRate) + m_latency;
    }
    [[nodiscard]] bool write(std::span<const float> stereo) override
    {
        const auto frames = static_cast<UINT32>(stereo.size() / 2);
        BYTE* bytes = nullptr;
        if (!m_render || FAILED(m_render->GetBuffer(frames, &bytes)))
        {
            return false;
        }
        std::memcpy(bytes, stereo.data(), stereo.size_bytes());
        return SUCCEEDED(m_render->ReleaseBuffer(frames, 0));
    }
    [[nodiscard]] bool start() override
    {
        m_runs = m_runs || (m_client && SUCCEEDED(m_client->Start()));
        return m_runs;
    }
    void stop() noexcept override
    {
        if (std::exchange(m_runs, false) && m_client)
        {
            m_client->Stop();
            m_client->Reset();
        }
    }

private:
    Microsoft::WRL::ComPtr<Listener> m_listener;
    wil::com_ptr_nothrow<IMMDeviceEnumerator> m_devices;
    bool m_listens = false;
    wil::com_ptr_nothrow<IAudioClient> m_client;
    wil::com_ptr_nothrow<IAudioRenderClient> m_render;
    UINT32 m_frames = 0;
    double m_latency = 0.0;
    bool m_runs = false;
};

} // namespace

std::unique_ptr<SoundOutput> defaultOutput(std::function<void()> changed)
{
    return std::make_unique<DefaultOutput>(std::move(changed));
}

} // namespace rmw::audio

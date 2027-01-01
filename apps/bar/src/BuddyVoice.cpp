#include "BuddyVoice.hpp"

#include "rmw/base/Log.hpp"

#include <windows.h>

#include <wil/com.h>
#include <wil/resource.h>

#include <audioclient.h>
#include <mmdeviceapi.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <exception>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <thread>
#include <utility>
#include <vector>

namespace rmw::barapp
{
namespace
{

using namespace std::chrono_literals;
namespace buddy = bar::buddy;

constexpr std::size_t kMostAtOnce = 10;
constexpr auto kQuietFor = 20s;             // then the device is let go of
constexpr REFERENCE_TIME kBuffer = 200'000; // 20 ms

struct Asked
{
    buddy::Kind kind = buddy::Kind::Cat;
    buddy::Heard heard;
    float loud = 1.0F;
};

struct Playing
{
    const std::vector<std::int16_t>* wave = nullptr;
    double at = 0.0;
    double step = 1.0;
    float loud = 1.0F;
};

// The default output, one channel of 16 bits: Windows turns it into what the device takes.
class Output
{
public:
    [[nodiscard]] bool open(HANDLE ready)
    {
        close();
        wil::com_ptr_nothrow<IMMDeviceEnumerator> devices;
        wil::com_ptr_nothrow<IMMDevice> device;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                    IID_PPV_ARGS(&devices))) ||
            FAILED(devices->GetDefaultAudioEndpoint(eRender, eConsole, &device)) ||
            FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, m_client.put_void())))
        {
            close();
            return false;
        }
        WAVEFORMATEX format{};
        format.wFormatTag = WAVE_FORMAT_PCM;
        format.nChannels = 1;
        format.nSamplesPerSec = buddy::kSoundRate;
        format.wBitsPerSample = 16;
        format.nBlockAlign = 2;
        format.nAvgBytesPerSec = buddy::kSoundRate * 2;
        constexpr DWORD kFlags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                                 AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY | AUDCLNT_STREAMFLAGS_NOPERSIST;
        if (FAILED(m_client->Initialize(AUDCLNT_SHAREMODE_SHARED, kFlags, kBuffer, 0, &format, nullptr)) ||
            FAILED(m_client->SetEventHandle(ready)) || FAILED(m_client->GetBufferSize(&m_frames)) ||
            FAILED(m_client->GetService(IID_PPV_ARGS(&m_render))))
        {
            close();
            return false;
        }
        return true;
    }
    void close() noexcept
    {
        stop();
        m_render.reset();
        m_client.reset();
        m_frames = 0;
    }
    [[nodiscard]] bool isOpen() const noexcept { return m_render != nullptr; }
    [[nodiscard]] bool runs() const noexcept { return m_runs; }
    [[nodiscard]] bool start() noexcept
    {
        m_runs = m_client != nullptr && SUCCEEDED(m_client->Start());
        return m_runs;
    }
    void stop() noexcept
    {
        if (std::exchange(m_runs, false) && m_client != nullptr)
        {
            [[maybe_unused]] const HRESULT stopped = m_client->Stop();
            [[maybe_unused]] const HRESULT emptied = m_client->Reset();
        }
    }
    // As much as there is room for now. False: the device went away.
    template <class Fill>
    [[nodiscard]] bool fill(const Fill& with)
    {
        UINT32 waiting = 0;
        if (m_client == nullptr || FAILED(m_client->GetCurrentPadding(&waiting)))
        {
            return false;
        }
        const UINT32 room = m_frames - std::min(waiting, m_frames);
        if (room == 0)
        {
            return true;
        }
        BYTE* bytes = nullptr;
        if (FAILED(m_render->GetBuffer(room, &bytes)))
        {
            return false;
        }
        with(std::span(reinterpret_cast<std::int16_t*>(bytes), room));
        return SUCCEEDED(m_render->ReleaseBuffer(room, 0));
    }

private:
    wil::com_ptr_nothrow<IAudioClient> m_client;
    wil::com_ptr_nothrow<IAudioRenderClient> m_render;
    UINT32 m_frames = 0;
    bool m_runs = false;
};

} // namespace

struct BuddyVoice::Shared
{
    std::mutex mutex;
    std::vector<Asked> asked;
    std::optional<buddy::Kind> ahead; // prepare()
    wil::unique_event_nothrow wake;
    std::jthread thread;

    void run(const std::stop_token& stop);
};

void BuddyVoice::Shared::run(const std::stop_token& stop)
{
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
    {
        return;
    }
    const auto com = wil::scope_exit([] { CoUninitialize(); });
    wil::unique_event_nothrow ready;
    if (FAILED(ready.create(wil::EventOptions::None)))
    {
        return;
    }
    SetThreadPriority(GetCurrentThread(),
                      THREAD_PRIORITY_HIGHEST); // a click late is a click wrong; it does little
    // Each made once; of one animal at a time.
    std::map<std::pair<buddy::Sound, int>, std::vector<std::int16_t>> waves;
    std::optional<buddy::Kind> whose;
    const auto waveOf = [&](buddy::Kind kind, buddy::Sound sound, int take) -> std::vector<std::int16_t>& {
        const bool click = sound == buddy::Sound::TapLeft || sound == buddy::Sound::TapRight ||
                           sound == buddy::Sound::TapBoth || sound == buddy::Sound::Lift ||
                           sound == buddy::Sound::Voice;
        auto& wave = waves[{sound, click ? take : 0}];
        if (wave.empty())
        {
            const std::vector<float> made = buddy::soundOf(kind, sound, take);
            wave.resize(made.size());
            std::ranges::transform(made, wave.begin(), [](float v) {
                return static_cast<std::int16_t>(std::lround(std::clamp(v, -1.0F, 1.0F) * 32'767.0F));
            });
        }
        return wave;
    };
    std::vector<Playing> playing;
    Output output;
    auto last = std::chrono::steady_clock::now();
    auto failed = last - 1h;
    while (!stop.stop_requested())
    {
        const std::array<HANDLE, 2> handles = {wake.get(), ready.get()};
        const DWORD wait = output.runs() ? 200 : output.isOpen() ? 5'000 : INFINITE;
        WaitForMultipleObjects(static_cast<DWORD>(handles.size()), handles.data(), FALSE, wait);
        std::vector<Asked> fresh;
        std::optional<buddy::Kind> warm;
        {
            const std::scoped_lock lock(mutex);
            fresh.swap(asked);
            warm = std::exchange(ahead, std::nullopt);
        }
        const auto of = [&](buddy::Kind kind) {
            if (whose != kind)
            {
                playing.clear();
                waves.clear();
                whose = kind;
            }
        };
        if (warm)
        {
            of(*warm);
            for (std::size_t i = 0; i < buddy::kSounds * buddy::kTakes; ++i)
            {
                static_cast<void>(waveOf(*warm, static_cast<buddy::Sound>(i / buddy::kTakes),
                                         static_cast<int>(i % buddy::kTakes)));
            }
        }
        const auto now = std::chrono::steady_clock::now();
        last = warm ? now : last;
        for (const Asked& one : fresh)
        {
            of(one.kind);
            const auto& wave = waveOf(one.kind, one.heard.sound, one.heard.take);
            if (playing.size() >= kMostAtOnce)
            {
                playing.erase(playing.begin());
            }
            playing.push_back({&wave, 0.0, std::clamp(static_cast<double>(one.heard.pitch), 0.5, 2.0),
                               one.heard.loud * one.loud});
            last = now;
        }
        if (playing.empty())
        {
            if (output.runs() && now - last > 1s)
            {
                output.stop();
            }
            if (output.isOpen() && now - last > kQuietFor)
            {
                output.close();
            }
            if (!output.runs() && !warm)
            {
                continue;
            }
        }
        if (!output.isOpen() && (now - failed < 5s || !output.open(ready.get())))
        {
            failed = now - failed < 5s ? failed : now; // no output, or not now: not asked at each click
            playing.clear();
            continue;
        }
        const bool filled = output.fill([&](std::span<std::int16_t> frames) {
            for (std::int16_t& frame : frames)
            {
                double sum = 0.0;
                for (Playing& one : playing)
                {
                    const auto i = static_cast<std::size_t>(one.at);
                    if (i + 1 < one.wave->size())
                    {
                        const double part = one.at - static_cast<double>(i);
                        sum += (((*one.wave)[i] * (1.0 - part)) + ((*one.wave)[i + 1] * part)) / 32'767.0 *
                               one.loud;
                        one.at += one.step;
                    }
                }
                frame = static_cast<std::int16_t>(std::lround(std::tanh(sum) * 32'000.0));
            }
        });
        std::erase_if(playing, [](const Playing& one) {
            return static_cast<std::size_t>(one.at) + 1 >= one.wave->size();
        });
        if (!filled || (!output.runs() && !output.start()))
        {
            output.close(); // unplugged, or another one is the default now: the next sound finds it
            playing.clear();
        }
    }
}

BuddyVoice::BuddyVoice()
    : m_shared(std::make_unique<Shared>())
{
    if (FAILED(m_shared->wake.create(wil::EventOptions::None)))
    {
        return;
    }
    m_shared->thread = std::jthread([shared = m_shared.get()](const std::stop_token& stop) {
        try
        {
            shared->run(stop);
        }
        catch (const std::exception& e)
        {
            log::warn("buddy: no sound: {}", e.what());
        }
    });
}

BuddyVoice::~BuddyVoice()
{
    if (m_shared->thread.joinable())
    {
        m_shared->thread.request_stop();
        m_shared->wake.SetEvent();
        m_shared->thread.join();
    }
}

void BuddyVoice::prepare(bar::buddy::Kind kind)
{
    if (!m_shared->thread.joinable())
    {
        return;
    }
    {
        const std::scoped_lock lock(m_shared->mutex);
        m_shared->ahead = kind;
    }
    m_shared->wake.SetEvent();
}

void BuddyVoice::play(bar::buddy::Kind kind, const bar::buddy::Heard& heard, float loud)
{
    if (loud <= 0.0F || !m_shared->thread.joinable())
    {
        return;
    }
    {
        const std::scoped_lock lock(m_shared->mutex);
        if (m_shared->asked.size() < 16)
        {
            m_shared->asked.push_back({kind, heard, loud});
        }
    }
    m_shared->wake.SetEvent();
}

} // namespace rmw::barapp

#include "rmw/audio/VideoSound.hpp"

#include "rmw/platform/WinError.hpp"

#include <windows.h>

#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wil/com.h>
#include <wil/resource.h>
#include <wil/result.h>

#include <propvarutil.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace rmw::audio
{
namespace
{

constexpr DWORD kSoundStream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
constexpr double kTicks = 1e7; // of Media Foundation, a second
constexpr UINT32 kMostChannels = 8;
// A piece of AAC or MP3 needs the one before it to sound right: a seek starts this much early, unheard.
constexpr LONGLONG kRunUp = 1'000'000; // 100 ms

// Any number of channels to two. Six and eight in Windows' order: front left and right, center, bass,
// back left and right, sides.
void toStereo(const float* from, UINT32 channels, std::size_t frames, std::vector<float>& into)
{
    constexpr float kBeside = 0.7071F;
    for (std::size_t i = 0; i < frames; ++i, from += channels)
    {
        float left = from[0];
        float right = channels > 1 ? from[1] : from[0];
        if (channels >= 6)
        {
            left += kBeside * (from[2] + from[4]);
            right += kBeside * (from[2] + from[5]);
            if (channels >= 8)
            {
                left += kBeside * from[6];
                right += kBeside * from[7];
            }
            left *= 0.5F;
            right *= 0.5F;
        }
        into.push_back(left);
        into.push_back(right);
    }
}

class VideoSound final : public video::SoundSource
{
public:
    [[nodiscard]] Result<void> open(const std::filesystem::path& file)
    {
        if (const HRESULT hr = MFCreateSourceReaderFromURL(file.c_str(), nullptr, m_reader.put()); FAILED(hr))
        {
            return std::unexpected(platform::hresultError(hr, "open the video's sound"));
        }
        m_reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
        if (FAILED(m_reader->SetStreamSelection(kSoundStream, TRUE)))
        {
            return fail(ErrorCode::Unsupported, "the video has no sound");
        }
        if (HRESULT hr = ask(MFAudioFormat_Float); FAILED(hr))
        {
            hr = ask(MFAudioFormat_PCM);
            if (FAILED(hr))
            {
                return std::unexpected(platform::hresultError(hr, "decode the video's sound"));
            }
        }
        return formatNow();
    }

    [[nodiscard]] double rate() const noexcept override { return m_rate; }

    std::size_t read(std::span<float> stereo) override
    {
        const std::size_t frames = stereo.size() / 2;
        std::size_t done = 0;
        while (done < frames)
        {
            if (m_given >= m_ready.size() && !next())
            {
                break;
            }
            const std::size_t take = std::min((m_ready.size() - m_given) / 2, frames - done);
            std::copy_n(m_ready.begin() + static_cast<std::ptrdiff_t>(m_given), take * 2,
                        stereo.begin() + static_cast<std::ptrdiff_t>(done * 2));
            m_given += take * 2;
            done += take;
        }
        return done;
    }

    bool seek(double seconds) override
    {
        m_ready.clear();
        m_given = 0;
        m_over = false;
        m_from = static_cast<LONGLONG>(std::llround(std::max(seconds, 0.0) * kTicks));
        PROPVARIANT to{};
        to.vt = VT_I8;
        to.hVal.QuadPart = std::max<LONGLONG>(0, m_from - kRunUp);
        if (const HRESULT hr = m_reader->SetCurrentPosition(GUID_NULL, to); FAILED(hr))
        {
            // Past the end of the sound (the picture may be longer): there is nothing there.
            m_over = true;
        }
        return true;
    }

private:
    HRESULT ask(const GUID& subtype)
    {
        wil::com_ptr_nothrow<IMFMediaType> type;
        RETURN_IF_FAILED_EXPECTED(MFCreateMediaType(type.put()));
        RETURN_IF_FAILED_EXPECTED(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio));
        RETURN_IF_FAILED_EXPECTED(type->SetGUID(MF_MT_SUBTYPE, subtype));
        if (subtype == MFAudioFormat_PCM)
        {
            RETURN_IF_FAILED_EXPECTED(type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16));
        }
        return m_reader->SetCurrentMediaType(kSoundStream, nullptr, type.get());
    }

    [[nodiscard]] Result<void> formatNow()
    {
        wil::com_ptr_nothrow<IMFMediaType> type;
        GUID subtype{};
        UINT32 rate = 0;
        UINT32 channels = 0;
        UINT32 bits = 0;
        if (FAILED(m_reader->GetCurrentMediaType(kSoundStream, type.put())) ||
            FAILED(type->GetGUID(MF_MT_SUBTYPE, &subtype)) ||
            FAILED(type->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate)) ||
            FAILED(type->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels)) || rate < 4'000 || rate > 384'000 ||
            channels == 0 || channels > kMostChannels)
        {
            return fail(ErrorCode::InvalidData, "the video's sound has no usable format");
        }
        type->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &bits);
        m_floats = subtype == MFAudioFormat_Float;
        if (bits != (m_floats ? 32U : 16U))
        {
            return fail(ErrorCode::InvalidData, "the video's sound has no usable format");
        }
        if (m_rate != 0.0 && m_rate != static_cast<double>(rate))
        {
            return fail(ErrorCode::InvalidData, "the video's sound changes its rate");
        }
        m_rate = rate;
        m_channels = channels;
        return {};
    }

    // The next piece of the file that is not before m_from. False: the end, or it broke.
    bool next()
    {
        m_ready.clear();
        m_given = 0;
        while (!m_over && m_ready.empty())
        {
            DWORD stream = 0;
            DWORD flags = 0;
            LONGLONG time = 0;
            wil::com_ptr_nothrow<IMFSample> sample;
            if (FAILED(m_reader->ReadSample(kSoundStream, 0, &stream, &flags, &time, sample.put())) ||
                (flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR)) != 0 ||
                ((flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) != 0 && !formatNow()))
            {
                m_over = true;
                break;
            }
            wil::com_ptr_nothrow<IMFMediaBuffer> buffer;
            BYTE* bytes = nullptr;
            DWORD length = 0;
            if (!sample || FAILED(sample->ConvertToContiguousBuffer(buffer.put())) ||
                FAILED(buffer->Lock(&bytes, nullptr, &length)))
            {
                continue; // a gap in the stream
            }
            const auto unlock = wil::scope_exit([&] { buffer->Unlock(); });
            const std::size_t count = length / (m_floats ? sizeof(float) : sizeof(std::int16_t));
            m_samples.resize(count);
            if (m_floats)
            {
                std::memcpy(m_samples.data(), bytes, count * sizeof(float));
            }
            else
            {
                for (std::size_t i = 0; i < count; ++i)
                {
                    std::int16_t value = 0;
                    std::memcpy(&value, bytes + (i * sizeof(value)), sizeof(value));
                    m_samples[i] = static_cast<float>(value) / 32'768.0F;
                }
            }
            const std::size_t frames = count / m_channels;
            // A seek lands on the piece before: what of it is too early is left out.
            const double early = static_cast<double>(m_from - time) / kTicks * m_rate;
            const std::size_t skip =
                early > 0.0 ? std::min(frames, static_cast<std::size_t>(std::llround(early))) : 0;
            toStereo(m_samples.data() + (skip * m_channels), m_channels, frames - skip, m_ready);
        }
        return !m_ready.empty();
    }

    wil::com_ptr_nothrow<IMFSourceReader> m_reader;
    double m_rate = 0.0;
    UINT32 m_channels = 0;
    bool m_floats = true;
    bool m_over = false;
    LONGLONG m_from = 0;
    std::vector<float> m_samples; // as the decoder gives them
    std::vector<float> m_ready;   // stereo
    std::size_t m_given = 0;
};

} // namespace

Result<std::unique_ptr<video::SoundSource>> openVideoSound(const std::filesystem::path& file)
{
    auto sound = std::make_unique<VideoSound>();
    if (auto opened = sound->open(file); !opened)
    {
        return std::unexpected(std::move(opened.error()));
    }
    return sound;
}

Result<bool> videoHasSound(const std::filesystem::path& file)
{
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const auto leave = wil::scope_exit([com] {
        if (SUCCEEDED(com))
        {
            CoUninitialize();
        }
    });
    if (const HRESULT hr = MFStartup(MF_VERSION, MFSTARTUP_LITE); FAILED(hr))
    {
        return std::unexpected(platform::hresultError(hr, "start Media Foundation"));
    }
    const auto over = wil::scope_exit([] { MFShutdown(); });
    const auto sound = openVideoSound(file);
    if (sound)
    {
        return true;
    }
    if (sound.error().code() == ErrorCode::Unsupported)
    {
        return false;
    }
    return std::unexpected(sound.error());
}

} // namespace rmw::audio

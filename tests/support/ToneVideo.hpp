#pragma once

#include <windows.h>

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wil/com.h>
#include <wil/result.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <numbers>

// A small made-up MP4 for the tests: a gray picture that gets lighter and, unless `tone` is 0, a tone of so
// many hertz in its sound track, half as loud as can be. With Windows' own encoders.
namespace rmw::test
{

inline HRESULT writeToneVideo(const wchar_t* path, double seconds, double tone, UINT32 rate = 48'000)
{
    constexpr UINT32 kWidth = 320;
    constexpr UINT32 kHeight = 180;
    constexpr UINT32 kFps = 30;
    wil::com_ptr_nothrow<IMFSinkWriter> writer;
    RETURN_IF_FAILED(MFCreateSinkWriterFromURL(path, nullptr, nullptr, writer.put()));
    const auto picture = [&](const GUID& subtype, wil::com_ptr_nothrow<IMFMediaType>& type) {
        RETURN_IF_FAILED(MFCreateMediaType(type.put()));
        type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        type->SetGUID(MF_MT_SUBTYPE, subtype);
        type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        MFSetAttributeSize(type.get(), MF_MT_FRAME_SIZE, kWidth, kHeight);
        MFSetAttributeRatio(type.get(), MF_MT_FRAME_RATE, kFps, 1);
        return MFSetAttributeRatio(type.get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    };
    const auto sound = [&](const GUID& subtype, UINT32 bytes, UINT32 align,
                           wil::com_ptr_nothrow<IMFMediaType>& type) {
        RETURN_IF_FAILED(MFCreateMediaType(type.put()));
        type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        type->SetGUID(MF_MT_SUBTYPE, subtype);
        type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, rate);
        type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
        type->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, align);
        return type->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, bytes);
    };
    wil::com_ptr_nothrow<IMFMediaType> h264;
    wil::com_ptr_nothrow<IMFMediaType> rgb;
    DWORD pictures = 0;
    RETURN_IF_FAILED(picture(MFVideoFormat_H264, h264));
    h264->SetUINT32(MF_MT_AVG_BITRATE, 300'000);
    RETURN_IF_FAILED(writer->AddStream(h264.get(), &pictures));
    RETURN_IF_FAILED(picture(MFVideoFormat_RGB32, rgb));
    rgb->SetUINT32(MF_MT_DEFAULT_STRIDE, kWidth * 4);
    RETURN_IF_FAILED(writer->SetInputMediaType(pictures, rgb.get(), nullptr));
    DWORD sounds = 0;
    if (tone > 0.0)
    {
        wil::com_ptr_nothrow<IMFMediaType> aac;
        wil::com_ptr_nothrow<IMFMediaType> pcm;
        RETURN_IF_FAILED(sound(MFAudioFormat_AAC, 20'000, 1, aac));
        RETURN_IF_FAILED(writer->AddStream(aac.get(), &sounds));
        RETURN_IF_FAILED(sound(MFAudioFormat_PCM, rate * 4, 4, pcm));
        RETURN_IF_FAILED(writer->SetInputMediaType(sounds, pcm.get(), nullptr));
    }
    RETURN_IF_FAILED(writer->BeginWriting());
    const auto add = [&](DWORD stream, DWORD bytes, double at, double lasts, const auto& draw) {
        wil::com_ptr_nothrow<IMFMediaBuffer> buffer;
        wil::com_ptr_nothrow<IMFSample> sample;
        BYTE* data = nullptr;
        RETURN_IF_FAILED(MFCreateMemoryBuffer(bytes, buffer.put()));
        RETURN_IF_FAILED(buffer->Lock(&data, nullptr, nullptr));
        draw(data);
        buffer->Unlock();
        buffer->SetCurrentLength(bytes);
        RETURN_IF_FAILED(MFCreateSample(sample.put()));
        sample->AddBuffer(buffer.get());
        sample->SetSampleTime(std::llround(at * 1e7));
        sample->SetSampleDuration(std::llround(lasts * 1e7));
        return writer->WriteSample(stream, sample.get());
    };
    const auto frames = static_cast<UINT32>(std::lround(seconds * kFps));
    const auto all = static_cast<std::int64_t>(std::llround(seconds * rate));
    std::int64_t done = 0;
    for (UINT32 frame = 0; frame < frames; ++frame)
    {
        RETURN_IF_FAILED(add(pictures, kWidth * kHeight * 4, static_cast<double>(frame) / kFps, 1.0 / kFps,
                             [&](BYTE* data) {
                                 std::memset(data, static_cast<int>(40 + (150 * frame / frames)),
                                             static_cast<std::size_t>(kWidth) * kHeight * 4);
                             }));
        const auto until = tone > 0.0 ? all * (frame + 1) / frames : 0;
        if (const auto count = until - done; count > 0)
        {
            RETURN_IF_FAILED(add(sounds, static_cast<DWORD>(count * 4), static_cast<double>(done) / rate,
                                 static_cast<double>(count) / rate, [&](BYTE* data) {
                                     for (std::int64_t i = 0; i < count; ++i)
                                     {
                                         const double t = static_cast<double>(done + i) / rate;
                                         const auto value = static_cast<std::int16_t>(std::lround(
                                             16'000.0 * std::sin(2.0 * std::numbers::pi * tone * t)));
                                         std::memcpy(data + (i * 4), &value, 2);
                                         std::memcpy(data + (i * 4) + 2, &value, 2);
                                     }
                                 }));
            done = until;
        }
    }
    return writer->Finalize();
}

} // namespace rmw::test

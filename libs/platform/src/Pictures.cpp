#include "rmw/platform/Pictures.hpp"

#include "rmw/platform/WinError.hpp"

#include <windows.h>

#include <wil/com.h>

#include <shlwapi.h>
#include <wincodec.h>

#include <algorithm>
#include <array>

namespace rmw::platform
{

Result<OpenedPicture> openPicture(std::span<const std::byte> file, std::uint32_t enough)
{
    constexpr std::uint32_t kLargest = 16'384;
    if (file.empty() || file.size() > (std::size_t{64} << 20) || enough == 0)
    {
        return fail(ErrorCode::InvalidArgument, "no picture to open");
    }
    const auto factory = wil::CoCreateInstanceNoThrow<IWICImagingFactory>(CLSID_WICImagingFactory);
    wil::com_ptr_nothrow<IStream> stream;
    stream.attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(file.data()), static_cast<UINT>(file.size())));
    if (!factory || !stream)
    {
        return fail(ErrorCode::System, "Windows does not open pictures");
    }
    // The two kinds a model may have, and no other codec of this PC.
    wil::com_ptr_nothrow<IWICBitmapDecoder> decoder;
    const bool png = file.size() > 4 && file[1] == std::byte{'P'} && file[2] == std::byte{'N'};
    HRESULT hr = factory->CreateDecoder(png ? GUID_ContainerFormatPng : GUID_ContainerFormatJpeg, nullptr, &decoder);
    hr = SUCCEEDED(hr) ? decoder->Initialize(stream.get(), WICDecodeMetadataCacheOnDemand) : hr;
    wil::com_ptr_nothrow<IWICBitmapFrameDecode> frame;
    hr = SUCCEEDED(hr) ? decoder->GetFrame(0, &frame) : hr;
    UINT width = 0;
    UINT height = 0;
    hr = SUCCEEDED(hr) ? frame->GetSize(&width, &height) : hr;
    if (FAILED(hr))
    {
        return std::unexpected(hresultError(hr, "open a picture"));
    }
    if (width == 0 || height == 0 || width > kLargest || height > kLargest)
    {
        return fail(ErrorCode::LimitExceeded, "the picture is too large");
    }
    wil::com_ptr_nothrow<IWICBitmapSource> source = frame.try_query<IWICBitmapSource>();
    OpenedPicture picture;
    const UINT longest = std::max(width, height);
    picture.width = longest > enough ? std::max(1U, width * enough / longest) : width;
    picture.height = longest > enough ? std::max(1U, height * enough / longest) : height;
    if (longest > enough)
    {
        wil::com_ptr_nothrow<IWICBitmapScaler> scaler;
        hr = factory->CreateBitmapScaler(&scaler);
        hr = SUCCEEDED(hr)
                 ? scaler->Initialize(source.get(), picture.width, picture.height, WICBitmapInterpolationModeFant)
                 : hr;
        source = SUCCEEDED(hr) ? scaler.try_query<IWICBitmapSource>() : source;
    }
    wil::com_ptr_nothrow<IWICFormatConverter> converter;
    hr = SUCCEEDED(hr) ? factory->CreateFormatConverter(&converter) : hr;
    hr = SUCCEEDED(hr) ? converter->Initialize(source.get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone,
                                               nullptr, 0.0, WICBitmapPaletteTypeCustom)
                       : hr;
    picture.bgra.resize(static_cast<std::size_t>(picture.width) * picture.height);
    hr = SUCCEEDED(hr) ? converter->CopyPixels(nullptr, picture.width * 4, static_cast<UINT>(picture.bgra.size() * 4),
                                               reinterpret_cast<BYTE*>(picture.bgra.data()))
                       : hr;
    if (FAILED(hr))
    {
        return std::unexpected(hresultError(hr, "open a picture"));
    }
    return picture;
}

} // namespace rmw::platform

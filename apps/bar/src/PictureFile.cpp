#include "Pictures.hpp"

#include "rmw/base/Log.hpp"

#include <windows.h>

#include <wil/com.h>
#include <wincodec.h>

#include <objbase.h>

#include <algorithm>
#include <cmath>
#include <system_error>
#include <thread>
#include <utility>

// Reading pictures (Windows Imaging). Apart from Pictures.cpp, which tools/preview uses without Windows.
namespace rmw::barapp
{
namespace
{

// How the camera was held (EXIF): what turns the picture upright.
WICBitmapTransformOptions uprightOf(IWICBitmapFrameDecode& frame)
{
    wil::com_ptr_nothrow<IWICMetadataQueryReader> metadata;
    PROPVARIANT value;
    PropVariantInit(&value);
    USHORT turn = 1;
    if (SUCCEEDED(frame.GetMetadataQueryReader(metadata.put())) &&
        SUCCEEDED(metadata->GetMetadataByName(L"/app1/ifd/{ushort=274}", &value)) && value.vt == VT_UI2)
    {
        turn = value.uiVal;
    }
    PropVariantClear(&value);
    switch (turn)
    {
    case 3:
        return WICBitmapTransformRotate180;
    case 6:
        return WICBitmapTransformRotate90;
    case 8:
        return WICBitmapTransformRotate270;
    default:
        return WICBitmapTransformRotate0;
    }
}

providers::IconPixels read(const std::wstring& file, int width, int height)
{
    wil::com_ptr_nothrow<IWICImagingFactory> wic;
    wil::com_ptr_nothrow<IWICBitmapDecoder> decoder;
    wil::com_ptr_nothrow<IWICBitmapFrameDecode> frame;
    wil::com_ptr_nothrow<IWICBitmapScaler> scaler;
    wil::com_ptr_nothrow<IWICBitmapFlipRotator> turner;
    wil::com_ptr_nothrow<IWICFormatConverter> converter;
    UINT fullWidth = 0;
    UINT fullHeight = 0;
    constexpr UINT kMaxSide = 30'000;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(wic.put()))) ||
        FAILED(wic->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ,
                                              WICDecodeMetadataCacheOnDemand, decoder.put())) ||
        FAILED(decoder->GetFrame(0, frame.put())) || FAILED(frame->GetSize(&fullWidth, &fullHeight)) ||
        fullWidth == 0 || fullHeight == 0 || fullWidth > kMaxSide || fullHeight > kMaxSide)
    {
        return {};
    }
    const WICBitmapTransformOptions upright = uprightOf(*frame);
    const bool sideways = upright == WICBitmapTransformRotate90 || upright == WICBitmapTransformRotate270;
    // Large enough to cover what it is wanted for, once upright.
    const double needX = static_cast<double>(sideways ? height : width) / fullWidth;
    const double needY = static_cast<double>(sideways ? width : height) / fullHeight;
    const double scale = std::min(1.0, std::max(needX, needY));
    const auto scaledWidth = std::max(1U, static_cast<UINT>(std::ceil(fullWidth * scale)));
    const auto scaledHeight = std::max(1U, static_cast<UINT>(std::ceil(fullHeight * scale)));
    UINT shownWidth = 0;
    UINT shownHeight = 0;
    if (FAILED(wic->CreateBitmapScaler(scaler.put())) ||
        FAILED(scaler->Initialize(frame.get(), scaledWidth, scaledHeight, WICBitmapInterpolationModeFant)) ||
        FAILED(wic->CreateBitmapFlipRotator(turner.put())) ||
        FAILED(turner->Initialize(scaler.get(), upright)) ||
        FAILED(turner->GetSize(&shownWidth, &shownHeight)) ||
        FAILED(wic->CreateFormatConverter(converter.put())) ||
        FAILED(converter->Initialize(turner.get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
                                     nullptr, 0.0, WICBitmapPaletteTypeMedianCut)))
    {
        return {};
    }
    providers::IconPixels out;
    out.width = static_cast<int>(shownWidth);
    out.height = static_cast<int>(shownHeight);
    out.rgba.resize(static_cast<std::size_t>(shownWidth) * shownHeight * 4);
    if (FAILED(converter->CopyPixels(nullptr, shownWidth * 4, static_cast<UINT>(out.rgba.size()),
                                     out.rgba.data())))
    {
        return {};
    }
    return cropped(out, width, height);
}

} // namespace

std::vector<std::uint8_t> coverPicture(const std::wstring& file, int width, int height)
{
    wil::com_ptr_nothrow<IWICImagingFactory> wic;
    wil::com_ptr_nothrow<IWICBitmapDecoder> decoder;
    wil::com_ptr_nothrow<IWICBitmapFrameDecode> frame;
    wil::com_ptr_nothrow<IWICBitmapScaler> scaler;
    wil::com_ptr_nothrow<IWICBitmapFlipRotator> turner;
    wil::com_ptr_nothrow<IWICBitmapClipper> clipper;
    wil::com_ptr_nothrow<IWICFormatConverter> converter;
    UINT fullWidth = 0;
    UINT fullHeight = 0;
    constexpr UINT kMaxSide = 30'000;
    if (width <= 0 || height <= 0 ||
        FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(wic.put()))) ||
        FAILED(wic->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ,
                                              WICDecodeMetadataCacheOnDemand, decoder.put())) ||
        FAILED(decoder->GetFrame(0, frame.put())) || FAILED(frame->GetSize(&fullWidth, &fullHeight)) ||
        fullWidth == 0 || fullHeight == 0 || fullWidth > kMaxSide || fullHeight > kMaxSide)
    {
        return {};
    }
    const WICBitmapTransformOptions upright = uprightOf(*frame);
    const bool sideways = upright == WICBitmapTransformRotate90 || upright == WICBitmapTransformRotate270;
    const double scale = std::max(static_cast<double>(sideways ? height : width) / fullWidth,
                                  static_cast<double>(sideways ? width : height) / fullHeight);
    // (Never smaller than what is cut out of it, whatever the rounding says.)
    const auto scaledWidth = std::max(static_cast<UINT>(sideways ? height : width),
                                      static_cast<UINT>(std::lround(fullWidth * scale)));
    const auto scaledHeight = std::max(static_cast<UINT>(sideways ? width : height),
                                       static_cast<UINT>(std::lround(fullHeight * scale)));
    const int shownWidth = static_cast<int>(sideways ? scaledHeight : scaledWidth);
    const int shownHeight = static_cast<int>(sideways ? scaledWidth : scaledHeight);
    const WICRect middle{(shownWidth - width) / 2, (shownHeight - height) / 2, width, height};
    const UINT stride = static_cast<UINT>(width) * 3;
    std::vector<std::uint8_t> out(static_cast<std::size_t>(stride) * static_cast<std::size_t>(height));
    if (FAILED(wic->CreateBitmapScaler(scaler.put())) ||
        FAILED(scaler->Initialize(frame.get(), scaledWidth, scaledHeight, WICBitmapInterpolationModeFant)) ||
        FAILED(wic->CreateBitmapFlipRotator(turner.put())) ||
        FAILED(turner->Initialize(scaler.get(), upright)) ||
        FAILED(wic->CreateBitmapClipper(clipper.put())) ||
        FAILED(clipper->Initialize(turner.get(), &middle)) ||
        FAILED(wic->CreateFormatConverter(converter.put())) ||
        FAILED(converter->Initialize(clipper.get(), GUID_WICPixelFormat24bppBGR, WICBitmapDitherTypeNone,
                                     nullptr, 0.0, WICBitmapPaletteTypeMedianCut)) ||
        FAILED(converter->CopyPixels(nullptr, stride, static_cast<UINT>(out.size()), out.data())))
    {
        return {};
    }
    return out;
}

void loadPicture(std::wstring file, int width, int height, std::function<void(providers::IconPixels)> done)
{
    try
    {
        std::thread([file = std::move(file), width, height, done = std::move(done)]() mutable {
            providers::IconPixels pixels;
            const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            try
            {
                pixels = read(file, width, height);
            }
            catch (const std::exception& e)
            {
                log::warn("a picture: {}", e.what());
            }
            if (SUCCEEDED(com))
            {
                CoUninitialize();
            }
            slint::invoke_from_event_loop(
                [pixels = std::move(pixels), done = std::move(done)]() mutable { done(std::move(pixels)); });
        }).detach();
    }
    catch (const std::system_error& e)
    {
        log::warn("a picture: no thread: {}", e.what());
    }
}

} // namespace rmw::barapp

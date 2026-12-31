// rmw-rice-art — the official rices' pictures and video loops (docs/11), drawn from code: original
// art, nothing downloaded. Pictures.cpp says what each picture is; here Direct2D draws it (with its
// blur, for the shadows), WIC writes the PNGs and Media Foundation encodes the H.264 loops (Windows'
// own encoder). Their pointers need no files: the app draws them (CursorArt.cpp). Run by the `rices`
// build target:
//
//   rmw-rice-art <rice> <folder> [--quick]
//
// writes <folder>\assets\... for one of the rices in recipes(). --quick: small pictures and no videos
// (for a look while drawing).
//
//   rmw-rice-art --icon <folder>
//
// writes the app's icon (rmw.ico and icon.png), as apps\resources keeps it.

#include "Pictures.hpp"
#include "Scenes.hpp"

#include <windows.h>

#include <d3d11.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wil/com.h>
#include <wil/resource.h>
#include <wil/result.h>
#include <wincodec.h>

#include <codecapi.h>
#include <d2d1_1.h>
#include <d2d1effects.h>
#include <dwrite.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace
{

namespace art = rmw::art;
namespace fs = std::filesystem;
using wil::com_ptr;

using art::Color;
using art::hex;
using art::kPi;
using art::kTau;
using art::Stop;

D2D1_COLOR_F d2d(Color c)
{
    return {c.r, c.g, c.b, c.a};
}

// ---- drawing ----------------------------------------------------------------------------------------

// Direct2D on a Direct3D device (the GPU, or WARP when there is none): its effects (the blur of
// the glows) need a device context.
struct Gpu
{
    com_ptr<ID3D11Device> d3d;
    com_ptr<ID2D1Factory1> factory;
    com_ptr<ID2D1Device> device;
    com_ptr<ID2D1DeviceContext> dc;
    com_ptr<IDWriteFactory> write;
    com_ptr<IWICImagingFactory> wic;
    com_ptr<ID2D1Effect> blur;

    Gpu()
    {
        const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0,
                                            D3D_FEATURE_LEVEL_10_0};
        HRESULT hr = E_FAIL;
        for (const auto driver : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP})
        {
            hr = D3D11CreateDevice(nullptr, driver, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels,
                                   static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION, d3d.put(),
                                   nullptr, nullptr);
            if (SUCCEEDED(hr))
            {
                break;
            }
        }
        THROW_IF_FAILED(hr);
        THROW_IF_FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.put()));
        THROW_IF_FAILED(factory->CreateDevice(d3d.query<IDXGIDevice>().get(), device.put()));
        THROW_IF_FAILED(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, dc.put()));
        THROW_IF_FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                            reinterpret_cast<IUnknown**>(write.put())));
        THROW_IF_FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                         IID_PPV_ARGS(wic.put())));
        THROW_IF_FAILED(dc->CreateEffect(CLSID_D2D1GaussianBlur, blur.put()));
        THROW_IF_FAILED(blur->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD));
        THROW_IF_FAILED(
            blur->SetValue(D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION, D2D1_GAUSSIANBLUR_OPTIMIZATION_QUALITY));
    }
};

// What one picture is drawn on: a target, a layer for the glows, a copy the CPU reads.
class Surface : public art::Canvas
{
public:
    Surface(Gpu& gpu, UINT width, UINT height)
        : m_gpu(gpu)
        , m_width(width)
        , m_height(height)
    {
        const D2D1_SIZE_U size{width, height};
        const D2D1_PIXEL_FORMAT format{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED};
        const D2D1_BITMAP_PROPERTIES1 target{format, 96, 96, D2D1_BITMAP_OPTIONS_TARGET, nullptr};
        THROW_IF_FAILED(gpu.dc->CreateBitmap(size, nullptr, 0, target, m_target.put()));
        THROW_IF_FAILED(gpu.dc->CreateBitmap(size, nullptr, 0, target, m_layer.put()));
        const D2D1_BITMAP_PROPERTIES1 readback{
            format, 96, 96, D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, nullptr};
        THROW_IF_FAILED(gpu.dc->CreateBitmap(size, nullptr, 0, readback, m_readback.put()));
    }

    ID2D1DeviceContext* dc() const { return m_gpu.dc.get(); }
    Gpu& gpu() const { return m_gpu; }
    float width() const { return static_cast<float>(m_width); }
    float height() const { return static_cast<float>(m_height); }

    // `units`: what follows is in the pictures' units; otherwise in pixels.
    void begin(Color clear, bool units = false)
    {
        dc()->SetTarget(m_target.get());
        dc()->BeginDraw();
        dc()->SetTransform(units ? D2D1::Matrix3x2F::Scale(scale(), scale()) : D2D1::Matrix3x2F::Identity());
        dc()->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        dc()->Clear(d2d(clear));
    }

    void end() { THROW_IF_FAILED(dc()->EndDraw()); }

    void fill(const art::Shape& shape, const art::Paint& paint) override
    {
        draw(shape, brushOf(paint).get());
    }

    // On a layer of its own, blurred, under what comes next.
    void shadow(const art::Shape& shape, float blur, Color color) override
    {
        dc()->SetTarget(m_layer.get());
        dc()->Clear(D2D1::ColorF(0, 0, 0, 0));
        draw(shape, brushOf(art::flat(color)).get());
        dc()->SetTarget(m_target.get());
        D2D1_MATRIX_3X2_F transform;
        dc()->GetTransform(&transform);
        dc()->SetTransform(D2D1::Matrix3x2F::Identity()); // the layer is in pixels already
        m_gpu.blur->SetInput(0, m_layer.get());
        THROW_IF_FAILED(m_gpu.blur->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, blur * scale()));
        dc()->DrawImage(m_gpu.blur.get(), D2D1_INTERPOLATION_MODE_LINEAR, D2D1_COMPOSITE_MODE_SOURCE_OVER);
        dc()->SetTransform(transform);
    }

    // The pixels drawn (premultiplied BGRA, top-down, `width * 4` bytes a row).
    std::vector<std::uint8_t> pixels()
    {
        THROW_IF_FAILED(m_readback->CopyFromBitmap(nullptr, m_target.get(), nullptr));
        D2D1_MAPPED_RECT mapped{};
        THROW_IF_FAILED(m_readback->Map(D2D1_MAP_OPTIONS_READ, &mapped));
        std::vector<std::uint8_t> out(static_cast<std::size_t>(m_width) * m_height * 4);
        for (UINT y = 0; y < m_height; ++y)
        {
            std::copy_n(mapped.bits + (static_cast<std::size_t>(y) * mapped.pitch),
                        static_cast<std::size_t>(m_width) * 4,
                        out.data() + (static_cast<std::size_t>(y) * m_width * 4));
        }
        THROW_IF_FAILED(m_readback->Unmap());
        return out;
    }

private:
    // Pictures are drawn in units of 1080 to the height (Canvas.hpp).
    [[nodiscard]] float scale() const { return height() / art::kHigh; }
    com_ptr<ID2D1Brush> brushOf(const art::Paint& paint) const;
    void draw(const art::Shape& shape, ID2D1Brush* brush) const;

    Gpu& m_gpu;
    UINT m_width;
    UINT m_height;
    com_ptr<ID2D1Bitmap1> m_target;
    com_ptr<ID2D1Bitmap1> m_layer;
    com_ptr<ID2D1Bitmap1> m_readback;
};

com_ptr<ID2D1SolidColorBrush> solid(ID2D1DeviceContext* dc, Color c)
{
    com_ptr<ID2D1SolidColorBrush> brush;
    THROW_IF_FAILED(dc->CreateSolidColorBrush(d2d(c), brush.put()));
    return brush;
}

com_ptr<ID2D1PathGeometry> path(ID2D1DeviceContext* dc, const std::function<void(ID2D1GeometrySink*)>& build)
{
    com_ptr<ID2D1Factory> factory;
    dc->GetFactory(factory.put());
    com_ptr<ID2D1PathGeometry> geometry;
    THROW_IF_FAILED(factory->CreatePathGeometry(geometry.put()));
    com_ptr<ID2D1GeometrySink> sink;
    THROW_IF_FAILED(geometry->Open(sink.put()));
    build(sink.get());
    THROW_IF_FAILED(sink->Close());
    return geometry;
}

com_ptr<ID2D1PathGeometry> polygon(ID2D1DeviceContext* dc, std::span<const D2D1_POINT_2F> points)
{
    return path(dc, [&](ID2D1GeometrySink* sink) {
        sink->BeginFigure(points[0], D2D1_FIGURE_BEGIN_FILLED);
        for (std::size_t i = 1; i < points.size(); ++i)
        {
            sink->AddLine(points[i]);
        }
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    });
}

com_ptr<ID2D1Brush> Surface::brushOf(const art::Paint& paint) const
{
    if (paint.stops.size() == 1)
    {
        return solid(dc(), paint.stops.front().color);
    }
    std::vector<D2D1_GRADIENT_STOP> stops;
    stops.reserve(paint.stops.size());
    for (const Stop& stop : paint.stops)
    {
        stops.push_back({stop.at, d2d(stop.color)});
    }
    com_ptr<ID2D1GradientStopCollection> collection;
    THROW_IF_FAILED(dc()->CreateGradientStopCollection(stops.data(), static_cast<UINT32>(stops.size()),
                                                       collection.put()));
    com_ptr<ID2D1LinearGradientBrush> brush;
    THROW_IF_FAILED(dc()->CreateLinearGradientBrush({{paint.from.x, paint.from.y}, {paint.to.x, paint.to.y}},
                                                    collection.get(), brush.put()));
    return brush;
}

void Surface::draw(const art::Shape& shape, ID2D1Brush* brush) const
{
    if (const auto* const ellipse = std::get_if<art::Ellipse>(&shape))
    {
        dc()->FillEllipse({{ellipse->center.x, ellipse->center.y}, ellipse->rx, ellipse->ry}, brush);
    }
    else if (const auto* const rect = std::get_if<art::RoundRect>(&shape))
    {
        const float radius = std::min({rect->radius, rect->width / 2, rect->height / 2});
        dc()->FillRoundedRectangle(
            {{rect->x, rect->y, rect->x + rect->width, rect->y + rect->height}, radius, radius}, brush);
    }
    else
    {
        std::vector<D2D1_POINT_2F> points;
        const auto& corners = std::get<art::Polygon>(shape);
        points.reserve(corners.size());
        std::ranges::transform(corners, std::back_inserter(points),
                               [](const art::Point& p) { return D2D1_POINT_2F{p.x, p.y}; });
        dc()->FillGeometry(polygon(dc(), points).get(), brush);
    }
}

// ---- files ------------------------------------------------------------------------------------------

void savePng(Surface& surface, const fs::path& file)
{
    auto pixels = surface.pixels();
    const auto width = static_cast<UINT>(surface.width());
    const auto height = static_cast<UINT>(surface.height());
    auto& wic = surface.gpu().wic;
    com_ptr<IWICStream> stream;
    THROW_IF_FAILED(wic->CreateStream(stream.put()));
    THROW_IF_FAILED(stream->InitializeFromFilename(file.c_str(), GENERIC_WRITE));
    com_ptr<IWICBitmapEncoder> encoder;
    THROW_IF_FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put()));
    THROW_IF_FAILED(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache));
    com_ptr<IWICBitmapFrameEncode> frame;
    THROW_IF_FAILED(encoder->CreateNewFrame(frame.put(), nullptr));
    THROW_IF_FAILED(frame->Initialize(nullptr));
    THROW_IF_FAILED(frame->SetSize(width, height));
    // Opaque pictures: no alpha in the file (smaller, and nothing to premultiply).
    WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
    THROW_IF_FAILED(frame->SetPixelFormat(&format));
    std::vector<std::uint8_t> rgb(static_cast<std::size_t>(width) * height * 3);
    for (std::size_t i = 0, j = 0; i < pixels.size(); i += 4, j += 3)
    {
        rgb[j] = pixels[i];
        rgb[j + 1] = pixels[i + 1];
        rgb[j + 2] = pixels[i + 2];
    }
    THROW_IF_FAILED(frame->WritePixels(height, width * 3, static_cast<UINT>(rgb.size()), rgb.data()));
    THROW_IF_FAILED(frame->Commit());
    THROW_IF_FAILED(encoder->Commit());
    std::wprintf(L"  %ls (%ux%u)\n", file.filename().c_str(), width, height);
}

// A painted scenery, as a JPEG of high quality: brush strokes and paper grain would make a PNG ten times as
// large, and look the same.
void saveJpeg(Gpu& gpu, const rmw::paint::Sheet& sheet, const fs::path& file)
{
    const auto width = static_cast<UINT>(sheet.width());
    const auto height = static_cast<UINT>(sheet.height());
    com_ptr<IWICStream> stream;
    THROW_IF_FAILED(gpu.wic->CreateStream(stream.put()));
    THROW_IF_FAILED(stream->InitializeFromFilename(file.c_str(), GENERIC_WRITE));
    com_ptr<IWICBitmapEncoder> encoder;
    THROW_IF_FAILED(gpu.wic->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, encoder.put()));
    THROW_IF_FAILED(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache));
    com_ptr<IWICBitmapFrameEncode> frame;
    com_ptr<IPropertyBag2> options;
    THROW_IF_FAILED(encoder->CreateNewFrame(frame.put(), options.put()));
    std::array<wchar_t, 13> name = {L"ImageQuality"};
    PROPBAG2 option{};
    option.pstrName = name.data();
    VARIANT quality;
    VariantInit(&quality);
    quality.vt = VT_R4;
    quality.fltVal = 0.91F;
    THROW_IF_FAILED(options->Write(1, &option, &quality));
    THROW_IF_FAILED(frame->Initialize(options.get()));
    THROW_IF_FAILED(frame->SetSize(width, height));
    WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
    THROW_IF_FAILED(frame->SetPixelFormat(&format));
    std::vector<std::uint8_t> bgr;
    bgr.reserve(static_cast<std::size_t>(width) * height * 3);
    const auto channel = [](float value) {
        return static_cast<std::uint8_t>((std::clamp(value, 0.0F, 1.0F) * 255.0F) + 0.5F);
    };
    for (int y = 0; y < sheet.height(); ++y)
    {
        for (const rmw::paint::Rgb& color : sheet.row(y))
        {
            bgr.push_back(channel(color.b));
            bgr.push_back(channel(color.g));
            bgr.push_back(channel(color.r));
        }
    }
    THROW_IF_FAILED(frame->WritePixels(height, width * 3, static_cast<UINT>(bgr.size()), bgr.data()));
    THROW_IF_FAILED(frame->Commit());
    THROW_IF_FAILED(encoder->Commit());
    std::wprintf(L"  %ls (%ux%u)\n", file.filename().c_str(), width, height);
}

// A seamless loop: frame f draws phase f / frames, so the last frame leads back to the first.
void saveLoop(Surface& surface, const fs::path& file, UINT fps, UINT seconds,
              const std::function<void(float)>& draw)
{
    const auto width = static_cast<UINT>(surface.width());
    const auto height = static_cast<UINT>(surface.height());
    com_ptr<IMFAttributes> attributes;
    THROW_IF_FAILED(MFCreateAttributes(attributes.put(), 1));
    THROW_IF_FAILED(attributes->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE));
    std::error_code ec;
    fs::remove(file, ec);
    com_ptr<IMFSinkWriter> writer;
    THROW_IF_FAILED(MFCreateSinkWriterFromURL(file.c_str(), nullptr, attributes.get(), writer.put()));
    com_ptr<IMFMediaType> output;
    THROW_IF_FAILED(MFCreateMediaType(output.put()));
    output->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    output->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
    output->SetUINT32(MF_MT_AVG_BITRATE, 8'000'000);
    output->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    output->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);
    MFSetAttributeSize(output.get(), MF_MT_FRAME_SIZE, width, height);
    MFSetAttributeRatio(output.get(), MF_MT_FRAME_RATE, fps, 1);
    MFSetAttributeRatio(output.get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    DWORD stream = 0;
    THROW_IF_FAILED(writer->AddStream(output.get(), &stream));
    com_ptr<IMFMediaType> input;
    THROW_IF_FAILED(MFCreateMediaType(input.put()));
    input->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    input->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    input->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    input->SetUINT32(MF_MT_DEFAULT_STRIDE, width * 4); // top-down
    MFSetAttributeSize(input.get(), MF_MT_FRAME_SIZE, width, height);
    MFSetAttributeRatio(input.get(), MF_MT_FRAME_RATE, fps, 1);
    MFSetAttributeRatio(input.get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    THROW_IF_FAILED(writer->SetInputMediaType(stream, input.get(), nullptr));
    THROW_IF_FAILED(writer->BeginWriting());

    const UINT frames = fps * seconds;
    const LONGLONG duration = 10'000'000LL / fps;
    const DWORD bytes = width * height * 4;
    for (UINT f = 0; f < frames; ++f)
    {
        draw(static_cast<float>(f) / static_cast<float>(frames));
        const auto pixels = surface.pixels();
        com_ptr<IMFMediaBuffer> buffer;
        THROW_IF_FAILED(MFCreateMemoryBuffer(bytes, buffer.put()));
        BYTE* data = nullptr;
        THROW_IF_FAILED(buffer->Lock(&data, nullptr, nullptr));
        std::copy(pixels.begin(), pixels.end(), data);
        THROW_IF_FAILED(buffer->Unlock());
        THROW_IF_FAILED(buffer->SetCurrentLength(bytes));
        com_ptr<IMFSample> sample;
        THROW_IF_FAILED(MFCreateSample(sample.put()));
        THROW_IF_FAILED(sample->AddBuffer(buffer.get()));
        THROW_IF_FAILED(sample->SetSampleTime(static_cast<LONGLONG>(f) * duration));
        THROW_IF_FAILED(sample->SetSampleDuration(duration));
        THROW_IF_FAILED(writer->WriteSample(stream, sample.get()));
    }
    THROW_IF_FAILED(writer->Finalize());
    std::wprintf(L"  %ls (%ux%u, %u s at %u fps)\n", file.filename().c_str(), width, height, seconds, fps);
}

void put16(std::vector<std::uint8_t>& out, std::uint32_t v)
{
    out.push_back(static_cast<std::uint8_t>(v & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((v >> 8U) & 0xFFU));
}

void put32(std::vector<std::uint8_t>& out, std::uint32_t v)
{
    put16(out, v & 0xFFFFU);
    put16(out, v >> 16U);
}

void writeBytes(const fs::path& file, std::span<const std::uint8_t> bytes)
{
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!out)
    {
        THROW_HR(E_FAIL);
    }
}

// ---- the app's icon ---------------------------------------------------------------------------------------

// The app's face, with the air Windows' own icons have around them.
void drawIcon(Surface& s)
{
    s.begin({0, 0, 0, 0}, true);
    const float air = s.width() < 32 ? 0 : art::kHigh * 0.04F; // the small ones need every pixel
    art::drawFace(s, {air, air}, art::kHigh - (2 * air));
    s.end();
}

// A PNG with its alpha (straight), in memory.
std::vector<std::uint8_t> pngWithAlpha(Surface& surface)
{
    auto pixels = surface.pixels();
    for (std::size_t i = 0; i < pixels.size(); i += 4)
    {
        const std::uint8_t a = pixels[i + 3];
        for (std::size_t c = 0; c < 3 && a != 0 && a != 255; ++c)
        {
            pixels[i + c] = static_cast<std::uint8_t>(std::min(255, (pixels[i + c] * 255 + (a / 2)) / a));
        }
    }
    const auto width = static_cast<UINT>(surface.width());
    const auto height = static_cast<UINT>(surface.height());
    auto& wic = surface.gpu().wic;
    com_ptr<IStream> stream;
    THROW_IF_FAILED(CreateStreamOnHGlobal(nullptr, TRUE, stream.put()));
    com_ptr<IWICBitmapEncoder> encoder;
    THROW_IF_FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put()));
    THROW_IF_FAILED(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache));
    com_ptr<IWICBitmapFrameEncode> frame;
    THROW_IF_FAILED(encoder->CreateNewFrame(frame.put(), nullptr));
    THROW_IF_FAILED(frame->Initialize(nullptr));
    THROW_IF_FAILED(frame->SetSize(width, height));
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    THROW_IF_FAILED(frame->SetPixelFormat(&format));
    THROW_IF_FAILED(frame->WritePixels(height, width * 4, static_cast<UINT>(pixels.size()), pixels.data()));
    THROW_IF_FAILED(frame->Commit());
    THROW_IF_FAILED(encoder->Commit());
    STATSTG stat{};
    THROW_IF_FAILED(stream->Stat(&stat, STATFLAG_NONAME));
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(stat.cbSize.QuadPart));
    const LARGE_INTEGER start{};
    THROW_IF_FAILED(stream->Seek(start, STREAM_SEEK_SET, nullptr));
    ULONG read = 0;
    THROW_IF_FAILED(stream->Read(bytes.data(), static_cast<ULONG>(bytes.size()), &read));
    return bytes;
}

// rmw.ico (PNG images, 16..256 px) and icon.png (256 px, for the window).
void saveIcon(Gpu& gpu, const fs::path& folder)
{
    constexpr std::array<UINT, 10> kSizes = {16, 20, 24, 32, 40, 48, 64, 96, 128, 256};
    std::vector<std::vector<std::uint8_t>> images;
    for (const UINT size : kSizes)
    {
        Surface s(gpu, size, size);
        drawIcon(s);
        images.push_back(pngWithAlpha(s));
    }
    std::vector<std::uint8_t> ico;
    put16(ico, 0);
    put16(ico, 1); // icon
    put16(ico, static_cast<std::uint32_t>(images.size()));
    std::uint32_t offset = 6 + (16 * static_cast<std::uint32_t>(images.size()));
    for (std::size_t i = 0; i < images.size(); ++i)
    {
        const UINT size = kSizes[i];
        ico.push_back(static_cast<std::uint8_t>(size >= 256 ? 0 : size));
        ico.push_back(static_cast<std::uint8_t>(size >= 256 ? 0 : size));
        ico.push_back(0);
        ico.push_back(0);
        put16(ico, 1);  // planes
        put16(ico, 32); // bits
        put32(ico, static_cast<std::uint32_t>(images[i].size()));
        put32(ico, offset);
        offset += static_cast<std::uint32_t>(images[i].size());
    }
    for (const auto& image : images)
    {
        ico.insert(ico.end(), image.begin(), image.end());
    }
    fs::create_directories(folder);
    writeBytes(folder / L"rmw.ico", ico);
    writeBytes(folder / L"icon.png", images.back());
    std::wprintf(L"  rmw.ico (%zu sizes), icon.png\n", images.size());
}

// ---- the rices --------------------------------------------------------------------------------------------

struct Recipe
{
    std::string_view id;
    void (*draw)(art::Canvas&, float); // null: no picture
    std::wstring picture;              // under assets\ ("" = none)
    std::wstring video;                // "" = none
    UINT videoSeconds;
};

std::vector<Recipe> recipes()
{
    return {
        {"diva-stage", art::drawDiva, L"diva-stage.png", L"diva-stage.mp4", 12},
        {"tokyo-midnight", art::drawTokyo, L"tokyo-midnight.png", L"tokyo-midnight.mp4", 8},
        {"sakura-dawn", art::drawSakura, L"sakura-dawn.png", L"", 0},
        {"mocha-kawaii", art::drawMocha, L"mocha-kawaii.png", L"", 0},
        {"blink", art::drawBlink, L"blink.png", L"blink.mp4", 12},
        {"fjord-frost", art::drawFjord, L"fjord-frost.png", L"", 0},
        {"matcha-garden", art::drawMatcha, L"matcha-garden.png", L"", 0},
        {"ember-pulse", art::drawEmber, L"ember-pulse.png", L"ember-pulse.mp4", 8},
        {"lilac-paper", art::drawLilac, L"lilac-paper.png", L"", 0},
        {"your-rice", nullptr, L"", L"", 0},
    };
}

int run(int argc, wchar_t** argv)
{
    if (argc < 3)
    {
        std::fputws(L"usage: rmw-rice-art <rice> <folder> [--quick]\n", stderr);
        return 2;
    }
    const std::wstring id(argv[1]);
    if (id == L"--icon")
    {
        Gpu gpu;
        saveIcon(gpu, argv[2]);
        return 0;
    }
    const fs::path assets = fs::path(argv[2]) / L"assets";
    const bool quick = argc > 3 && std::wstring_view(argv[3]) == L"--quick";
    const auto painted = std::ranges::find_if(rmw::paint::scenes(), [&](const rmw::paint::Scene& scene) {
        return std::wstring(scene.id.begin(), scene.id.end()) == id;
    });
    if (painted != rmw::paint::scenes().end())
    {
        fs::create_directories(assets);
        Gpu gpu;
        std::wprintf(L"%ls:\n", id.c_str());
        rmw::paint::Sheet sheet(quick ? 1280 : 3840, quick ? 720 : 2160);
        painted->paint(sheet);
        saveJpeg(gpu, sheet, assets / (id + L".jpg"));
        return 0;
    }
    const auto all = recipes();
    const auto recipe = std::ranges::find_if(
        all, [&](const Recipe& r) { return std::wstring(r.id.begin(), r.id.end()) == id; });
    if (recipe == all.end())
    {
        std::fwprintf(stderr, L"rmw-rice-art: unknown rice '%ls'\n", id.c_str());
        return 2;
    }
    fs::create_directories(assets);
    Gpu gpu;
    std::wprintf(L"%ls:\n", id.c_str());
    const auto draw = [&recipe](Surface& surface, float t) {
        surface.begin(hex(0x000000), true);
        recipe->draw(surface, t);
        surface.end();
    };
    if (!recipe->picture.empty())
    {
        // 4K: sharp on any monitor; Windows scales it down.
        Surface still(gpu, quick ? 1280 : 3840, quick ? 720 : 2160);
        draw(still, 0.0F);
        savePng(still, assets / recipe->picture);
    }
    if (!recipe->video.empty() && !quick)
    {
        Surface frame(gpu, 1920, 1080);
        saveLoop(frame, assets / recipe->video, 30, recipe->videoSeconds, [&](float t) { draw(frame, t); });
    }
    return 0;
}

} // namespace

int wmain(int argc, wchar_t** argv) // NOLINT(misc-use-internal-linkage): process entry point
{
    const auto com = wil::CoInitializeEx(COINIT_MULTITHREADED);
    THROW_IF_FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
    const auto stop = wil::scope_exit([] { MFShutdown(); });
    try
    {
        return run(argc, argv);
    }
    catch (const wil::ResultException& e)
    {
        std::fwprintf(stderr, L"rmw-rice-art: failed (0x%08X)\n", static_cast<unsigned>(e.GetErrorCode()));
        return 1;
    }
}

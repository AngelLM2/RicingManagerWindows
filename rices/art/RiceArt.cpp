// rmw-rice-art — the official rices' pictures, video loops and cursors (docs/11), drawn from code:
// original art, nothing downloaded. Pictures.cpp says what each picture is; here Direct2D draws it
// (with its blur, for the shadows), WIC writes the PNGs, Media Foundation encodes the H.264 loops
// (Windows' own encoder), and the cursors are written as .cur and .ani by hand. Run by the `rices`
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

#include <windows.h>

#include <d2d1_1.h>
#include <d2d1effects.h>
#include <codecapi.h>
#include <d3d11.h>
#include <dwrite.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wincodec.h>
#include <wil/com.h>
#include <wil/resource.h>
#include <wil/result.h>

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
        const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
        HRESULT hr = E_FAIL;
        for (const auto driver : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP})
        {
            hr = D3D11CreateDevice(nullptr, driver, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels,
                                   static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION, d3d.put(), nullptr,
                                   nullptr);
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
        THROW_IF_FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(wic.put())));
        THROW_IF_FAILED(dc->CreateEffect(CLSID_D2D1GaussianBlur, blur.put()));
        THROW_IF_FAILED(blur->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD));
        THROW_IF_FAILED(blur->SetValue(D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION, D2D1_GAUSSIANBLUR_OPTIMIZATION_QUALITY));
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
        const D2D1_BITMAP_PROPERTIES1 readback{format, 96, 96,
                                               D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, nullptr};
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

    void fill(const art::Shape& shape, const art::Paint& paint) override { draw(shape, brushOf(paint).get()); }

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
            std::copy_n(mapped.bits + (static_cast<std::size_t>(y) * mapped.pitch), static_cast<std::size_t>(m_width) * 4,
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
    THROW_IF_FAILED(dc()->CreateGradientStopCollection(stops.data(), static_cast<UINT32>(stops.size()), collection.put()));
    com_ptr<ID2D1LinearGradientBrush> brush;
    THROW_IF_FAILED(dc()->CreateLinearGradientBrush({{paint.from.x, paint.from.y}, {paint.to.x, paint.to.y}}, collection.get(),
                                                    brush.put()));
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
        dc()->FillRoundedRectangle({{rect->x, rect->y, rect->x + rect->width, rect->y + rect->height}, radius, radius}, brush);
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

void text(Surface& s, std::wstring_view what, const wchar_t* font, float size, D2D1_POINT_2F center, Color color,
          DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_BOLD, float angle = 0)
{
    com_ptr<IDWriteTextFormat> format;
    THROW_IF_FAILED(s.gpu().write->CreateTextFormat(font, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                                     DWRITE_FONT_STRETCH_NORMAL, size, L"ja-jp", format.put()));
    format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    D2D1_MATRIX_3X2_F before;
    s.dc()->GetTransform(&before);
    s.dc()->SetTransform(D2D1::Matrix3x2F::Rotation(angle, center) * before);
    const float box = size * static_cast<float>(what.size() + 2);
    s.dc()->DrawTextW(what.data(), static_cast<UINT32>(what.size()), format.get(),
                      {center.x - box, center.y - size, center.x + box, center.y + size}, solid(s.dc(), color).get(),
                      D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    s.dc()->SetTransform(before);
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

// A seamless loop: frame f draws phase f / frames, so the last frame leads back to the first.
void saveLoop(Surface& surface, const fs::path& file, UINT fps, UINT seconds, const std::function<void(float)>& draw)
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

// ---- cursors ----------------------------------------------------------------------------------------------

struct CursorStyle
{
    Color fill;
    Color outline;
    Color accent;
};

enum class Shape : std::uint8_t
{
    Arrow,
    Help,
    Working,
    Busy,
    Cross,
    Beam,
    Pen,
    No,
    SizeNS,
    SizeWE,
    SizeNWSE,
    SizeNESW,
    Move,
    Up,
    Hand,
    Pin,
    Person,
};

struct CursorSpec
{
    std::string_view role; // rice.toml [cursors.map] name
    std::string_view file;
    Shape shape;
    D2D1_POINT_2F hotspot; // in the 32-unit design grid
    bool animated;
};

constexpr std::array<CursorSpec, 17> kCursors = {{
    {"normal", "normal.cur", Shape::Arrow, {3, 2}, false},
    {"help", "help.cur", Shape::Help, {3, 2}, false},
    {"working", "working.ani", Shape::Working, {3, 2}, true},
    {"busy", "busy.ani", Shape::Busy, {16, 16}, true},
    {"precision", "precision.cur", Shape::Cross, {16, 16}, false},
    {"text", "text.cur", Shape::Beam, {16, 16}, false},
    {"handwriting", "handwriting.cur", Shape::Pen, {4, 28}, false},
    {"unavailable", "unavailable.cur", Shape::No, {16, 16}, false},
    {"vertical", "vertical.cur", Shape::SizeNS, {16, 16}, false},
    {"horizontal", "horizontal.cur", Shape::SizeWE, {16, 16}, false},
    {"diagonal1", "diagonal1.cur", Shape::SizeNWSE, {16, 16}, false},
    {"diagonal2", "diagonal2.cur", Shape::SizeNESW, {16, 16}, false},
    {"move", "move.cur", Shape::Move, {16, 16}, false},
    {"alternate", "alternate.cur", Shape::Up, {16, 3}, false},
    {"link", "link.cur", Shape::Hand, {12, 3}, false},
    {"location", "location.cur", Shape::Pin, {3, 2}, false},
    {"person", "person.cur", Shape::Person, {3, 2}, false},
}};

constexpr std::array<UINT, 4> kCursorSizes = {32, 48, 64, 96};
constexpr std::array<UINT, 3> kAniSizes = {32, 48, 64};
constexpr int kAniFrames = 12;

// One cursor picture in the 32-unit grid (the caller scales it); `t` turns the spinners.
void drawShape(Surface& s, Shape shape, const CursorStyle& style, float t)
{
    auto* dc = s.dc();
    const auto fill = solid(dc, style.fill);
    const auto line = solid(dc, style.outline);
    const auto accent = solid(dc, style.accent);
    com_ptr<ID2D1Factory> factory;
    dc->GetFactory(factory.put());
    com_ptr<ID2D1StrokeStyle> round;
    const D2D1_STROKE_STYLE_PROPERTIES props{D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                             D2D1_LINE_JOIN_ROUND, 10, D2D1_DASH_STYLE_SOLID, 0};
    THROW_IF_FAILED(factory->CreateStrokeStyle(props, nullptr, 0, round.put()));
    const float stroke = 1.6F;
    const auto outlined = [&](ID2D1Geometry* g, ID2D1Brush* inside = nullptr) {
        dc->FillGeometry(g, inside != nullptr ? inside : fill.get());
        dc->DrawGeometry(g, line.get(), stroke, round.get());
    };
    const auto arrow = [&](float scale = 1.0F) {
        const std::array<D2D1_POINT_2F, 7> points = {{{3, 2}, {3, 2 + (21 * scale)}, {3 + (5.2F * scale), 2 + (16.5F * scale)},
                                                      {3 + (9 * scale), 2 + (24.5F * scale)}, {3 + (12.5F * scale), 2 + (23 * scale)},
                                                      {3 + (8.8F * scale), 2 + (15 * scale)}, {3 + (15.5F * scale), 2 + (15 * scale)}}};
        outlined(polygon(dc, points).get());
    };
    // A double-headed arrow along +x, centered at (16,16), turned by `angle` degrees.
    const auto twoWay = [&](float angle) {
        const std::array<D2D1_POINT_2F, 10> points = {{{4, 16}, {10, 10}, {10, 14}, {22, 14}, {22, 10}, {28, 16}, {22, 22}, {22, 18}, {10, 18}, {10, 22}}};
        D2D1_MATRIX_3X2_F before;
        dc->GetTransform(&before);
        dc->SetTransform(D2D1::Matrix3x2F::Rotation(angle, {16, 16}) * before);
        outlined(polygon(dc, points).get());
        dc->SetTransform(before);
    };
    const auto spinner = [&](D2D1_POINT_2F center, float radius, float width) {
        dc->DrawEllipse({center, radius, radius}, line.get(), width + (2 * stroke));
        dc->DrawEllipse({center, radius, radius}, fill.get(), width);
        const float start = kTau * t;
        const float sweep = kPi * 0.65F;
        dc->DrawGeometry(path(dc, [&](ID2D1GeometrySink* sink) {
                             sink->BeginFigure({center.x + (radius * std::cos(start)), center.y + (radius * std::sin(start))}, D2D1_FIGURE_BEGIN_HOLLOW);
                             sink->AddArc({{center.x + (radius * std::cos(start + sweep)), center.y + (radius * std::sin(start + sweep))},
                                           {radius, radius}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL});
                             sink->EndFigure(D2D1_FIGURE_END_OPEN);
                         }).get(),
                         accent.get(), width, round.get());
    };
    switch (shape)
    {
    case Shape::Arrow:
        arrow();
        break;
    case Shape::Help:
        arrow(0.9F);
        dc->FillEllipse({{24, 22}, 7, 7}, accent.get());
        dc->DrawEllipse({{24, 22}, 7, 7}, line.get(), stroke);
        text(s, L"?", L"Segoe UI", 11, {24, 22}, style.outline);
        break;
    case Shape::Working:
        arrow(0.85F);
        spinner({23, 23}, 5.5F, 2.6F);
        break;
    case Shape::Busy:
        spinner({16, 16}, 10, 4.2F);
        break;
    case Shape::Cross:
        for (const auto& [a, b] : {std::pair<D2D1_POINT_2F, D2D1_POINT_2F>{{16, 3}, {16, 12}}, {{16, 20}, {16, 29}}, {{3, 16}, {12, 16}}, {{20, 16}, {29, 16}}})
        {
            dc->DrawLine(a, b, line.get(), 2.0F + (2 * stroke), round.get());
            dc->DrawLine(a, b, fill.get(), 2.0F, round.get());
        }
        dc->FillEllipse({{16, 16}, 1.6F, 1.6F}, accent.get());
        break;
    case Shape::Beam:
        for (ID2D1Brush* brush : {static_cast<ID2D1Brush*>(line.get()), static_cast<ID2D1Brush*>(fill.get())})
        {
            const float wide = brush == line.get() ? 2.0F + (2 * stroke) : 2.0F;
            dc->DrawLine({16, 6}, {16, 26}, brush, wide, round.get());
            dc->DrawLine({12, 5}, {20, 5}, brush, wide, round.get());
            dc->DrawLine({12, 27}, {20, 27}, brush, wide, round.get());
        }
        break;
    case Shape::Pen:
    {
        const std::array<D2D1_POINT_2F, 5> pen = {{{4, 28}, {6, 21}, {22, 5}, {27, 10}, {11, 26}}};
        outlined(polygon(dc, pen).get());
        const std::array<D2D1_POINT_2F, 3> nib = {{{4, 28}, {6, 21}, {11, 26}}};
        outlined(polygon(dc, nib).get(), accent.get());
        break;
    }
    case Shape::No:
        dc->DrawEllipse({{16, 16}, 11, 11}, line.get(), 3.0F + (2 * stroke));
        dc->DrawLine({8.5F, 23.5F}, {23.5F, 8.5F}, line.get(), 3.0F + (2 * stroke));
        dc->DrawEllipse({{16, 16}, 11, 11}, accent.get(), 3.0F);
        dc->DrawLine({8.5F, 23.5F}, {23.5F, 8.5F}, accent.get(), 3.0F);
        break;
    case Shape::SizeNS:
        twoWay(90);
        break;
    case Shape::SizeWE:
        twoWay(0);
        break;
    case Shape::SizeNWSE:
        twoWay(45);
        break;
    case Shape::SizeNESW:
        twoWay(-45);
        break;
    case Shape::Move:
    {
        const std::array<D2D1_POINT_2F, 20> points = {{{16, 2}, {21, 7}, {18, 7}, {18, 14}, {25, 14}, {25, 11}, {30, 16}, {25, 21}, {25, 18}, {18, 18},
                                                       {18, 25}, {21, 25}, {16, 30}, {11, 25}, {14, 25}, {14, 18}, {7, 18}, {7, 21}, {2, 16}, {7, 11}}};
        auto g = path(dc, [&](ID2D1GeometrySink* sink) {
            sink->BeginFigure(points[0], D2D1_FIGURE_BEGIN_FILLED);
            for (std::size_t i = 1; i < points.size(); ++i)
            {
                sink->AddLine(points[i]);
            }
            sink->AddLine({7, 14});
            sink->AddLine({14, 14});
            sink->AddLine({14, 7});
            sink->AddLine({11, 7});
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        });
        outlined(g.get());
        break;
    }
    case Shape::Up:
    {
        const std::array<D2D1_POINT_2F, 7> points = {{{16, 3}, {25, 13}, {19, 13}, {19, 28}, {13, 28}, {13, 13}, {7, 13}}};
        outlined(polygon(dc, points).get());
        break;
    }
    case Shape::Hand:
    {
        // A pointing hand: the index finger up, three folded fingers, the thumb.
        auto g = path(dc, [](ID2D1GeometrySink* sink) {
            sink->BeginFigure({10, 4.5F}, D2D1_FIGURE_BEGIN_FILLED);
            sink->AddArc({{14, 4.5F}, {2, 2}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL});
            sink->AddLine({14, 13});
            sink->AddArc({{18, 13.5F}, {2, 2}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL});
            sink->AddArc({{22, 14.5F}, {2, 2}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL});
            sink->AddArc({{26, 16}, {2, 2}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL});
            sink->AddLine({26, 22});
            sink->AddBezier({{26, 27}, {23, 30}, {18, 30}});
            sink->AddLine({15, 30});
            sink->AddBezier({{11, 30}, {9, 28}, {7, 24}});
            sink->AddLine({4, 18.5F});
            sink->AddArc({{7.5F, 16.5F}, {2, 2}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL});
            sink->AddLine({10, 19});
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        });
        outlined(g.get());
        dc->DrawLine({18, 15.5F}, {18, 19}, line.get(), 1.0F, round.get());
        dc->DrawLine({22, 16.5F}, {22, 19}, line.get(), 1.0F, round.get());
        break;
    }
    case Shape::Pin:
    {
        arrow(0.85F);
        auto g = path(dc, [](ID2D1GeometrySink* sink) {
            sink->BeginFigure({24, 30}, D2D1_FIGURE_BEGIN_FILLED);
            sink->AddBezier({{20, 25}, {18, 22}, {18, 19.5F}});
            sink->AddArc({{30, 19.5F}, {6, 6}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL});
            sink->AddBezier({{30, 22}, {28, 25}, {24, 30}});
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        });
        outlined(g.get(), accent.get());
        dc->FillEllipse({{24, 19.5F}, 2.2F, 2.2F}, fill.get());
        break;
    }
    case Shape::Person:
        arrow(0.85F);
        dc->FillEllipse({{24, 17.5F}, 3.6F, 3.6F}, accent.get());
        dc->DrawEllipse({{24, 17.5F}, 3.6F, 3.6F}, line.get(), stroke);
        {
            auto g = path(dc, [](ID2D1GeometrySink* sink) {
                sink->BeginFigure({17.5F, 30}, D2D1_FIGURE_BEGIN_FILLED);
                sink->AddBezier({{17.5F, 25}, {20, 22.5F}, {24, 22.5F}});
                sink->AddBezier({{28, 22.5F}, {30.5F, 25}, {30.5F, 30}});
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            });
            outlined(g.get(), accent.get());
        }
        break;
    }
}

// The picture of one cursor at `size` pixels, straight (not premultiplied) BGRA, top-down.
std::vector<std::uint8_t> cursorPixels(Gpu& gpu, const CursorSpec& spec, const CursorStyle& style, UINT size, float t)
{
    Surface s(gpu, size, size);
    s.begin({0, 0, 0, 0});
    const float scale = static_cast<float>(size) / 32.0F;
    s.dc()->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
    drawShape(s, spec.shape, style, t);
    s.end();
    auto pixels = s.pixels();
    for (std::size_t i = 0; i < pixels.size(); i += 4)
    {
        const std::uint8_t a = pixels[i + 3];
        for (std::size_t c = 0; c < 3 && a != 0 && a != 255; ++c)
        {
            pixels[i + c] = static_cast<std::uint8_t>(std::min(255, (pixels[i + c] * 255 + (a / 2)) / a));
        }
    }
    return pixels;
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

void putTag(std::vector<std::uint8_t>& out, std::string_view tag)
{
    out.insert(out.end(), tag.begin(), tag.end());
}

// A .cur: one 32-bit DIB per size (with its AND mask: set where the pixel is transparent).
std::vector<std::uint8_t> curFile(Gpu& gpu, const CursorSpec& spec, const CursorStyle& style, std::span<const UINT> sizes, float t)
{
    std::vector<std::vector<std::uint8_t>> images;
    for (const UINT size : sizes)
    {
        const auto pixels = cursorPixels(gpu, spec, style, size, t);
        std::vector<std::uint8_t> dib;
        const UINT maskStride = ((size + 31) / 32) * 4;
        put32(dib, 40);
        put32(dib, size);
        put32(dib, size * 2);
        put16(dib, 1);
        put16(dib, 32);
        put32(dib, 0);
        put32(dib, (size * size * 4) + (maskStride * size));
        put32(dib, 0);
        put32(dib, 0);
        put32(dib, 0);
        put32(dib, 0);
        for (UINT y = size; y-- > 0;) // bottom-up
        {
            const auto* row = pixels.data() + (static_cast<std::size_t>(y) * size * 4);
            dib.insert(dib.end(), row, row + (static_cast<std::size_t>(size) * 4));
        }
        for (UINT y = size; y-- > 0;)
        {
            std::vector<std::uint8_t> mask(maskStride, 0);
            for (UINT x = 0; x < size; ++x)
            {
                if (pixels[((static_cast<std::size_t>(y) * size) + x) * 4 + 3] == 0)
                {
                    mask[x / 8] |= static_cast<std::uint8_t>(0x80U >> (x % 8));
                }
            }
            dib.insert(dib.end(), mask.begin(), mask.end());
        }
        images.push_back(std::move(dib));
    }
    std::vector<std::uint8_t> out;
    put16(out, 0);
    put16(out, 2); // cursor
    put16(out, static_cast<std::uint32_t>(images.size()));
    std::uint32_t offset = 6 + (16 * static_cast<std::uint32_t>(images.size()));
    for (std::size_t i = 0; i < images.size(); ++i)
    {
        const UINT size = sizes[i];
        const float scale = static_cast<float>(size) / 32.0F;
        out.push_back(static_cast<std::uint8_t>(size >= 256 ? 0 : size));
        out.push_back(static_cast<std::uint8_t>(size >= 256 ? 0 : size));
        out.push_back(0);
        out.push_back(0);
        put16(out, static_cast<std::uint32_t>(std::lround(spec.hotspot.x * scale)));
        put16(out, static_cast<std::uint32_t>(std::lround(spec.hotspot.y * scale)));
        put32(out, static_cast<std::uint32_t>(images[i].size()));
        put32(out, offset);
        offset += static_cast<std::uint32_t>(images[i].size());
    }
    for (const auto& image : images)
    {
        out.insert(out.end(), image.begin(), image.end());
    }
    return out;
}

// A .ani: RIFF "ACON" with its header and one .cur per frame.
std::vector<std::uint8_t> aniFile(Gpu& gpu, const CursorSpec& spec, const CursorStyle& style)
{
    std::vector<std::uint8_t> frames;
    putTag(frames, "fram");
    for (int f = 0; f < kAniFrames; ++f)
    {
        const auto cur = curFile(gpu, spec, style, kAniSizes, static_cast<float>(f) / kAniFrames);
        putTag(frames, "icon");
        put32(frames, static_cast<std::uint32_t>(cur.size()));
        frames.insert(frames.end(), cur.begin(), cur.end());
        if ((cur.size() % 2) != 0)
        {
            frames.push_back(0);
        }
    }
    std::vector<std::uint8_t> body;
    putTag(body, "ACON");
    putTag(body, "anih");
    put32(body, 36);
    put32(body, 36);
    put32(body, kAniFrames); // frames
    put32(body, kAniFrames); // steps
    put32(body, 0);
    put32(body, 0);
    put32(body, 0);
    put32(body, 0);
    put32(body, 4); // jiffies (1/60 s) a step: 15 fps
    put32(body, 1); // AF_ICON: the frames are icons
    putTag(body, "LIST");
    put32(body, static_cast<std::uint32_t>(frames.size()));
    body.insert(body.end(), frames.begin(), frames.end());
    std::vector<std::uint8_t> out;
    putTag(out, "RIFF");
    put32(out, static_cast<std::uint32_t>(body.size()));
    out.insert(out.end(), body.begin(), body.end());
    return out;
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

void saveCursors(Gpu& gpu, const fs::path& folder, const CursorStyle& style)
{
    fs::create_directories(folder);
    for (const auto& spec : kCursors)
    {
        writeBytes(folder / fs::path(spec.file), spec.animated ? aniFile(gpu, spec, style) : curFile(gpu, spec, style, kCursorSizes, 0));
    }
    std::wprintf(L"  cursors (%zu)\n", kCursors.size());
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

void put16(std::vector<std::uint8_t>& out, std::uint32_t v);
void put32(std::vector<std::uint8_t>& out, std::uint32_t v);
void writeBytes(const fs::path& file, std::span<const std::uint8_t> bytes);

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
    std::wstring picture; // under assets\ ("" = none)
    std::wstring video;   // "" = none
    UINT videoSeconds;
    CursorStyle cursors;
};

std::vector<Recipe> recipes()
{
    return {
        {"diva-stage", art::drawDiva, L"diva-stage.png", L"diva-stage.mp4", 12, {hex(0x2CD5C4), hex(0x0B1026), hex(0xFF4FA3)}},
        {"tokyo-midnight", art::drawTokyo, L"tokyo-midnight.png", L"tokyo-midnight.mp4", 8, {hex(0x1A1B26), hex(0x7AA2F7), hex(0xBB9AF7)}},
        {"sakura-dawn", art::drawSakura, L"sakura-dawn.png", L"", 0, {hex(0xFFFAF3), hex(0x575279), hex(0xD7827E)}},
        {"mocha-kawaii", art::drawMocha, L"mocha-kawaii.png", L"", 0, {hex(0xF5C2E7), hex(0x1E1E2E), hex(0xCBA6F7)}},
        {"blink", art::drawBlink, L"blink.png", L"blink.mp4", 12, {hex(0x0A0A0C), hex(0xF7F7FA), hex(0x9A9AA8)}},
        {"fjord-frost", art::drawFjord, L"fjord-frost.png", L"", 0, {hex(0xECEFF4), hex(0x2E3440), hex(0x5E81AC)}},
        {"matcha-garden", art::drawMatcha, L"matcha-garden.png", L"", 0, {hex(0xFBFBF1), hex(0x36502A), hex(0x74984C)}},
        {"ember-pulse", art::drawEmber, L"ember-pulse.png", L"ember-pulse.mp4", 8, {hex(0x282828), hex(0xFABD2F), hex(0xFE8019)}},
        {"lilac-paper", art::drawLilac, L"lilac-paper.png", L"", 0, {hex(0xFFFFFF), hex(0x3C3266), hex(0xA78BEA)}},
        {"your-rice", nullptr, L"", L"", 0, {hex(0x2CD5C4), hex(0x0B1026), hex(0xFF4FA3)}},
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
    const auto all = recipes();
    const auto recipe = std::ranges::find_if(all, [&](const Recipe& r) { return std::wstring(r.id.begin(), r.id.end()) == id; });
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
    saveCursors(gpu, assets / L"cursors", recipe->cursors);
    if (quick)
    {
        // Every cursor at 64 px on a dark and a light strip, for a look (not part of the rice).
        constexpr UINT kCell = 80;
        Surface sheet(gpu, kCell * static_cast<UINT>(kCursors.size()), kCell * 2);
        sheet.begin(hex(0x202020));
        sheet.dc()->FillRectangle({0, kCell, sheet.width(), kCell * 2.0F}, solid(sheet.dc(), hex(0xF0F0F0)).get());
        for (std::size_t i = 0; i < kCursors.size(); ++i)
        {
            for (int row = 0; row < 2; ++row)
            {
                sheet.dc()->SetTransform(D2D1::Matrix3x2F::Scale(2, 2) *
                                         D2D1::Matrix3x2F::Translation(static_cast<float>(i * kCell) + 8, static_cast<float>(row * kCell) + 8));
                drawShape(sheet, kCursors[i].shape, recipe->cursors, 0.1F);
            }
        }
        sheet.end();
        savePng(sheet, fs::path(argv[2]) / L"cursors-preview.png");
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

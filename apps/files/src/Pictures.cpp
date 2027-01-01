#include "Pictures.hpp"

#include "Disk.hpp"

#include "rmw/base/Limits.hpp"

#include <windows.h>

#include <shobjidl.h>
#include <wil/com.h>
#include <wil/resource.h>
#include <wincodec.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <utility>
#include <vector>

namespace rmw::files
{
namespace
{

constexpr std::size_t kKeptMaxBytes = std::size_t{14} << 20U;

// Pixels from the top down, blue first, their alpha multiplied in: as Windows gives them.
struct Pixels
{
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> bytes;
};

std::optional<Pixels> pixelsOf(HBITMAP bitmap)
{
    BITMAP info{};
    if (bitmap == nullptr || GetObjectW(bitmap, sizeof(info), &info) == 0 || info.bmWidth <= 0 ||
        info.bmHeight <= 0 || info.bmWidth > 4096 || info.bmHeight > 4096)
    {
        return std::nullopt;
    }
    Pixels out{.width = info.bmWidth, .height = info.bmHeight, .bytes = {}};
    out.bytes.resize(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height) * 4);
    BITMAPINFO header{};
    header.bmiHeader.biSize = sizeof(header.bmiHeader);
    header.bmiHeader.biWidth = out.width;
    header.bmiHeader.biHeight = -out.height; // top-down
    header.bmiHeader.biPlanes = 1;
    header.bmiHeader.biBitCount = 32;
    header.bmiHeader.biCompression = BI_RGB;
    const wil::unique_hdc_window screen(GetDC(nullptr));
    if (GetDIBits(screen.get(), bitmap, 0, static_cast<UINT>(out.height), out.bytes.data(), &header,
                  DIB_RGB_COLORS) == 0)
    {
        return std::nullopt;
    }
    // A photo comes with no alpha at all (every one zero): it is opaque.
    bool any = false;
    for (std::size_t i = 3; i < out.bytes.size() && !any; i += 4)
    {
        any = out.bytes[i] != 0;
    }
    for (std::size_t i = 3; i < out.bytes.size() && !any; i += 4)
    {
        out.bytes[i] = 255;
    }
    return out;
}

// A picture read by itself: for a type the shell has no thumbnail of, or a Windows set to show only icons.
std::optional<Pixels> readPicture(const std::wstring& path, int least)
{
    wil::com_ptr_nothrow<IWICImagingFactory> wic;
    wil::com_ptr_nothrow<IWICBitmapDecoder> decoder;
    wil::com_ptr_nothrow<IWICBitmapFrameDecode> frame;
    wil::com_ptr_nothrow<IWICBitmapScaler> scaler;
    wil::com_ptr_nothrow<IWICFormatConverter> converter;
    UINT width = 0;
    UINT height = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(wic.put()))) ||
        FAILED(wic->CreateDecoderFromFilename(longPath(path).c_str(), nullptr, GENERIC_READ,
                                              WICDecodeMetadataCacheOnDemand, decoder.put())) ||
        FAILED(decoder->GetFrame(0, frame.put())) || FAILED(frame->GetSize(&width, &height)) || width == 0 ||
        height == 0 || width > limits::kImageMaxSide || height > limits::kImageMaxSide ||
        static_cast<std::uint64_t>(width) * height > limits::kImageMaxPixels)
    {
        return std::nullopt;
    }
    const double scale = std::min(1.0, static_cast<double>(least) / std::min(width, height));
    Pixels out{.width = std::clamp(static_cast<int>(std::lround(width * scale)), 1, 4096),
               .height = std::clamp(static_cast<int>(std::lround(height * scale)), 1, 4096),
               .bytes = {}};
    out.bytes.resize(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height) * 4);
    if (FAILED(wic->CreateBitmapScaler(scaler.put())) ||
        FAILED(scaler->Initialize(frame.get(), static_cast<UINT>(out.width), static_cast<UINT>(out.height),
                                  WICBitmapInterpolationModeFant)) ||
        FAILED(wic->CreateFormatConverter(converter.put())) ||
        FAILED(converter->Initialize(scaler.get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                                     nullptr, 0.0, WICBitmapPaletteTypeMedianCut)) ||
        FAILED(converter->CopyPixels(nullptr, static_cast<UINT>(out.width) * 4,
                                     static_cast<UINT>(out.bytes.size()), out.bytes.data())))
    {
        return std::nullopt;
    }
    return out;
}

// A part of it (from `left`, `top`, `across` by `down` of its pixels) made `width` by `height`, each pixel
// the mean of those it stands for.
Pixels resized(const Pixels& from, double left, double top, double across, double down, int width, int height)
{
    Pixels out{.width = width, .height = height, .bytes = {}};
    out.bytes.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    const double stepX = across / width;
    const double stepY = down / height;
    for (int y = 0; y < height; ++y)
    {
        const double fromY = top + (y * stepY);
        const double toY = std::min<double>(from.height, fromY + std::max(stepY, 1.0));
        for (int x = 0; x < width; ++x)
        {
            const double fromX = left + (x * stepX);
            const double toX = std::min<double>(from.width, fromX + std::max(stepX, 1.0));
            std::array<double, 4> sum{};
            double weight = 0;
            for (int sy = static_cast<int>(fromY); sy < toY && sy < from.height; ++sy)
            {
                const double partY = std::min<double>(sy + 1, toY) - std::max<double>(sy, fromY);
                for (int sx = static_cast<int>(fromX); sx < toX && sx < from.width; ++sx)
                {
                    const double part = partY * (std::min<double>(sx + 1, toX) - std::max<double>(sx, fromX));
                    const auto at = ((static_cast<std::size_t>(sy) * static_cast<std::size_t>(from.width)) +
                                     static_cast<std::size_t>(sx)) *
                                    4;
                    for (std::size_t c = 0; c < 4; ++c)
                    {
                        sum[c] += part * from.bytes[at + c];
                    }
                    weight += part;
                }
            }
            const auto to = ((static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) +
                             static_cast<std::size_t>(x)) *
                            4;
            for (std::size_t c = 0; c < 4 && weight > 0; ++c)
            {
                out.bytes[to + c] =
                    static_cast<std::uint8_t>(std::lround(std::clamp(sum[c] / weight, 0.0, 255.0)));
            }
        }
    }
    return out;
}

void roundCorners(Pixels& picture, int corner)
{
    const double radius = std::min({static_cast<double>(corner), picture.width / 2.0, picture.height / 2.0});
    for (int y = 0; y < picture.height; ++y)
    {
        for (int x = 0; x < picture.width; ++x)
        {
            const double dx = std::max({radius - (x + 0.5), (x + 0.5) - (picture.width - radius), 0.0});
            const double dy = std::max({radius - (y + 0.5), (y + 0.5) - (picture.height - radius), 0.0});
            const double inside = std::clamp(radius - std::hypot(dx, dy) + 0.5, 0.0, 1.0);
            if (inside < 1.0 && dx > 0 && dy > 0)
            {
                const auto at = ((static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.width)) +
                                 static_cast<std::size_t>(x)) *
                                4;
                for (std::size_t c = 0; c < 4; ++c)
                {
                    picture.bytes[at + c] =
                        static_cast<std::uint8_t>(std::lround(picture.bytes[at + c] * inside));
                }
            }
        }
    }
}

// What is in a file, for its place: a photo fills it, what has see-through parts (a logo) or is small shows
// whole.
Pixels placed(const Pixels& from, const Pictures::Want& want)
{
    bool solid = true;
    for (std::size_t i = 3; i < from.bytes.size() && solid; i += 4)
    {
        solid = from.bytes[i] == 255;
    }
    const double ratio = static_cast<double>(from.width) / from.height;
    // A strip (a banner, a long page) cut to fill would show nothing of what it is.
    const bool fills =
        solid && from.width >= want.width && from.height >= want.height && ratio > 0.4 && ratio < 3.0;
    if (fills)
    {
        const double scale = std::max(static_cast<double>(want.width) / from.width,
                                      static_cast<double>(want.height) / from.height);
        const double across = want.width / scale;
        const double down = want.height / scale;
        // Of a tall one, a little above the middle: where a face is.
        Pixels out = resized(from, (from.width - across) / 2, (from.height - down) * 0.35, across, down,
                             want.width, want.height);
        roundCorners(out, want.corner);
        return out;
    }
    const double scale = std::min(
        {1.0, static_cast<double>(want.width) / from.width, static_cast<double>(want.height) / from.height});
    Pixels out = resized(from, 0, 0, from.width, from.height,
                         std::max(1, static_cast<int>(std::lround(from.width * scale))),
                         std::max(1, static_cast<int>(std::lround(from.height * scale))));
    if (solid)
    {
        roundCorners(out, std::min(want.corner, std::min(out.width, out.height) / 6));
    }
    return out;
}

// Whether what is in the file is worth looking at, and not only its icon. (Plain text has no thumbnail: all
// of it shares one icon.)
bool showsInside(const Pictures::Want& want)
{
    if (want.width <= 0)
    {
        return false;
    }
    const std::wstring extension = extensionOf(want.path);
    return want.kind == Kind::Picture || want.kind == Kind::Video ||
           (want.kind == Kind::Document && extension != L".txt" && extension != L".md" &&
            extension != L".csv" && extension != L".rtf");
}

struct Drawn
{
    Pixels pixels;
    bool thumbnail = false;
};

std::optional<Drawn> draw(const Pictures::Want& want)
{
    wil::com_ptr_nothrow<IShellItemImageFactory> factory;
    const HRESULT found =
        SHCreateItemFromParsingName(want.path.c_str(), nullptr, IID_PPV_ARGS(factory.put()));
    if (showsInside(want))
    {
        const int least = std::max(want.width, want.height);
        const LONG side = least * 3 / 2; // most are wider than tall: enough of them in both ways
        wil::unique_hbitmap bitmap;
        std::optional<Pixels> inside;
        if (SUCCEEDED(found) && SUCCEEDED(factory->GetImage(
                                    {side, side}, SIIGBF_BIGGERSIZEOK | SIIGBF_THUMBNAILONLY, bitmap.put())))
        {
            inside = pixelsOf(bitmap.get());
        }
        else if (want.kind == Kind::Picture)
        {
            inside = readPicture(want.path, least);
        }
        if (inside)
        {
            return Drawn{.pixels = placed(*inside, want), .thumbnail = true};
        }
    }
    wil::unique_hbitmap bitmap;
    if (FAILED(found) || FAILED(factory->GetImage({want.icon, want.icon}, SIIGBF_ICONONLY, bitmap.put())))
    {
        return std::nullopt;
    }
    auto pixels = pixelsOf(bitmap.get());
    if (!pixels)
    {
        return std::nullopt;
    }
    if (pixels->width != want.icon && pixels->width > 0)
    {
        *pixels = resized(*pixels, 0, 0, pixels->width, pixels->height, want.icon,
                          std::max(1, want.icon * pixels->height / pixels->width));
    }
    return Drawn{.pixels = std::move(*pixels), .thumbnail = false};
}

} // namespace

Pictures::Pictures(std::function<void()> ready)
    : m_ready(std::move(ready))
    , m_thread([this](const std::stop_token& stop) { work(stop); })
{
}

Pictures::~Pictures()
{
    m_thread.request_stop();
    m_wake.notify_all();
}

std::wstring Pictures::keyOf(const Want& want)
{
    const std::wstring size = std::format(L"|{}|{}", want.icon, want.width);
    const bool inside = showsInside(want);
    if (want.kind == Kind::Folder && !want.dressed)
    {
        return L"*folder" + size;
    }
    if (!inside && want.kind != Kind::Folder && want.kind != Kind::Program)
    {
        return L"*" + extensionOf(want.path) + size;
    }
    return want.path + std::format(L"|{}", want.stamp) + size;
}

std::optional<Pictures::Made> Pictures::of(const std::wstring& key, const Want& want)
{
    if (const auto at = m_index.find(key); at != m_index.end())
    {
        m_kept.splice(m_kept.begin(), m_kept, at->second);
        return at->second->made;
    }
    {
        const std::scoped_lock lock(m_mutex);
        if (m_doing == key || std::ranges::any_of(m_jobs, [&](const Job& job) { return job.key == key; }))
        {
            return std::nullopt;
        }
        m_jobs.push_back({key, want, m_asking, m_turn});
    }
    m_wake.notify_one();
    return std::nullopt;
}

void Pictures::forget(const void* who)
{
    const std::scoped_lock lock(m_mutex);
    std::erase_if(m_jobs, [&](const Job& job) { return job.who == who; });
}

void Pictures::clear()
{
    {
        const std::scoped_lock lock(m_mutex);
        ++m_turn;
        m_jobs.clear();
        m_doing.clear();
    }
    m_index.clear();
    m_kept.clear();
    m_bytes = 0;
}

void Pictures::keep(const std::wstring& key, Made made, std::size_t bytes)
{
    if (m_index.contains(key))
    {
        return;
    }
    m_kept.push_front({key, std::move(made), bytes});
    m_index[key] = m_kept.begin();
    m_bytes += bytes;
    while (m_bytes > kKeptMaxBytes && m_kept.size() > 1)
    {
        m_bytes -= m_kept.back().bytes;
        m_index.erase(m_kept.back().key);
        m_kept.pop_back();
    }
    // Many come one after the other: the windows look once for all of them.
    if (!std::exchange(m_told, true))
    {
        slint::Timer::single_shot(std::chrono::milliseconds(30), [this] {
            m_told = false;
            m_ready();
        });
    }
}

void Pictures::work(const std::stop_token& stop)
{
    const auto com = wil::CoInitializeEx_failfast(COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    while (!stop.stop_requested())
    {
        Job job;
        {
            std::unique_lock lock(m_mutex);
            m_doing.clear();
            if (!m_wake.wait(lock, stop, [this] { return !m_jobs.empty(); }))
            {
                return;
            }
            job = std::move(m_jobs.front());
            m_jobs.pop_front();
            m_doing = job.key;
        }
        auto drawn = draw(job.want);
        slint::SharedPixelBuffer<slint::Rgba8Pixel> buffer(
            drawn ? static_cast<std::uint32_t>(drawn->pixels.width) : 1,
            drawn ? static_cast<std::uint32_t>(drawn->pixels.height) : 1);
        if (drawn)
        {
            // Straight alpha and red first, as Slint takes it.
            auto* out = buffer.begin();
            const auto& bytes = drawn->pixels.bytes;
            for (std::size_t i = 0; i + 3 < bytes.size(); i += 4, ++out)
            {
                const int alpha = bytes[i + 3];
                const auto straight = [alpha](std::uint8_t c) {
                    return alpha == 0 || alpha == 255
                               ? c
                               : static_cast<std::uint8_t>(std::min(255, c * 255 / alpha));
                };
                *out = {straight(bytes[i + 2]), straight(bytes[i + 1]), straight(bytes[i]),
                        static_cast<std::uint8_t>(alpha)};
            }
        }
        // One that could not be made is kept too, empty: it is not asked for again at every step.
        slint::invoke_from_event_loop([this, key = std::move(job.key), turn = job.turn,
                                       thumbnail = drawn && drawn->thumbnail, buffer = std::move(buffer)] {
            {
                const std::scoped_lock lock(m_mutex);
                if (turn != m_turn)
                {
                    return;
                }
            }
            keep(key, {slint::Image(buffer), thumbnail},
                 static_cast<std::size_t>(buffer.width()) * buffer.height() * 4);
        });
    }
}

} // namespace rmw::files

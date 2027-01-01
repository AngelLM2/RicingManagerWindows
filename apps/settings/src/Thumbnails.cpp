#include "Thumbnails.hpp"

#include <windows.h>

#include <shobjidl.h>
#include <wil/com.h>
#include <wil/resource.h>
#include <wincodec.h>

#include <objbase.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cwctype>
#include <span>
#include <string_view>
#include <thread>
#include <vector>

namespace rmw::settingsapp
{
namespace
{

constexpr std::size_t kCacheMax = 256;
constexpr std::uint32_t kCachedWidth = 400; // larger ones (3 MB each) are kept by who asked, not here
constexpr auto kStopPatience = std::chrono::seconds(1);

// The bitmap's pixels, top-down RGBA. Thumbnails of photos come without alpha (all zero): opaque.
std::optional<slint::SharedPixelBuffer<slint::Rgba8Pixel>> pixelsOf(HBITMAP bitmap)
{
    BITMAP info{};
    if (GetObjectW(bitmap, sizeof(info), &info) == 0 || info.bmWidth <= 0 || info.bmHeight <= 0)
    {
        return std::nullopt;
    }
    const auto width = static_cast<std::uint32_t>(info.bmWidth);
    const auto height = static_cast<std::uint32_t>(info.bmHeight);
    BITMAPINFO header{};
    header.bmiHeader.biSize = sizeof(header.bmiHeader);
    header.bmiHeader.biWidth = info.bmWidth;
    header.bmiHeader.biHeight = -info.bmHeight; // top-down
    header.bmiHeader.biPlanes = 1;
    header.bmiHeader.biBitCount = 32;
    header.bmiHeader.biCompression = BI_RGB;
    std::vector<std::uint8_t> bgra(static_cast<std::size_t>(width) * height * 4);
    const wil::unique_hdc_window screen(GetDC(nullptr));
    if (GetDIBits(screen.get(), bitmap, 0, height, bgra.data(), &header, DIB_RGB_COLORS) == 0)
    {
        return std::nullopt;
    }
    bool anyAlpha = false;
    for (std::size_t i = 3; i < bgra.size() && !anyAlpha; i += 4)
    {
        anyAlpha = bgra[i] != 0;
    }
    slint::SharedPixelBuffer<slint::Rgba8Pixel> buffer(width, height);
    auto* out = buffer.begin();
    for (std::size_t i = 0; i < bgra.size(); i += 4, ++out)
    {
        // Shell bitmaps carry premultiplied alpha; Slint takes it straight.
        const std::uint8_t a = anyAlpha ? bgra[i + 3] : 255;
        const auto unpremultiply = [a](std::uint8_t c) {
            return a == 0 || a == 255 ? c : static_cast<std::uint8_t>(std::min(255, c * 255 / a));
        };
        *out = {unpremultiply(bgra[i + 2]), unpremultiply(bgra[i + 1]), unpremultiply(bgra[i]), a};
    }
    return buffer;
}

// The shell gives the size it has, several times what was asked for: as small as still covers `width` x
// `height`, each pixel the mean of those it stands for. What is not much larger stays.
slint::SharedPixelBuffer<slint::Rgba8Pixel> shrunk(slint::SharedPixelBuffer<slint::Rgba8Pixel> from,
                                                   double width, double height)
{
    const double scale = std::max(width / from.width(), height / from.height());
    if (scale > 0.8)
    {
        return from;
    }
    const auto toWidth = std::max(1U, static_cast<std::uint32_t>(std::lround(from.width() * scale)));
    const auto toHeight = std::max(1U, static_cast<std::uint32_t>(std::lround(from.height() * scale)));
    slint::SharedPixelBuffer<slint::Rgba8Pixel> to(toWidth, toHeight);
    const slint::Rgba8Pixel* const pixels = from.cbegin();
    slint::Rgba8Pixel* out = to.begin();
    for (std::uint32_t y = 0; y < toHeight; ++y)
    {
        const std::uint32_t top = y * from.height() / toHeight;
        const std::uint32_t bottom = std::max(top + 1, (y + 1) * from.height() / toHeight);
        for (std::uint32_t x = 0; x < toWidth; ++x, ++out)
        {
            const std::uint32_t left = x * from.width() / toWidth;
            const std::uint32_t right = std::max(left + 1, (x + 1) * from.width() / toWidth);
            std::uint32_t r = 0;
            std::uint32_t g = 0;
            std::uint32_t b = 0;
            std::uint32_t a = 0;
            for (std::uint32_t v = top; v < bottom; ++v)
            {
                for (std::uint32_t u = left; u < right; ++u)
                {
                    const slint::Rgba8Pixel& p = pixels[(static_cast<std::size_t>(v) * from.width()) + u];
                    r += static_cast<std::uint32_t>(p.r) * p.a;
                    g += static_cast<std::uint32_t>(p.g) * p.a;
                    b += static_cast<std::uint32_t>(p.b) * p.a;
                    a += p.a;
                }
            }
            const std::uint32_t half = a / 2;
            const auto mean = [&](std::uint32_t sum) {
                return static_cast<std::uint8_t>(a == 0 ? 0 : (sum + half) / a);
            };
            *out = {mean(r), mean(g), mean(b),
                    static_cast<std::uint8_t>(a / ((bottom - top) * (right - left)))};
        }
    }
    return to;
}

// A picture, read by itself: for a Windows set to show icons and never thumbnails (the shell would give the
// icon of the file's type, blown up).
wil::unique_hbitmap pictureOf(const std::filesystem::path& file, std::uint32_t width, std::uint32_t height)
{
    std::wstring type = file.extension().native();
    std::ranges::transform(type, type.begin(),
                           [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    constexpr std::array<std::wstring_view, 7> kPictures = {L".png", L".jpg",  L".jpeg", L".bmp",
                                                            L".gif", L".webp", L".tif"};
    if (std::ranges::find(kPictures, type) == kPictures.end())
    {
        return {};
    }
    wil::com_ptr_nothrow<IWICImagingFactory> wic;
    wil::com_ptr_nothrow<IWICBitmapDecoder> decoder;
    wil::com_ptr_nothrow<IWICBitmapFrameDecode> frame;
    wil::com_ptr_nothrow<IWICBitmapScaler> scaler;
    wil::com_ptr_nothrow<IWICFormatConverter> converter;
    UINT fullWidth = 0;
    UINT fullHeight = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(wic.put()))) ||
        FAILED(wic->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ,
                                              WICDecodeMetadataCacheOnDemand, decoder.put())) ||
        FAILED(decoder->GetFrame(0, frame.put())) || FAILED(frame->GetSize(&fullWidth, &fullHeight)) ||
        fullWidth == 0 || fullHeight == 0)
    {
        return {};
    }
    // As the shell does: it fits the box, its proportions kept, and never grows.
    const double scale =
        std::min({1.0, static_cast<double>(width) / fullWidth, static_cast<double>(height) / fullHeight});
    const auto shownWidth = std::max(1U, static_cast<UINT>(std::lround(fullWidth * scale)));
    const auto shownHeight = std::max(1U, static_cast<UINT>(std::lround(fullHeight * scale)));
    if (FAILED(wic->CreateBitmapScaler(scaler.put())) ||
        FAILED(scaler->Initialize(frame.get(), shownWidth, shownHeight, WICBitmapInterpolationModeFant)) ||
        FAILED(wic->CreateFormatConverter(converter.put())) ||
        FAILED(converter->Initialize(scaler.get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                                     nullptr, 0.0, WICBitmapPaletteTypeMedianCut)))
    {
        return {};
    }
    BITMAPINFO header{};
    header.bmiHeader.biSize = sizeof(header.bmiHeader);
    header.bmiHeader.biWidth = static_cast<LONG>(shownWidth);
    header.bmiHeader.biHeight = -static_cast<LONG>(shownHeight); // top-down
    header.bmiHeader.biPlanes = 1;
    header.bmiHeader.biBitCount = 32;
    header.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    wil::unique_hbitmap bitmap(CreateDIBSection(nullptr, &header, DIB_RGB_COLORS, &bits, nullptr, 0));
    if (!bitmap || bits == nullptr ||
        FAILED(converter->CopyPixels(nullptr, shownWidth * 4, shownWidth * 4 * shownHeight,
                                     static_cast<BYTE*>(bits))))
    {
        return {};
    }
    return bitmap;
}

// A pointer or an icon, drawn as Windows draws it (the shell gives a .cur file a blank page).
wil::unique_hbitmap pointerOf(const std::filesystem::path& file, std::uint32_t width, std::uint32_t height)
{
    std::wstring type = file.extension().native();
    std::ranges::transform(type, type.begin(),
                           [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    if (type != L".cur" && type != L".ani")
    {
        return {};
    }
    const wil::unique_hcursor cursor(
        static_cast<HCURSOR>(LoadImageW(nullptr, file.c_str(), IMAGE_CURSOR, static_cast<int>(width),
                                        static_cast<int>(height), LR_LOADFROMFILE)));
    const wil::unique_hdc dc(CreateCompatibleDC(nullptr));
    BITMAPINFO header{};
    header.bmiHeader.biSize = sizeof(header.bmiHeader);
    header.bmiHeader.biWidth = static_cast<LONG>(width);
    header.bmiHeader.biHeight = -static_cast<LONG>(height); // top-down
    header.bmiHeader.biPlanes = 1;
    header.bmiHeader.biBitCount = 32;
    header.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    wil::unique_hbitmap bitmap(CreateDIBSection(nullptr, &header, DIB_RGB_COLORS, &bits, nullptr, 0));
    if (!cursor || !dc || !bitmap || bits == nullptr)
    {
        return {};
    }
    BOOL drawn = FALSE;
    {
        const auto selected = wil::SelectObject(dc.get(), bitmap.get());
        drawn = DrawIconEx(dc.get(), 0, 0, cursor.get(), static_cast<int>(width), static_cast<int>(height), 0,
                           nullptr, DI_NORMAL);
        GdiFlush();
    }
    // One without alpha (black and white, from Windows 95) would come out on a black square: the shell's
    // then.
    const std::span pixels(static_cast<const std::uint32_t*>(bits), static_cast<std::size_t>(width) * height);
    if (drawn == FALSE ||
        std::ranges::none_of(pixels, [](std::uint32_t pixel) { return (pixel >> 24) != 0; }))
    {
        return {};
    }
    return bitmap;
}

} // namespace

Thumbnails::Thumbnails()
    : m_thread([this, done = m_done](const std::stop_token& stop) {
        work(stop);
        *done = true;
    })
{
}

Thumbnails::~Thumbnails()
{
    m_thread.request_stop();
    m_wake.notify_all();
    // The shell can take as long as it likes over one file (a video, a folder on the network): a closing
    // window does not wait for it. Once stopped, the thread touches nothing of this object (its job is
    // its own), so it may finish after it.
    const auto deadline = std::chrono::steady_clock::now() + kStopPatience;
    while (!*m_done && std::chrono::steady_clock::now() < deadline)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    if (*m_done)
    {
        m_thread.join();
    }
    else
    {
        m_thread.detach();
    }
}

void Thumbnails::request(const std::filesystem::path& file, std::uint32_t width, std::uint32_t height,
                         Ready ready)
{
    if (file.empty())
    {
        return;
    }
    const Key key{file.native(), (width << 16) | height};
    if (const auto found = m_cache.find(key); found != m_cache.end())
    {
        ready(found->second);
        return;
    }
    // The answer comes back to this thread, which keeps it.
    const bool large = width > kCachedWidth;
    // NOLINTNEXTLINE(bugprone-exception-escape): runs from Slint's event loop, like any callback
    Ready store = [this, key, large, ready = std::move(ready)](const slint::Image& image) {
        if (large)
        {
            ready(image);
            return;
        }
        if (m_cache.size() >= kCacheMax)
        {
            m_cache.clear();
        }
        m_cache[key] = image;
        ready(image);
    };
    {
        const std::scoped_lock lock(m_mutex);
        // The large one is what the page is about: before the small ones that wait.
        m_jobs.insert(large ? m_jobs.begin() : m_jobs.end(), Job{file, width, height, std::move(store)});
    }
    m_wake.notify_one();
}

void Thumbnails::work(const std::stop_token& stop)
{
    const auto com = wil::CoInitializeEx_failfast(COINIT_APARTMENTTHREADED);
    while (!stop.stop_requested())
    {
        Job job;
        {
            std::unique_lock lock(m_mutex);
            if (!m_wake.wait(lock, stop, [this] { return !m_jobs.empty(); }))
            {
                return;
            }
            job = std::move(m_jobs.front());
            m_jobs.pop_front();
        }
        wil::com_ptr_nothrow<IShellItemImageFactory> factory;
        if (FAILED(SHCreateItemFromParsingName(job.file.c_str(), nullptr, IID_PPV_ARGS(factory.put()))))
        {
            continue;
        }
        wil::unique_hbitmap bitmap;
        const SIZE size{static_cast<LONG>(job.width), static_cast<LONG>(job.height)};
        const SIIGBF fit = job.width > kCachedWidth ? SIIGBF_RESIZETOFIT : SIIGBF_BIGGERSIZEOK;
        bitmap = pointerOf(job.file, job.width, job.height);
        if (!bitmap &&
            FAILED(factory->GetImage(size, static_cast<SIIGBF>(fit | SIIGBF_THUMBNAILONLY), bitmap.put())))
        {
            bitmap = pictureOf(job.file, job.width, job.height);
        }
        if (!bitmap && FAILED(factory->GetImage(size, fit, bitmap.put())))
        {
            continue;
        }
        auto pixels = pixelsOf(bitmap.get());
        if (!pixels)
        {
            continue;
        }
        if (job.width <= kCachedWidth)
        {
            // (A card may be a little wider than asked for, and a screen has its scale.)
            const double room = 1.3 * GetDpiForSystem() / 96.0;
            pixels = shrunk(std::move(*pixels), job.width * room, job.height * room);
        }
        bitmap.reset();
        {
            const std::scoped_lock lock(m_mutex);
            if (m_jobs.empty())
            {
                // The last of them: what reading them took goes back to Windows.
                HEAP_OPTIMIZE_RESOURCES_INFORMATION all{};
                all.Version = HEAP_OPTIMIZE_RESOURCES_CURRENT_VERSION;
                HeapSetInformation(nullptr, HeapOptimizeResources, &all, sizeof(all));
                HeapCompact(GetProcessHeap(), 0);
            }
        }
        // Built on the UI thread: Slint images belong to it.
        slint::invoke_from_event_loop(
            [pixels = std::move(*pixels), ready = std::move(job.ready)]() { ready(slint::Image(pixels)); });
    }
}

} // namespace rmw::settingsapp

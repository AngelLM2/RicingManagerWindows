#include "Backdrop.hpp"

#include "SlintPlatform.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"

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
#include <format>
#include <string>
#include <system_error>
#include <thread>
#include <utility>

namespace rmw::barapp
{
namespace
{

constexpr int kShrink = 8;      // the blurred picture is this much smaller than the screen
constexpr double kSpread = 4.5; // of the tiny picture's pixels: about 70 px on the screen
constexpr UINT kMaxSide = 16'384;
constexpr std::chrono::milliseconds kSettles{500}; // Windows writes several values for one change

struct Picture
{
    UINT width = 0; // of the file
    UINT height = 0;
    SmallPicture tiny; // its pixels, made few
};

// The file's pixels at about `side` pixels on its longer side.
Picture load(const std::wstring& file, UINT side)
{
    Picture out;
    wil::com_ptr_nothrow<IWICImagingFactory> wic;
    wil::com_ptr_nothrow<IWICBitmapDecoder> decoder;
    wil::com_ptr_nothrow<IWICBitmapFrameDecode> frame;
    if (file.empty() ||
        FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(wic.put()))) ||
        FAILED(wic->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ,
                                              WICDecodeMetadataCacheOnDemand, decoder.put())) ||
        FAILED(decoder->GetFrame(0, frame.put())) || FAILED(frame->GetSize(&out.width, &out.height)) ||
        out.width == 0 || out.height == 0 || out.width > kMaxSide || out.height > kMaxSide)
    {
        return {};
    }
    const double scale = std::min(1.0, static_cast<double>(side) / std::max(out.width, out.height));
    const auto width = std::max(1U, static_cast<UINT>(std::lround(out.width * scale)));
    const auto height = std::max(1U, static_cast<UINT>(std::lround(out.height * scale)));
    wil::com_ptr_nothrow<IWICBitmapScaler> scaler;
    wil::com_ptr_nothrow<IWICFormatConverter> converter;
    out.tiny.rgb.resize(static_cast<std::size_t>(width) * height * 3);
    if (FAILED(wic->CreateBitmapScaler(scaler.put())) ||
        FAILED(scaler->Initialize(frame.get(), width, height, WICBitmapInterpolationModeFant)) ||
        FAILED(wic->CreateFormatConverter(converter.put())) ||
        FAILED(converter->Initialize(scaler.get(), GUID_WICPixelFormat24bppRGB, WICBitmapDitherTypeNone,
                                     nullptr, 0.0, WICBitmapPaletteTypeMedianCut)) ||
        FAILED(converter->CopyPixels(nullptr, width * 3, static_cast<UINT>(out.tiny.rgb.size()),
                                     out.tiny.rgb.data())))
    {
        return {};
    }
    out.tiny.width = static_cast<int>(width);
    out.tiny.height = static_cast<int>(height);
    return out;
}

// The picture on a screen of `width` x `height`, the way Windows places it, `kShrink` times smaller.
SmallPicture placed(const Picture& picture, DESKTOP_WALLPAPER_POSITION position, COLORREF around, int width,
                    int height)
{
    SmallPicture out;
    out.width = std::max(1, width / kShrink);
    out.height = std::max(1, height / kShrink);
    out.rgb.resize(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height) * 3);
    // How many screen pixels one of the picture's takes, across and down.
    double across = 1.0;
    double down = 1.0;
    if (!picture.tiny.empty())
    {
        const double fitX = static_cast<double>(width) / picture.width;
        const double fitY = static_cast<double>(height) / picture.height;
        switch (position)
        {
        case DWPOS_STRETCH:
            across = fitX;
            down = fitY;
            break;
        case DWPOS_FIT:
            across = down = std::min(fitX, fitY);
            break;
        case DWPOS_FILL:
        case DWPOS_SPAN:
            across = down = std::max(fitX, fitY);
            break;
        default:
            break; // centered and tiled: as large as it is
        }
    }
    const double shownWidth = picture.width * across;
    const double shownHeight = picture.height * down;
    const bool tiled = position == DWPOS_TILE;
    const double left = tiled ? 0.0 : (width - shownWidth) / 2.0;
    const double top = tiled ? 0.0 : (height - shownHeight) / 2.0;
    std::size_t to = 0;
    for (int y = 0; y < out.height; ++y)
    {
        for (int x = 0; x < out.width; ++x, to += 3)
        {
            double u = picture.tiny.empty() ? -1.0 : (((x + 0.5) * kShrink) - left) / shownWidth;
            double v = picture.tiny.empty() ? -1.0 : (((y + 0.5) * kShrink) - top) / shownHeight;
            if (tiled && !picture.tiny.empty())
            {
                u -= std::floor(u);
                v -= std::floor(v);
            }
            if (u < 0.0 || u >= 1.0 || v < 0.0 || v >= 1.0)
            {
                out.rgb[to] = GetRValue(around);
                out.rgb[to + 1] = GetGValue(around);
                out.rgb[to + 2] = GetBValue(around);
                continue;
            }
            const auto sx = static_cast<std::size_t>(u * picture.tiny.width);
            const auto sy = static_cast<std::size_t>(v * picture.tiny.height);
            const std::size_t from = ((sy * static_cast<std::size_t>(picture.tiny.width)) + sx) * 3;
            std::copy_n(picture.tiny.rgb.begin() + static_cast<std::ptrdiff_t>(from), 3,
                        out.rgb.begin() + static_cast<std::ptrdiff_t>(to));
        }
    }
    return out;
}

// What Windows says the wallpaper is when IDesktopWallpaper does not answer.
std::wstring classicWallpaper()
{
    std::array<wchar_t, MAX_PATH> path{};
    return SystemParametersInfoW(SPI_GETDESKWALLPAPER, static_cast<UINT>(path.size()), path.data(), 0) !=
                   FALSE
               ? std::wstring(path.data())
               : std::wstring();
}

} // namespace

struct Backdrop::Watch
{
    wil::unique_hkey key;
    wil::unique_event_nothrow changed;

    void arm() const
    {
        RegNotifyChangeKeyValue(key.get(), FALSE, REG_NOTIFY_CHANGE_LAST_SET, changed.get(), TRUE);
    }
};

Backdrop::Backdrop() = default;
Backdrop::~Backdrop() = default;

Backdrop& Backdrop::instance()
{
    static Backdrop backdrop;
    return backdrop;
}

void Backdrop::watch()
{
    auto* loop = Win32Platform::current();
    if (m_watch || loop == nullptr)
    {
        return;
    }
    // Explorer writes here at every change. Its broadcast (SPI_SETDESKWALLPAPER) comes only when the
    // wallpaper is set the old way: with IDesktopWallpaper, as we do, nobody was told, and the glass kept the
    // first look's.
    auto made = std::make_unique<Watch>();
    made->changed.reset(CreateEventW(nullptr, FALSE, FALSE, nullptr));
    if (!made->changed || RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0, KEY_NOTIFY,
                                        made->key.put()) != ERROR_SUCCESS)
    {
        return;
    }
    m_watch = std::move(made);
    m_watch->arm();
    loop->watch(m_watch->changed.get(), [this] {
        m_watch->arm();
        slint::Timer::single_shot(kSettles, [this, change = ++m_changes] {
            if (change == m_changes && !m_gone)
            {
                refresh();
            }
        });
    });
}

Backdrop::Answer Backdrop::read(const std::wstring& last)
{
    Answer answer;
    wil::com_ptr_nothrow<IDesktopWallpaper> desktop;
    static_cast<void>(
        CoCreateInstance(CLSID_DesktopWallpaper, nullptr, CLSCTX_ALL, IID_PPV_ARGS(desktop.put())));
    DESKTOP_WALLPAPER_POSITION position = DWPOS_FILL;
    COLORREF around = GetSysColor(COLOR_BACKGROUND);
    UINT count = 0;
    if (desktop)
    {
        static_cast<void>(desktop->GetPosition(&position));
        static_cast<void>(desktop->GetBackgroundColor(&around));
        static_cast<void>(desktop->GetMonitorDevicePathCount(&count));
    }
    struct Screen
    {
        RECT rect{};
        std::wstring file;
    };
    std::vector<Screen> screens;
    for (UINT i = 0; i < count; ++i)
    {
        wil::unique_cotaskmem_string path;
        wil::unique_cotaskmem_string file;
        Screen screen;
        if (SUCCEEDED(desktop->GetMonitorDevicePathAt(i, &path)) && path &&
            SUCCEEDED(desktop->GetMonitorRECT(path.get(), &screen.rect)) &&
            screen.rect.right > screen.rect.left)
        {
            if (SUCCEEDED(desktop->GetWallpaper(path.get(), &file)) && file)
            {
                screen.file = file.get();
            }
            screens.push_back(std::move(screen));
        }
    }
    if (screens.empty())
    {
        screens.push_back(
            {{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)}, classicWallpaper()});
    }
    for (const Screen& screen : screens)
    {
        WIN32_FILE_ATTRIBUTE_DATA facts{}; // another picture in the same file is another wallpaper
        static_cast<void>(GetFileAttributesExW(screen.file.c_str(), GetFileExInfoStandard, &facts));
        answer.said +=
            std::format(L"{} {} {} {} {} {} {}\n", screen.rect.left, screen.rect.top, screen.rect.right,
                        screen.rect.bottom, facts.ftLastWriteTime.dwHighDateTime,
                        facts.ftLastWriteTime.dwLowDateTime, screen.file);
    }
    answer.said += std::format(L"{} {}", static_cast<int>(position), around);
    if (answer.said == last)
    {
        return answer;
    }
    RECT all = screens.front().rect;
    for (const Screen& screen : screens)
    {
        all.left = std::min(all.left, screen.rect.left);
        all.top = std::min(all.top, screen.rect.top);
        all.right = std::max(all.right, screen.rect.right);
        all.bottom = std::max(all.bottom, screen.rect.bottom);
    }
    std::map<std::wstring, Picture> pictures;
    for (const Screen& screen : screens)
    {
        const std::wstring file = screen.file.empty() ? std::wstring() : screen.file;
        if (!pictures.contains(file))
        {
            constexpr UINT kSide = 640; // enough for a screen eight times larger
            pictures.emplace(file, load(file, kSide));
        }
        const Picture& picture = pictures.at(file);
        if (!file.empty() && picture.tiny.empty())
        {
            answer.said.clear(); // still being written, perhaps: read again the next time
        }
        const RECT& at = screen.rect;
        const int width = at.right - at.left;
        const int height = at.bottom - at.top;
        SmallPicture tiny;
        if (position == DWPOS_SPAN && screens.size() > 1)
        {
            // One picture over all of them: this monitor's part of it.
            const SmallPicture whole =
                placed(picture, position, around, all.right - all.left, all.bottom - all.top);
            tiny.width = std::max(1, width / kShrink);
            tiny.height = std::max(1, height / kShrink);
            for (int y = 0; y < tiny.height; ++y)
            {
                for (int x = 0; x < tiny.width; ++x)
                {
                    const int sx =
                        std::min(whole.width - 1, x + (static_cast<int>(at.left - all.left) / kShrink));
                    const int sy =
                        std::min(whole.height - 1, y + (static_cast<int>(at.top - all.top) / kShrink));
                    const auto from =
                        whole.rgb.begin() + ((static_cast<std::ptrdiff_t>(sy) * whole.width) + sx) * 3;
                    tiny.rgb.insert(tiny.rgb.end(), from, from + 3);
                }
            }
        }
        else
        {
            tiny = placed(picture, position, around, width, height);
        }
        if (answer.colors.empty() || (at.left == 0 && at.top == 0))
        {
            answer.colors = colorsOf(tiny, 8);
        }
        answer.views.push_back({{at.left, at.top, at.right, at.bottom}, GlassPicture(tiny, kSpread)});
    }
    return answer;
}

void Backdrop::refresh()
{
    if (m_subscribers.empty())
    {
        return; // the next one that asks has it read
    }
    if (m_reading)
    {
        m_again = true;
        return;
    }
    m_reading = true;
    try
    {
        std::thread([last = m_said] {
            Answer answer;
            const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
            try
            {
                answer = read(last);
            }
            catch (const std::exception& e)
            {
                log::warn("glass: the wallpaper: {}", e.what());
            }
            if (SUCCEEDED(com))
            {
                CoUninitialize();
            }
            slint::invoke_from_event_loop([answer = std::move(answer)]() mutable {
                Backdrop& self = instance();
                self.m_reading = false;
                if (self.m_gone)
                {
                    return;
                }
                if (!answer.views.empty())
                {
                    self.m_views = std::move(answer.views);
                    self.m_colors = std::move(answer.colors);
                    self.m_said = std::move(answer.said);
                    log::info("glass: the wallpaper of {} monitor(s), {} colors", self.m_views.size(),
                              self.m_colors.size());
                    const auto subscribers = self.m_subscribers;
                    for (const auto& [id, changed] : subscribers)
                    {
                        changed();
                    }
                }
                if (std::exchange(self.m_again, false))
                {
                    self.refresh();
                }
            });
        }).detach();
    }
    catch (const std::system_error& e)
    {
        m_reading = false;
        log::warn("glass: no thread to read the wallpaper: {}", e.what());
    }
}

std::size_t Backdrop::subscribe(std::function<void()> changed)
{
    const std::size_t id = m_next++;
    m_subscribers.emplace(id, std::move(changed));
    watch();
    if (!m_reading)
    {
        refresh();
    }
    return id;
}

void Backdrop::unsubscribe(std::size_t id)
{
    m_subscribers.erase(id);
}

const Backdrop::View* Backdrop::viewOf(const bar::Rect& part) const noexcept
{
    const std::int32_t x = (part.left + part.right) / 2;
    const std::int32_t y = (part.top + part.bottom) / 2;
    const View* nearest = nullptr;
    std::int64_t best = 0;
    for (const View& view : m_views)
    {
        const std::int64_t dx = std::max({view.screen.left - x, 0, x - view.screen.right});
        const std::int64_t dy = std::max({view.screen.top - y, 0, y - view.screen.bottom});
        if (const std::int64_t away = (dx * dx) + (dy * dy); nearest == nullptr || away < best)
        {
            nearest = &view;
            best = away;
        }
    }
    return nearest;
}

namespace
{

GlassRect shareOf(const bar::Rect& part, const bar::Rect& screen) noexcept
{
    const double width = std::max(1, screen.width());
    const double height = std::max(1, screen.height());
    return {(part.left - screen.left) / width, (part.top - screen.top) / height,
            (part.right - screen.left) / width, (part.bottom - screen.top) / height};
}

} // namespace

slint::Image Backdrop::behind(const bar::Rect& part, int width, int height) const
{
    const View* view = viewOf(part);
    return view != nullptr ? view->glass.behind(shareOf(part, view->screen), width, height) : slint::Image();
}

slint::Image groundOver(const GlassPicture* glass, const GlassRect& share, int width, int height,
                        const Finish& finish)
{
    if (width <= 0 || height <= 0)
    {
        return {};
    }
    std::vector<float> rgb;
    domain::Color whole = finish.tint;
    if (glass != nullptr && showsThrough(finish.material))
    {
        rgb = glass->through(share, width, height);
        whole = glass->mean(share);
    }
    if (rgb.empty())
    {
        rgb.reserve(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3);
        for (std::int64_t i = 0; i < std::int64_t{width} * height; ++i)
        {
            rgb.push_back(whole.r);
            rgb.push_back(whole.g);
            rgb.push_back(whole.b);
        }
    }
    lay(rgb, width, height, finish, whole);
    return smoothPicture(rgb, width, height);
}

slint::Image Backdrop::ground(const bar::Rect& part, int width, int height, const Finish& finish) const
{
    const View* view = viewOf(part);
    return groundOver(view != nullptr ? &view->glass : nullptr,
                      view != nullptr ? shareOf(part, view->screen) : GlassRect{}, width, height, finish);
}

std::vector<std::uint32_t> Backdrop::groundPixels(const bar::Rect& part, const Finish& finish) const
{
    std::vector<std::uint32_t> out;
    const auto picture = ground(part, part.width(), part.height(), finish).to_rgb8();
    if (picture)
    {
        out.reserve(static_cast<std::size_t>(picture->width()) * picture->height());
        for (const slint::Rgb8Pixel& pixel : *picture)
        {
            out.push_back(0xFF000000U | (std::uint32_t{pixel.r} << 16U) | (std::uint32_t{pixel.g} << 8U) |
                          pixel.b);
        }
    }
    return out;
}

std::optional<domain::Color> Backdrop::colorBehind(const bar::Rect& part) const
{
    const View* view = viewOf(part);
    return view != nullptr ? std::optional(view->glass.mean(shareOf(part, view->screen))) : std::nullopt;
}

void Backdrop::shutdown()
{
    m_gone = true;
    m_subscribers.clear();
    if (auto* loop = Win32Platform::current(); loop != nullptr && m_watch)
    {
        loop->unwatch(m_watch->changed.get());
    }
    m_watch.reset();
}

} // namespace rmw::barapp

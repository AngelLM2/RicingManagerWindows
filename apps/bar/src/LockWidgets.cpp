#include "LockWidgets.hpp"

#include "AskCore.hpp"
#include "Backdrop.hpp"
#include "DeskCard.hpp"
#include "Panel.hpp"
#include "Personal.hpp"
#include "Pictures.hpp"
#include "ScreenWatch.hpp"
#include "Surface.hpp"
#include "Trim.hpp"

#include "rmw/bar/Desk.hpp"
#include "rmw/base/Limits.hpp"
#include "rmw/base/Log.hpp"
#include "rmw/platform/FileSystem.hpp"

#include <windows.h>

#include <shobjidl.h>
#include <wil/com.h>
#include <wil/resource.h>
#include <wincodec.h>

#include <objbase.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <format>
#include <span>
#include <system_error>
#include <thread>
#include <tuple>
#include <utility>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Value;
using namespace std::chrono_literals;

constexpr int kShrink = 8;      // the picture behind the glass, as Backdrop's
constexpr double kSpread = 4.5; // of its pixels
constexpr auto kTick = 250ms;
constexpr auto kAtMost = 25s; // for a photo or the weather to come
constexpr int kWarm = 5;      // ticks: a photo fades in for half a second
constexpr auto kSettles = 4s; // a look goes on, the wallpaper with it
constexpr auto kAgain = 15min;
constexpr auto kHour = 1h;
constexpr auto kOld = 3h;                        // what the weather says of the next hours
constexpr std::int64_t kMostPixels = 16'000'000; // more is drawn at half the size: Windows fills the screen
constexpr float kQuality = 0.92F;                // of the JPEG

// COM for a thread of ours.
class Apartment
{
public:
    Apartment()
        : m_done(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)))
    {
    }
    ~Apartment()
    {
        if (m_done)
        {
            CoUninitialize();
        }
    }
    Apartment(const Apartment&) = delete;
    Apartment& operator=(const Apartment&) = delete;
    Apartment(Apartment&&) = delete;
    Apartment& operator=(Apartment&&) = delete;

private:
    bool m_done;
};

template <class Work>
bool inBackground(Work work)
{
    try
    {
        std::thread([work = std::move(work)]() mutable {
            const Apartment com;
            work();
        }).detach();
        return true;
    }
    catch (const std::system_error& e)
    {
        log::warn("lock screen: no thread: {}", e.what());
        return false;
    }
}

// The wallpaper of the main monitor (whose corner is 0, 0), and the color around it.
std::pair<std::wstring, domain::Color> wallpaperNow()
{
    const COLORREF system = GetSysColor(COLOR_BACKGROUND);
    std::pair<std::wstring, domain::Color> out;
    out.second = {GetRValue(system), GetGValue(system), GetBValue(system), 255};
    wil::com_ptr_nothrow<IDesktopWallpaper> desktop;
    UINT count = 0;
    if (SUCCEEDED(CoCreateInstance(CLSID_DesktopWallpaper, nullptr, CLSCTX_ALL, IID_PPV_ARGS(desktop.put()))))
    {
        COLORREF around = 0;
        if (SUCCEEDED(desktop->GetBackgroundColor(&around)))
        {
            out.second = {GetRValue(around), GetGValue(around), GetBValue(around), 255};
        }
        static_cast<void>(desktop->GetMonitorDevicePathCount(&count));
    }
    for (UINT i = 0; i < count; ++i)
    {
        wil::unique_cotaskmem_string path;
        wil::unique_cotaskmem_string file;
        RECT rect{};
        if (SUCCEEDED(desktop->GetMonitorDevicePathAt(i, &path)) && path &&
            SUCCEEDED(desktop->GetMonitorRECT(path.get(), &rect)) && rect.left == 0 && rect.top == 0 &&
            rect.right > 0 && SUCCEEDED(desktop->GetWallpaper(path.get(), &file)) && file)
        {
            out.first = file.get();
            return out;
        }
    }
    std::array<wchar_t, MAX_PATH> classic{};
    if (SystemParametersInfoW(SPI_GETDESKWALLPAPER, static_cast<UINT>(classic.size()), classic.data(), 0) !=
        FALSE)
    {
        out.first = classic.data();
    }
    return out;
}

// A picture of three bytes a pixel (blue, green, red) as a JPEG; empty when Windows refuses.
std::vector<std::byte> jpegOf(std::vector<std::uint8_t>& bgr, int width, int height)
{
    wil::com_ptr_nothrow<IWICImagingFactory> wic;
    wil::com_ptr_nothrow<IStream> stream;
    wil::com_ptr_nothrow<IWICBitmapEncoder> encoder;
    wil::com_ptr_nothrow<IWICBitmapFrameEncode> frame;
    wil::com_ptr_nothrow<IPropertyBag2> options;
    WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
    const UINT stride = static_cast<UINT>(width) * 3;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(wic.put()))) ||
        FAILED(CreateStreamOnHGlobal(nullptr, TRUE, stream.put())) ||
        FAILED(wic->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, encoder.put())) ||
        FAILED(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache)) ||
        FAILED(encoder->CreateNewFrame(frame.put(), options.put())))
    {
        return {};
    }
    std::array<wchar_t, 13> name = {L"ImageQuality"};
    PROPBAG2 option{};
    option.pstrName = name.data();
    VARIANT quality{};
    quality.vt = VT_R4;
    quality.fltVal = kQuality;
    static_cast<void>(options->Write(1, &option, &quality)); // else Windows' own quality
    if (FAILED(frame->Initialize(options.get())) ||
        FAILED(frame->SetSize(static_cast<UINT>(width), static_cast<UINT>(height))) ||
        FAILED(frame->SetPixelFormat(&format)) || format != GUID_WICPixelFormat24bppBGR ||
        FAILED(frame->WritePixels(static_cast<UINT>(height), stride, static_cast<UINT>(bgr.size()),
                                  bgr.data())) ||
        FAILED(frame->Commit()) || FAILED(encoder->Commit()))
    {
        return {};
    }
    STATSTG facts{};
    if (FAILED(stream->Stat(&facts, STATFLAG_NONAME)) || facts.cbSize.QuadPart == 0 ||
        facts.cbSize.QuadPart > limits::kImageMaxBytes ||
        FAILED(stream->Seek(LARGE_INTEGER{}, STREAM_SEEK_SET, nullptr)))
    {
        return {};
    }
    std::vector<std::byte> out(static_cast<std::size_t>(facts.cbSize.QuadPart));
    ULONG read = 0;
    if (FAILED(stream->Read(out.data(), static_cast<ULONG>(out.size()), &read)) || read != out.size())
    {
        return {};
    }
    return out;
}

bool batterySaver() noexcept
{
    SYSTEM_POWER_STATUS power{};
    return GetSystemPowerStatus(&power) != FALSE && power.SystemStatusFlag == 1;
}

std::chrono::milliseconds untilTomorrow() noexcept
{
    SYSTEMTIME now{};
    GetLocalTime(&now);
    const auto passed =
        std::chrono::hours(now.wHour) + std::chrono::minutes(now.wMinute) + std::chrono::seconds(now.wSecond);
    return std::chrono::hours(24) - passed + 5s;
}

} // namespace

LockWidgets::LockWidgets(std::filesystem::path dataDirectory)
    : m_data(std::move(dataDirectory))
{
    m_subscription = Personal::instance().subscribe([this] {
        if (!m_plan)
        {
            return;
        }
        if (std::string now = personalOf(*m_plan); now != m_personal)
        {
            m_personal = std::move(now);
            soon(kSettles);
        }
    });
}

LockWidgets::~LockWidgets()
{
    Personal::instance().unsubscribe(m_subscription);
    letGo();
}

std::string LockWidgets::personalOf(const bar::LockPlan& plan)
{
    const PersonalData& data = Personal::instance().data();
    std::string out;
    for (const auto& widget : plan.widgets)
    {
        if (widget.kind == "photos")
        {
            for (const std::string& from : data.photos)
            {
                out += from + "\n";
            }
        }
        else if (widget.kind == "weather" && data.place)
        {
            out += data.place->name + "\n";
        }
        else if (widget.kind == "countdown")
        {
            if (const auto first = data.countdowns.find(0); first != data.countdowns.end())
            {
                out += first->second.title + "\n" + first->second.day + "\n";
            }
        }
    }
    return out;
}

void LockWidgets::show(const bar::LockPlan& plan, const Screen& screen, const std::string& language)
{
    bar::Plan alone;
    alone.lock = plan;
    Screen fitting = screen;
    auto& canvas = fitting.canvas;
    while (std::int64_t{canvas.width} * canvas.height > kMostPixels)
    {
        canvas.width /= 2;
        canvas.height /= 2;
        canvas.scale /= 2.0;
    }
    std::string key = std::format("{}|{}|{}|{}|{}", bar::toJson(alone), canvas.width, canvas.height,
                                  canvas.scale, language);
    m_screen = fitting;
    if (key == m_key)
    {
        return;
    }
    m_key = std::move(key);
    m_plan = plan;
    m_personal = personalOf(plan);
    soon(kSettles);
}

void LockWidgets::soon(std::chrono::milliseconds after)
{
    letGo(); // what is being drawn is of before
    m_asked = true;
    m_next.start(slint::TimerMode::SingleShot, after, [this] { look(); });
}

bool LockWidgets::hasWeather() const
{
    return m_plan &&
           std::ranges::find(m_plan->widgets, "weather", &domain::DeskWidget::kind) != m_plan->widgets.end();
}

bool LockWidgets::fresh() const
{
    return m_drawnDay == todayText() &&
           (!hasWeather() || std::chrono::steady_clock::now() - m_drawnAt < kOld);
}

std::string LockWidgets::gist() const
{
    std::string out;
    for (const Card& card : m_cards)
    {
        out += card.feed->gist();
    }
    return out;
}

void LockWidgets::later()
{
    std::chrono::milliseconds after = untilTomorrow();
    if (hasWeather())
    {
        after =
            std::min(after, m_missing ? std::chrono::milliseconds(kAgain) : std::chrono::milliseconds(kHour));
    }
    if (m_asked)
    {
        after = std::min(after, std::chrono::milliseconds(kAgain)); // until it is drawn
    }
    m_next.start(slint::TimerMode::SingleShot, after, [this] { look(); });
}

void LockWidgets::look()
{
    if (!m_plan || m_screen.canvas.width <= 0 || m_screen.canvas.height <= 0)
    {
        return;
    }
    if (!m_asked && !hasWeather() && fresh())
    {
        later(); // woken a little early
        return;
    }
    // Nothing over a game; nor for the weather's sake while Windows saves the battery.
    if (fullscreenOn(m_screen.monitor) || (!m_asked && batterySaver()))
    {
        m_next.start(slint::TimerMode::SingleShot, kAgain, [this] { look(); });
        return;
    }
    begin();
}

void LockWidgets::begin()
{
    letGo();
    m_missing = false;
    m_widgets.clear();
    for (const auto& widget : m_plan->widgets)
    {
        if (widget.kind != "weather" || Personal::instance().data().place)
        {
            m_widgets.push_back(widget); // the weather of nowhere is a card that asks for a city
        }
    }
    const int width = std::max(1, m_screen.canvas.width / kShrink);
    const int height = std::max(1, m_screen.canvas.height / kShrink);
    const bool started = inBackground([picture = m_plan->picture.native(), width, height, job = m_job, this,
                                       alive = std::weak_ptr<int>(m_alive)] {
        Ground ground;
        ground.file = picture;
        try
        {
            if (ground.file.empty())
            {
                std::tie(ground.file, ground.color) = wallpaperNow();
            }
            ground.tiny.width = width;
            ground.tiny.height = height;
            ground.tiny.rgb = coverPicture(ground.file, width, height);
            const bool plain = ground.tiny.empty();
            if (plain)
            {
                ground.file.clear(); // no picture there: its color
                ground.tiny.rgb.clear();
                for (int i = 0; i < width * height; ++i)
                {
                    ground.tiny.rgb.insert(ground.tiny.rgb.end(),
                                            {ground.color.r, ground.color.g, ground.color.b});
                }
            }
            else
            {
                for (std::size_t i = 0; i + 2 < ground.tiny.rgb.size(); i += 3)
                {
                    std::swap(ground.tiny.rgb[i], ground.tiny.rgb[i + 2]);
                }
            }
        }
        catch (const std::exception& e)
        {
            log::warn("lock screen: the picture: {}", e.what());
            return; // looked at again later
        }
        slint::invoke_from_event_loop([ground = std::move(ground), job, this, alive]() mutable {
            if (alive.expired() || job != m_job)
            {
                return;
            }
            m_glass = GlassPicture(ground.tiny, kSpread);
            ground.tiny = {};
            m_ground = std::move(ground);
            layOut();
        });
    });
    // Also when nothing comes back.
    later();
    if (!started)
    {
        letGo();
    }
}

void LockWidgets::layOut()
{
    m_cards.clear();
    if (!m_definition)
    {
        m_definition = deskDefinition();
    }
    if (!m_definition)
    {
        return;
    }
    std::vector<domain::DeskSize> sizes;
    for (const auto& widget : m_widgets)
    {
        sizes.push_back(widget.size);
    }
    const bar::LockCanvas& canvas = m_screen.canvas;
    const bar::LockLayout layout = bar::lockPlaces(canvas, m_plan->side, sizes);
    for (std::size_t i = 0; i < layout.rects.size() && i < m_widgets.size(); ++i)
    {
        Card card;
        card.widget = m_widgets[i];
        card.rect = layout.rects[i];
        card.factor =
            layout.scale < 1.75 ? 2 : 1; // as on the desktop: from there on the pixels are small enough
        card.view = OffscreenView::make(*m_definition);
        if (!card.view)
        {
            log::warn("lock screen: a {} cannot be drawn", card.widget.kind);
            continue;
        }
        const Instance& instance = card.view->instance();
        const double drawn = layout.scale * card.factor;
        const int width = card.rect.width() * static_cast<int>(card.factor);
        const int height = card.rect.height() * static_cast<int>(card.factor);
        useBarFont(card.view->window());
        setKind(instance, card.widget);
        card.view->resize(width, height, drawn);
        const GlassRect share{static_cast<double>(card.rect.left) / canvas.width,
                              static_cast<double>(card.rect.top) / canvas.height,
                              static_cast<double>(card.rect.right) / canvas.width,
                              static_cast<double>(card.rect.bottom) / canvas.height};
        const CardColors colors = cardColors(card.widget, m_glass.mean(share), std::nullopt, drawn);
        setColors(instance, colors);
        if (colors.finish)
        {
            instance->set_property("ground",
                                   Value(groundOver(&m_glass, share, width, height, *colors.finish)));
        }
        card.feed = makeDeskFeed({.widget = card.widget,
                                  .number = 0,
                                  .instance = instance,
                                  .scale = drawn,
                                  .edit = [](const std::function<void(domain::DeskWidget&)>&) {},
                                  .ask = [](int) {}});
        if (!card.feed)
        {
            continue;
        }
        card.feed->dressed(colors.ink, colors.accent);
        m_cards.push_back(std::move(card));
    }
    m_warm = 0;
    m_since = std::chrono::steady_clock::now();
    m_waiting.start(slint::TimerMode::Repeated, kTick, [this] { wait(); });
}

void LockWidgets::wait()
{
    const bool late = std::chrono::steady_clock::now() - m_since > kAtMost;
    std::vector<std::string> nothing;
    bool ready = true;
    for (const Card& card : m_cards)
    {
        const auto still = card.feed->still();
        if (still == DeskFeed::Still::Nothing || (late && still == DeskFeed::Still::Waiting))
        {
            nothing.push_back(card.widget.kind);
        }
        ready = ready && still == DeskFeed::Still::Ready;
    }
    if (!nothing.empty())
    {
        if (std::ranges::find(nothing, "weather") != nothing.end())
        {
            m_missing = true;
            if (!m_asked && fresh())
            {
                letGo(); // the one there is says more than none
                later();
                return;
            }
        }
        // Without them the others have other places.
        std::erase_if(m_widgets, [&](const domain::DeskWidget& widget) {
            return std::ranges::find(nothing, widget.kind) != nothing.end();
        });
        layOut();
        return;
    }
    if (!ready)
    {
        return;
    }
    if (!m_asked && fresh() && gist() == m_drawnGist)
    {
        letGo(); // it would say the same
        later();
        return;
    }
    std::vector<Shot> shots;
    for (Card& card : m_cards)
    {
        shots.push_back(shoot(card));
    }
    // What fades in or turns in a card starts with its first drawing.
    if (++m_warm >= kWarm || m_cards.empty())
    {
        finish(std::move(shots));
    }
}

LockWidgets::Shot LockWidgets::shoot(Card& card) const
{
    Shot out;
    const auto width = static_cast<std::uint32_t>(card.rect.width());
    const auto height = static_cast<std::uint32_t>(card.rect.height());
    if (card.widget.style == domain::DeskStyle::Clear)
    {
        Surface surface;
        surface.resize(width, height, card.factor);
        const Instance& instance = card.view->instance();
        surface.paint(
            [&](std::span<slint::Rgb8Pixel> buffer, std::size_t stride) { card.view->draw(buffer, stride); },
            true,
            [&](bool white) {
                instance->set_property("matte",
                                       Value(slint::Brush(white ? slint::Color::from_rgb_uint8(255, 255, 255)
                                                                : slint::Color::from_rgb_uint8(0, 0, 0))));
            });
        const auto pixels = surface.pixels();
        out.left = card.rect.left;
        out.top = card.rect.top;
        out.width = card.rect.width();
        out.pixels.assign(pixels.begin(), pixels.end());
        return out;
    }
    const double scale = card.rect.width() / bar::deskExtent(card.widget.size).width;
    PanelShape shape;
    shape.margin = static_cast<std::int32_t>(std::lround(kCardShadow * scale));
    shape.radius = kCardRadius * scale;
    shape.shadow = kCardShadowDepth;
    PanelFrame frame;
    frame.resize(width, height, card.factor, shape);
    card.view->draw(frame.drawn(), frame.stride());
    out.left = card.rect.left - shape.margin;
    out.top = card.rect.top - shape.margin;
    out.width = static_cast<std::int32_t>(frame.outerWidth());
    out.pixels.resize(std::size_t{frame.outerWidth()} * frame.outerHeight());
    frame.composeAll(out.pixels);
    return out;
}

void LockWidgets::finish(std::vector<Shot> shots)
{
    m_drawnGist = gist();
    m_waiting.stop();
    m_cards.clear();
    const bool started = inBackground(
        [shots = std::move(shots), file = m_ground->file, color = m_ground->color,
         width = m_screen.canvas.width, height = m_screen.canvas.height,
         to = m_data / L"bar" / L"lockscreen.jpg", job = m_job, this, alive = std::weak_ptr<int>(m_alive)] {
            bool worked = false;
            try
            {
                std::vector<std::uint8_t> picture;
                if (!file.empty())
                {
                    picture = coverPicture(file, width, height);
                }
                if (picture.empty())
                {
                    const std::array<std::uint8_t, 3> plain = {color.b, color.g, color.r};
                    picture.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3);
                    for (std::size_t i = 0; i < picture.size(); ++i)
                    {
                        picture[i] = plain[i % 3];
                    }
                }
                for (const Shot& shot : shots)
                {
                    bar::layOver(picture, width, height, shot.pixels, shot.width, shot.left, shot.top);
                }
                const std::vector<std::byte> jpeg = jpegOf(picture, width, height);
                if (jpeg.empty())
                {
                    log::warn("lock screen: Windows does not write the picture");
                }
                else if (auto written = platform::writeFileAtomic(to, jpeg); !written)
                {
                    log::warn("lock screen: {}", written.error().toString());
                }
                else
                {
                    worked = true;
                }
            }
            catch (const std::exception& e)
            {
                log::warn("lock screen: {}", e.what());
            }
            slint::invoke_from_event_loop([worked, job, this, alive] {
                if (!alive.expired() && job == m_job)
                {
                    drawn(worked);
                }
            });
        });
    if (!started)
    {
        letGo();
        later();
    }
}

void LockWidgets::drawn(bool worked)
{
    if (worked && askCore(m_data, L"lockscreen-drawn"))
    {
        m_drawnDay = todayText();
        m_drawnAt = std::chrono::steady_clock::now();
        m_asked = false;
        log::info("lock screen: drawn, {}x{}", m_screen.canvas.width, m_screen.canvas.height);
    }
    letGo();
    later();
    slint::Timer::single_shot(2s, [] { giveBackMemory(); });
}

void LockWidgets::letGo()
{
    ++m_job;
    m_waiting.stop();
    m_cards.clear();
    m_ground.reset();
    m_glass = {};
}

} // namespace rmw::barapp

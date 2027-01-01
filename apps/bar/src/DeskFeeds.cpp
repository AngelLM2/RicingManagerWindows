#include "DeskFeeds.hpp"

#include "Almanac.hpp"
#include "Glass.hpp"
#include "Lyrics.hpp"
#include "Personal.hpp"
#include "StudyLink.hpp"
#include "Pictures.hpp"
#include "Prints.hpp"
#include "Prompt.hpp"
#include "Water.hpp"
#include "Weather.hpp"

#include "rmw/bar/Desk.hpp"
#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/providers/Media.hpp"
#include "rmw/providers/System.hpp"

#include <windows.h>

#include <shlobj.h>
#include <shobjidl.h>
#include <wil/com.h>
#include <wil/resource.h>

#include <knownfolders.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cwctype>
#include <filesystem>
#include <format>
#include <mutex>
#include <random>
#include <system_error>
#include <thread>
#include <utility>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Struct;
using slint::interpreter::Value;
using namespace std::chrono_literals;

Value text(std::string_view words)
{
    return Value(slint::SharedString(words));
}

template <class Rows>
Value modelOf(Rows&& rows)
{
    return Value(std::shared_ptr<slint::Model<Value>>(
        std::make_shared<slint::VectorModel<Value>>(std::forward<Rows>(rows))));
}

struct LocalTime
{
    std::chrono::year_month_day day{};
    int hour = 0;
    int minute = 0;
    int second = 0;
};

LocalTime localTime()
{
    SYSTEMTIME now{};
    GetLocalTime(&now);
    return {std::chrono::year{now.wYear} / std::chrono::month{now.wMonth} / std::chrono::day{now.wDay},
            now.wHour, now.wMinute, now.wSecond};
}

unsigned weekdayOf(std::chrono::year_month_day day)
{
    return std::chrono::weekday(std::chrono::sys_days(day)).c_encoding();
}

// Whether the user's Windows writes the time with AM and PM.
bool twelveHours()
{
    std::array<wchar_t, 80> picture{};
    return GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SSHORTTIME, picture.data(),
                           static_cast<int>(picture.size())) > 0 &&
           std::wstring_view(picture.data()).find(L'h') != std::wstring_view::npos;
}

bool mondayFirst()
{
    std::array<wchar_t, 4> first{};
    return GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_IFIRSTDAYOFWEEK, first.data(),
                           static_cast<int>(first.size())) > 0 &&
           first[0] == L'0';
}

// ---- the time -----------------------------------------------------------------------------------------

class ClockFeed final : public DeskFeed
{
public:
    explicit ClockFeed(Context context)
        : DeskFeed(std::move(context))
        , m_twelve(twelveHours())
    {
        show();
        m_timer.start(slint::TimerMode::Repeated, 1s, [this] { show(); });
    }

    [[nodiscard]] std::vector<PopupRow> rows() const override
    {
        const bool pt = portuguese();
        const std::string face = setting("face", "digital");
        return {{.id = "face:digital",
                 .label = pt ? "N\u00FAmeros" : "Digits",
                 .icon = "text",
                 .checked = face == "digital"},
                {.id = "face:dots",
                 .label = pt ? "Pontinhos" : "Dots",
                 .icon = "grip",
                 .checked = face == "dots"},
                {.id = "face:analog",
                 .label = pt ? "Ponteiros" : "Hands",
                 .icon = "clock",
                 .checked = face == "analog"}};
    }

    void chosen(std::string_view id) override
    {
        if (id.starts_with("face:"))
        {
            changeSetting("face", domain::Value{std::string(id.substr(5))});
            m_shown.clear();
            show();
        }
    }

private:
    void show()
    {
        const LocalTime now = localTime();
        const std::string face = setting("face", "digital");
        // The hands move every ten seconds; the rest once a minute.
        std::string shown =
            std::format("{}:{}:{}", now.hour, now.minute, face == "analog" ? now.second / 10 : 0);
        if (shown == m_shown)
        {
            return;
        }
        m_shown = std::move(shown);
        const bool pt = portuguese();
        const int hour = m_twelve ? (now.hour % 12 == 0 ? 12 : now.hour % 12) : now.hour;
        const std::string hours = m_twelve ? std::to_string(hour) : std::format("{:02}", hour);
        const std::string minutes = std::format("{:02}", now.minute);
        const unsigned weekday = weekdayOf(now.day);
        std::string day(weekdayName(weekday, pt));
        if (pt && weekday >= 1 && weekday <= 5)
        {
            day += "-feira";
        }
        set("clock", Value(Struct{{"hours", text(hours)},
                                  {"minutes", text(minutes)},
                                  {"day", text(day)},
                                  {"date", text(longDay(now.day, pt))},
                                  {"face", text(face)},
                                  {"hour-turn", Value(((now.hour % 12) + (now.minute / 60.0)) / 12.0)},
                                  {"minute-turn", Value((now.minute + (now.second / 60.0)) / 60.0)}}));
        const std::string digits = std::format("{:02}{:02}", hour, now.minute);
        std::vector<Value> each;
        for (const char digit : digits)
        {
            each.push_back(text(std::string_view(&digit, 1)));
        }
        set("digits", modelOf(std::move(each)));
    }

    bool m_twelve;
    std::string m_shown;
    slint::Timer m_timer;
};

class CalendarFeed final : public DeskFeed
{
public:
    explicit CalendarFeed(Context context)
        : DeskFeed(std::move(context))
    {
        show();
        m_timer.start(slint::TimerMode::Repeated, 20s, [this] { show(); });
    }

private:
    void show()
    {
        const LocalTime now = localTime();
        if (now.day == m_shown)
        {
            return;
        }
        m_shown = now.day;
        const bool pt = portuguese();
        const unsigned first = mondayFirst() ? 1 : 0;
        std::vector<Value> names;
        for (unsigned i = 0; i < 7; ++i)
        {
            names.push_back(text(weekdayLetter(first + i, pt)));
        }
        std::vector<Value> days;
        for (const MonthDay& day : monthOf(now.day, first))
        {
            days.emplace_back(Struct{{"text", text(std::to_string(day.day))},
                                     {"today", Value(day.today)},
                                     {"faint", Value(day.faint)}});
        }
        const auto month = static_cast<unsigned>(now.day.month());
        set("calendar", Value(Struct{{"month", text(monthName(month, pt))},
                                     {"year", text(std::to_string(static_cast<int>(now.day.year())))},
                                     {"weekday", text(weekdayName(weekdayOf(now.day), pt))},
                                     {"day", text(std::to_string(static_cast<unsigned>(now.day.day())))},
                                     {"names", modelOf(std::move(names))},
                                     {"days", modelOf(std::move(days))}}));
    }

    std::chrono::year_month_day m_shown{};
    slint::Timer m_timer;
};

class CountdownFeed final : public DeskFeed
{
public:
    explicit CountdownFeed(Context context)
        : DeskFeed(std::move(context))
    {
        show();
        m_subscription = Personal::instance().subscribe([this] { show(); });
        m_timer.start(slint::TimerMode::Repeated, 30s, [this] { show(); });
    }
    ~CountdownFeed() override { Personal::instance().unsubscribe(m_subscription); }
    CountdownFeed(const CountdownFeed&) = delete;
    CountdownFeed& operator=(const CountdownFeed&) = delete;
    CountdownFeed(CountdownFeed&&) = delete;
    CountdownFeed& operator=(CountdownFeed&&) = delete;

    void act(std::string_view /*what*/) override { m_context.ask(0); }
    [[nodiscard]] std::vector<PopupRow> rows() const override
    {
        const bool pt = portuguese();
        const bool ring = setting("face", "dots") == "ring";
        return {{.id = "day", .label = pt ? "Mudar o dia" : "Change the day", .icon = "edit"},
                {.id = "face:dots", .label = pt ? "Pontinhos" : "Dots", .icon = "grip", .checked = !ring},
                {.id = "face:ring", .label = pt ? "Anel" : "Ring", .icon = "countdown", .checked = ring}};
    }
    void chosen(std::string_view id) override
    {
        if (id.starts_with("face:"))
        {
            changeSetting("face", domain::Value{std::string(id.substr(5))});
            show();
            return;
        }
        m_context.ask(0);
    }

    [[nodiscard]] DeskForm form(int /*what*/) override
    {
        const bool pt = portuguese();
        const auto& all = Personal::instance().data().countdowns;
        const auto known = all.find(m_context.number);
        const auto day = known != all.end() ? parseDay(known->second.day) : std::nullopt;
        DeskForm form;
        form.heading = pt ? "Contagem regressiva" : "Countdown";
        form.icon = "countdown";
        form.label1 = pt ? "O que vem a\u00ED" : "What is coming";
        form.placeholder1 = pt ? "Viagem, anivers\u00E1rio, show..." : "A trip, a birthday, a concert...";
        form.value1 = known != all.end() ? known->second.title : std::string();
        form.label2 = pt ? "Quando" : "When";
        form.placeholder2 = pt ? "dia/m\u00EAs/ano" : "month/day/year";
        form.value2 =
            day ? (pt ? std::format("{:02}/{:02}/{}", static_cast<unsigned>(day->day()),
                                    static_cast<unsigned>(day->month()), static_cast<int>(day->year()))
                      : std::format("{:02}/{:02}/{}", static_cast<unsigned>(day->month()),
                                    static_cast<unsigned>(day->day()), static_cast<int>(day->year())))
                : std::string();
        form.accept = [number = m_context.number, pt](const std::string& title,
                                                      const std::string& when) -> std::string {
            const auto today = localTime().day;
            const auto to = readDay(when, today, pt);
            if (title.empty())
            {
                return pt ? "Escreva o que vem a\u00ED." : "Write what is coming.";
            }
            if (!to)
            {
                return pt ? "N\u00E3o entendi a data. Exemplo: 25/12/2027."
                          : "That is not a day. For example: 12/25/2027.";
            }
            Personal::instance().change(
                [&](PersonalData& data) { data.countdowns[number] = {title, dayText(*to), dayText(today)}; });
            return {};
        };
        return form;
    }

private:
    void show()
    {
        const bool pt = portuguese();
        const auto today = localTime().day;
        const auto& all = Personal::instance().data().countdowns;
        const auto known = all.find(m_context.number);
        std::string title = pt ? "Ano-novo" : "New Year";
        auto day =
            std::chrono::year_month_day{(today.year() + std::chrono::years(1)) / std::chrono::January / 1};
        auto since = std::chrono::year_month_day{today.year() / std::chrono::January / 1};
        if (known != all.end())
        {
            if (const auto to = parseDay(known->second.day))
            {
                title = known->second.title;
                day = *to;
                since = parseDay(known->second.since).value_or(today);
            }
        }
        const std::int64_t left = daysBetween(today, day);
        const std::int64_t whole = std::max<std::int64_t>(1, daysBetween(since, day));
        const std::int64_t shown = std::abs(left);
        const std::string unit = left == 0 ? (pt ? "\u00E9 hoje!" : "today!")
                                 : left < 0
                                     ? (pt ? (shown == 1 ? "dia atr\u00E1s" : "dias atr\u00E1s")
                                           : (shown == 1 ? "day ago" : "days ago"))
                                     : (pt ? (shown == 1 ? "dia" : "dias") : (shown == 1 ? "day" : "days"));
        std::vector<Value> digits;
        for (const char digit : std::to_string(std::min<std::int64_t>(shown, 9'999)))
        {
            digits.push_back(text(std::string_view(&digit, 1)));
        }
        set("digits", modelOf(std::move(digits)));
        set("count",
            Value(
                Struct{{"title", text(title)},
                       {"face", text(setting("face", "dots"))},
                       {"days", text(std::to_string(shown))},
                       {"unit", text(unit)},
                       {"date", text(longDay(day, pt))},
                       {"part", Value(std::clamp(1.0 - (static_cast<double>(std::max<std::int64_t>(0, left)) /
                                                        static_cast<double>(whole)),
                                                 0.0, 1.0))}}));
    }

    std::size_t m_subscription = 0;
    slint::Timer m_timer;
};

class MoonFeed final : public DeskFeed
{
public:
    explicit MoonFeed(Context context)
        : DeskFeed(std::move(context))
    {
        show();
        m_timer.start(slint::TimerMode::Repeated, 600s, [this] { show(); });
    }

protected:
    void resized() override { show(); }

private:
    void show()
    {
        const bool pt = portuguese();
        const double age =
            moonAge(std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
        const double side = m_context.widget.size == domain::DeskSize::Small    ? 84.0
                            : m_context.widget.size == domain::DeskSize::Medium ? 112.0
                                                                                : 220.0;
        set("moon",
            Value(imageFromPixels(moonPicture(static_cast<int>(std::lround(side * m_context.scale)), age))));
        setText("heading", moonName(age, pt));
        setText("words",
                std::format("{}% {}", std::lround(moonLight(age) * 100.0), pt ? "iluminada" : "lit"));
    }

    slint::Timer m_timer;
};

// ---- what is playing -----------------------------------------------------------------------------------

class MusicFeed final : public DeskFeed
{
public:
    explicit MusicFeed(Context context)
        : DeskFeed(std::move(context))
        , m_owner(std::make_shared<Owner>())
        , m_singer([this] {
            if (sung() != m_sung)
            {
                show(m_state); // laid out in another way: the cover has another size
                return;
            }
            tell();
        })
        , m_watcher([owner = m_owner](const providers::MediaState& state) { publish(owner, state); },
                    providers::MediaDetails::Large)
    {
        m_owner->feed = this;
        show({});
    }
    ~MusicFeed() override
    {
        const std::scoped_lock lock(m_owner->mutex);
        m_owner->feed = nullptr;
    }
    MusicFeed(const MusicFeed&) = delete;
    MusicFeed& operator=(const MusicFeed&) = delete;
    MusicFeed(MusicFeed&&) = delete;
    MusicFeed& operator=(MusicFeed&&) = delete;

    void act(std::string_view what) override
    {
        if (what == "toggle")
        {
            m_watcher.toggle();
        }
        else if (what == "next")
        {
            m_watcher.next();
        }
        else if (what == "previous")
        {
            m_watcher.previous();
        }
    }

    [[nodiscard]] std::vector<PopupRow> rows() const override
    {
        // Where they come from is said before they are asked for.
        const bool on = Personal::instance().data().lyrics;
        const bool pt = portuguese();
        return {{.id = "lyrics",
                 .label = on   ? (pt ? "Letra da m\u00FAsica" : "The song's words")
                          : pt ? "Mostrar a letra (busca no lrclib.net)"
                               : "Show the words (from lrclib.net)",
                 .icon = "text",
                 .checked = on}};
    }
    void chosen(std::string_view /*id*/) override
    {
        Personal::instance().change([](PersonalData& data) { data.lyrics = !data.lyrics; });
    }

protected:
    void resized() override
    {
        drawCover();
        tell();
    }

private:
    struct Owner
    {
        std::mutex mutex;
        MusicFeed* feed = nullptr; // UI thread only, and only while it lives
    };

    static void publish(const std::shared_ptr<Owner>& owner, const providers::MediaState& state)
    {
        slint::invoke_from_event_loop([owner, state] {
            MusicFeed* feed = nullptr;
            {
                const std::scoped_lock lock(owner->mutex);
                feed = owner->feed;
            }
            if (feed != nullptr)
            {
                feed->show(state);
            }
        });
    }

    // With the words the cover is small, and they have the room.
    [[nodiscard]] bool sung() const { return Personal::instance().data().lyrics && !m_state.title.empty(); }

    void show(const providers::MediaState& state)
    {
        const bool other = state.cover != m_state.cover || m_state.title != state.title;
        m_state = state;
        if (const bool sings = sung(); other || sings != m_sung)
        {
            m_sung = sings;
            drawCover();
        }
        m_singer.follow(m_state, true);
        tell();
        if (m_state.playing && m_state.lengthSeconds > 0.0)
        {
            m_timer.start(slint::TimerMode::Repeated, 1s, [this] { tell(); });
        }
        else
        {
            m_timer.stop();
        }
    }

    void drawCover()
    {
        m_cover = {};
        if (m_state.cover)
        {
            using domain::DeskSize;
            const DeskSize size = m_context.widget.size;
            const double side = m_sung                     ? (size == DeskSize::Large ? 74.0 : 46.0)
                                : size == DeskSize::Small  ? 70.0
                                : size == DeskSize::Medium ? 124.0
                                                           : 178.0;
            const double corner = !m_sung ? 18.0 : size == DeskSize::Large ? 16.0 : 12.0;
            const int pixels = static_cast<int>(std::lround(side * m_context.scale));
            auto cover = cropped(*m_state.cover, pixels, pixels);
            roundCorners(cover, corner * m_context.scale);
            m_cover = imageFromPixels(cover);
        }
    }

    void tell()
    {
        const double done = m_state.lengthSeconds > 0.0
                                ? std::clamp(positionNow(m_state) / m_state.lengthSeconds, 0.0, 1.0)
                                : 0.0;
        const bool pt = portuguese();
        const std::string_view state = m_singer.state();
        const std::string line = state == "on" ? m_singer.line()
                                 : state == "looking"
                                     ? (pt ? "Procurando a letra..." : "Looking for the words...")
                                 : state == "away" ? (pt ? "Sem internet agora" : "No internet now")
                                                   : (pt ? "Esta m\u00FAsica n\u00E3o tem letra por l\u00E1"
                                                         : "Nobody wrote this one's words down");
        set("music",
            Value(Struct{{"title", text(m_state.title.empty() ? m_state.artist : m_state.title)},
                         {"artist", text(m_state.title.empty()
                                             ? std::string_view(pt ? "Toque algo e ele aparece aqui"
                                                                   : "Play something and it shows here")
                                             : std::string_view(m_state.artist))},
                         {"cover", Value(m_cover)},
                         {"has-cover", Value(m_cover.size().width > 0)},
                         {"playing", Value(m_state.playing)},
                         {"progress", Value(done)},
                         {"empty", text(pt ? "Nada tocando" : "Nothing playing")},
                         {"lyrics", text(!m_sung         ? ""
                                         : state == "on" ? "on"
                                                         : "say")},
                         {"line", text(line)},
                         {"next", text(m_singer.next())},
                         {"turn", Value(static_cast<double>(m_singer.turn()))}}));
    }

    std::shared_ptr<Owner> m_owner;
    providers::MediaState m_state;
    bool m_sung = false;
    slint::Image m_cover;
    slint::Timer m_timer;
    Singer m_singer;
    providers::MediaWatcher m_watcher; // last: stops before the rest goes away
};

// ---- photos ----------------------------------------------------------------------------------------------

bool isPicture(const std::filesystem::path& file)
{
    std::wstring type = file.extension().native();
    std::ranges::transform(type, type.begin(),
                           [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    constexpr std::array<std::wstring_view, 7> kTypes = {L".jpg",  L".jpeg", L".png", L".bmp",
                                                         L".webp", L".heic", L".gif"};
    return std::ranges::find(kTypes, type) != kTypes.end();
}

// The pictures in those files and folders, or in the user's Pictures. Not on the UI thread.
std::vector<std::wstring> findPictures(const std::vector<std::string>& from)
{
    constexpr std::size_t kMost = 2'000;
    std::vector<std::filesystem::path> places;
    for (const auto& one : from)
    {
        places.emplace_back(utf8To16Lossy(one));
    }
    if (places.empty())
    {
        wil::unique_cotaskmem_string path;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Pictures, KF_FLAG_DEFAULT, nullptr, &path)))
        {
            places.emplace_back(path.get());
        }
    }
    std::vector<std::wstring> out;
    for (const auto& place : places)
    {
        std::error_code ec;
        if (std::filesystem::is_regular_file(place, ec))
        {
            out.push_back(place.native());
            continue;
        }
        std::filesystem::recursive_directory_iterator it(
            place, std::filesystem::directory_options::skip_permission_denied, ec);
        for (; !ec && it != std::filesystem::recursive_directory_iterator() && out.size() < kMost;
             it.increment(ec))
        {
            if (it.depth() > 4)
            {
                it.disable_recursion_pending();
            }
            std::error_code one;
            if (it->is_regular_file(one) && isPicture(it->path()))
            {
                out.push_back(it->path().native());
            }
        }
    }
    return out;
}

class PhotosFeed final : public DeskFeed
{
public:
    explicit PhotosFeed(Context context)
        : DeskFeed(std::move(context))
        , m_alive(std::make_shared<int>(0))
        , m_random(std::random_device{}())
    {
        setText("empty", portuguese() ? "Suas fotos aparecem aqui" : "Your photos show here");
        m_photos = Personal::instance().data().photos;
        find();
        m_subscription = Personal::instance().subscribe([this] {
            if (Personal::instance().data().photos != m_photos)
            {
                m_photos = Personal::instance().data().photos;
                find();
            }
        });
        m_timer.start(slint::TimerMode::Repeated, 300s, [this] {
            m_unreadable = 0;
            next();
        });
    }
    ~PhotosFeed() override { Personal::instance().unsubscribe(m_subscription); }
    PhotosFeed(const PhotosFeed&) = delete;
    PhotosFeed& operator=(const PhotosFeed&) = delete;
    PhotosFeed(PhotosFeed&&) = delete;
    PhotosFeed& operator=(PhotosFeed&&) = delete;

    void act(std::string_view what) override
    {
        if (what == "next")
        {
            next();
        }
    }

    [[nodiscard]] std::vector<PopupRow> rows() const override
    {
        const bool pt = portuguese();
        return {{.id = "next", .label = pt ? "Outra foto" : "Another photo", .icon = "next"},
                {.id = "folder", .label = pt ? "Escolher a pasta" : "Choose the folder", .icon = "files"}};
    }
    void chosen(std::string_view id) override
    {
        if (id == "next")
        {
            next();
        }
        else if (id == "folder")
        {
            pickFolder();
        }
    }
    [[nodiscard]] Still still() const override
    {
        return m_shown.size().width > 0 ? Still::Ready
               : m_looked && !m_loading ? Still::Nothing
                                        : Still::Waiting;
    }
    void dressed(const domain::Color& /*ink*/, const domain::Color& accent) override
    {
        if (std::exchange(m_accent, accent) != accent && prints() && m_laid.empty())
        {
            layThem(); // empty prints, until there are photos
        }
    }

protected:
    void resized() override
    {
        if (m_loading)
        {
            m_stretched = true;
            return;
        }
        if (prints())
        {
            readAgain(0);
            return;
        }
        if (m_last.empty())
        {
            return;
        }
        m_loading = true;
        loadPicture(m_last, pixels(m_context.extent.width), pixels(m_context.extent.height),
                    [alive = std::weak_ptr<int>(m_alive), this](providers::IconPixels picture) {
                        if (alive.expired())
                        {
                            return;
                        }
                        m_loading = false;
                        if (!picture.empty())
                        {
                            m_shown = imageFromPixels(picture);
                            set("photo", Value(m_shown)); // the same one: it does not fade
                        }
                        if (std::exchange(m_stretched, false))
                        {
                            resized();
                        }
                    });
    }

private:
    struct Laid
    {
        std::wstring file;
        providers::IconPixels photo;
    };

    void find()
    {
        inBackground([photos = m_photos, alive = std::weak_ptr<int>(m_alive), this] {
            auto found = findPictures(photos);
            slint::invoke_from_event_loop([alive, this, found = std::move(found)]() mutable {
                if (!alive.expired())
                {
                    m_files = std::move(found);
                    m_looked = true;
                    m_last.clear();
                    m_unreadable = 0;
                    m_laid.clear(); // of another folder
                    if (m_files.empty() && prints())
                    {
                        layThem();
                    }
                    next();
                }
            });
        });
    }

    void next()
    {
        if (m_files.empty() || m_loading)
        {
            return;
        }
        std::size_t which = std::uniform_int_distribution<std::size_t>(0, m_files.size() - 1)(m_random);
        if (m_files[which] == m_last && m_files.size() > 1)
        {
            which = (which + 1) % m_files.size();
        }
        m_last = m_files[which];
        m_loading = true;
        const auto done = [alive = std::weak_ptr<int>(m_alive), this,
                           file = m_last](providers::IconPixels picture) {
            if (alive.expired())
            {
                return;
            }
            m_loading = false;
            if (picture.empty())
            {
                // Not a picture after all, or one Windows has no codec for (a phone's .heic): the next,
                // now. A folder of nothing but those is not read whole at once.
                std::erase(m_files, file);
                if (++m_unreadable < kUnreadableInARow && !m_files.empty())
                {
                    next();
                }
                else if (prints())
                {
                    layThem(); // the ones there are
                }
                return;
            }
            m_unreadable = 0;
            if (prints())
            {
                came({file, std::move(picture)});
                return;
            }
            put(imageFromPixels(picture));
            if (std::exchange(m_stretched, false))
            {
                resized(); // while it was being read
            }
        };
        if (prints())
        {
            loadPicture(m_last, printSide(), printSide(), done);
            return;
        }
        loadPicture(m_last, pixels(m_context.extent.width), pixels(m_context.extent.height), done);
    }

    [[nodiscard]] int pixels(double length) const
    {
        return static_cast<int>(std::lround(length * m_context.scale)) + 2;
    }
    [[nodiscard]] std::vector<PrintPlace> places() const
    {
        return printPlaces(m_context.widget.size, m_context.extent.width, m_context.extent.height);
    }
    [[nodiscard]] int printSide() const { return pixels(places().back().photoSide()); }

    // Without a card they are prints, left on the desktop (Prints.hpp).
    [[nodiscard]] bool prints() const { return m_context.widget.style == domain::DeskStyle::Clear; }

    // A new print goes on top, and the oldest one goes.
    void came(Laid photo)
    {
        const std::size_t many = places().size();
        m_laid.push_back(std::move(photo));
        if (m_laid.size() > many)
        {
            m_laid.erase(m_laid.begin());
        }
        if (m_laid.size() < many && m_files.size() > m_laid.size())
        {
            next(); // all of them at once, the first time
            return;
        }
        layThem();
        if (std::exchange(m_stretched, false))
        {
            resized();
        }
    }

    // The same photos, read again as large as they are now.
    void readAgain(std::size_t which)
    {
        if (which >= m_laid.size())
        {
            m_loading = false;
            while (m_laid.size() > places().size())
            {
                m_laid.erase(m_laid.begin());
            }
            layThem();
            if (std::exchange(m_stretched, false))
            {
                resized();
            }
            return;
        }
        m_loading = true;
        loadPicture(m_laid[which].file, printSide(), printSide(),
                    [alive = std::weak_ptr<int>(m_alive), this, which,
                     file = m_laid[which].file](providers::IconPixels picture) {
                        if (alive.expired())
                        {
                            return;
                        }
                        if (which >= m_laid.size() || m_laid[which].file != file)
                        {
                            m_loading = false; // of another folder now
                            next();
                            return;
                        }
                        if (!picture.empty())
                        {
                            m_laid[which].photo = std::move(picture);
                        }
                        readAgain(which + 1);
                    });
    }

    void layThem()
    {
        const auto where = places();
        std::vector<providers::IconPixels> photos(where.size() - std::min(where.size(), m_laid.size()));
        for (std::size_t i = m_laid.size() - std::min(where.size(), m_laid.size()); i < m_laid.size(); ++i)
        {
            photos.push_back(m_laid[i].photo);
        }
        const auto drawn = [this](double length) {
            return static_cast<int>(std::lround(length * m_context.scale));
        };
        put(imageFromPixels(layPrints(drawn(m_context.extent.width), drawn(m_context.extent.height),
                                      m_context.scale, where, photos,
                                      blend(m_accent, {255, 255, 255, 255}, 0.4))));
    }

    void put(const slint::Image& picture)
    {
        set("before", Value(m_shown));
        set("photo", Value(picture));
        set("turn", Value(static_cast<double>(++m_turn)));
        m_shown = picture;
    }

    void pickFolder()
    {
        inBackground([alive = std::weak_ptr<int>(m_alive), this] {
            const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
            std::string folder;
            {
                wil::com_ptr_nothrow<IFileOpenDialog> dialog;
                wil::com_ptr_nothrow<IShellItem> item;
                wil::unique_cotaskmem_string path;
                if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                               IID_PPV_ARGS(dialog.put()))) &&
                    SUCCEEDED(
                        dialog->SetOptions(FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST)) &&
                    SUCCEEDED(dialog->SetTitle(portuguese() ? L"Escolha a pasta das fotos"
                                                            : L"Choose the photos' folder")) &&
                    SUCCEEDED(dialog->Show(nullptr)) && SUCCEEDED(dialog->GetResult(item.put())) &&
                    SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path)
                {
                    folder = utf16To8Lossy(path.get());
                }
            }
            if (SUCCEEDED(com))
            {
                CoUninitialize();
            }
            slint::invoke_from_event_loop([alive, folder = std::move(folder)] {
                if (!alive.expired() && !folder.empty())
                {
                    Personal::instance().change([&](PersonalData& data) { data.photos = {folder}; });
                }
            });
        });
    }

    template <class Work>
    static void inBackground(Work work)
    {
        try
        {
            std::thread([work = std::move(work)]() mutable {
                try
                {
                    work();
                }
                catch (const std::exception& e)
                {
                    log::warn("photos: {}", e.what());
                }
            }).detach();
        }
        catch (const std::system_error& e)
        {
            log::warn("photos: no thread: {}", e.what());
        }
    }

    std::shared_ptr<int> m_alive; // what comes back from other threads asks for it
    std::mt19937 m_random;
    std::vector<std::string> m_photos;
    std::vector<std::wstring> m_files;
    std::wstring m_last;
    std::vector<Laid> m_laid; // the prints' photos, the oldest first
    domain::Color m_accent{0x9A, 0xA2, 0xB4, 255};
    slint::Image m_shown;
    int m_turn = 0;
    static constexpr int kUnreadableInARow = 12;
    int m_unreadable = 0;
    bool m_loading = false;
    bool m_looked = false;    // for the files, once
    bool m_stretched = false; // while one was being read: it came for the size before
    std::size_t m_subscription = 0;
    slint::Timer m_timer;
};

// ---- the weather ------------------------------------------------------------------------------------------

// The last weather that came. Every widget is made anew when the look or the bar changes: the next one shows
// this at once, and does not ask again for what it was told a moment ago. (Of the interface's thread.)
struct LastWeather
{
    std::string name;
    bool fahrenheit = false;
    WeatherNow now;
    std::chrono::steady_clock::time_point at;
};
std::optional<LastWeather>& lastWeather()
{
    static std::optional<LastWeather> last;
    return last;
}

class WeatherFeed final : public DeskFeed
{
public:
    explicit WeatherFeed(Context context)
        : DeskFeed(std::move(context))
        , m_alive(std::make_shared<int>(0))
    {
        std::array<wchar_t, 4> measure{};
        m_fahrenheit = GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_IMEASURE, measure.data(),
                                       static_cast<int>(measure.size())) > 0 &&
                       measure[0] == L'1';
        begin();
        m_subscription = Personal::instance().subscribe([this] {
            const auto& place = Personal::instance().data().place;
            if (place && place->name != m_name)
            {
                begin();
            }
        });
        m_timer.start(slint::TimerMode::Repeated, 1800s, [this] { look(); });
    }
    ~WeatherFeed() override { Personal::instance().unsubscribe(m_subscription); }
    WeatherFeed(const WeatherFeed&) = delete;
    WeatherFeed& operator=(const WeatherFeed&) = delete;
    WeatherFeed(WeatherFeed&&) = delete;
    WeatherFeed& operator=(WeatherFeed&&) = delete;

    [[nodiscard]] Still still() const override
    {
        return m_now.known ? Still::Ready : m_name.empty() || m_failed > 0 ? Still::Nothing : Still::Waiting;
    }
    // A degree more or less says nothing.
    [[nodiscard]] std::string gist() const override
    {
        return m_now.known ? std::format("{}|{}|{}", m_name, weatherIcon(m_now.code, m_now.day),
                                         std::lround(m_now.degrees / 3.0))
                           : std::string();
    }

    void act(std::string_view /*what*/) override { m_context.ask(0); }
    [[nodiscard]] std::vector<PopupRow> rows() const override
    {
        return {
            {.id = "city", .label = portuguese() ? "Escolher a cidade" : "Choose the city", .icon = "home"}};
    }
    void chosen(std::string_view /*id*/) override { m_context.ask(0); }

    [[nodiscard]] DeskForm form(int /*what*/) override
    {
        const bool pt = portuguese();
        DeskForm form;
        form.heading = pt ? "De qual cidade?" : "Which city?";
        form.icon = "partly";
        form.label1 = pt ? "Cidade" : "City";
        form.placeholder1 = pt ? "Florian\u00F3polis" : "Seattle";
        form.accept = [alive = std::weak_ptr<int>(m_alive), this, pt](const std::string& name,
                                                                      const std::string&) -> std::string {
            if (name.empty())
            {
                return pt ? "Escreva o nome da cidade." : "Write the city's name.";
            }
            searchPlaces(name, pt, [alive, this, pt](std::vector<WeatherPlace> places, bool reached) {
                if (alive.expired())
                {
                    return;
                }
                if (places.empty())
                {
                    Prompt::instance().finish(!reached
                                                  ? (pt ? "Sem internet agora. Tente de novo daqui a pouco."
                                                        : "No internet right now. Try again in a moment.")
                                              : pt ? "N\u00E3o achei essa cidade."
                                                   : "No such city was found.");
                    return;
                }
                m_found = std::move(places);
                if (m_found.size() == 1)
                {
                    choose(0);
                    return;
                }
                std::vector<std::string> names;
                for (const auto& place : m_found)
                {
                    names.push_back(place.name);
                }
                Prompt::instance().offer(names);
            });
            return std::string(Prompt::kWait);
        };
        form.choose = [alive = std::weak_ptr<int>(m_alive), this](int which) {
            if (!alive.expired())
            {
                choose(static_cast<std::size_t>(std::max(0, which)));
            }
        };
        return form;
    }

private:
    void choose(std::size_t which)
    {
        if (which < m_found.size())
        {
            const WeatherPlace place = m_found[which];
            Personal::instance().change([&](PersonalData& data) { data.place = place; });
            Prompt::instance().finish({});
        }
    }

    // A place: what is known of it already, and what is not, asked for.
    void begin()
    {
        const auto& place = Personal::instance().data().place;
        m_name = place ? place->name : std::string();
        m_now = {};
        m_failed = 0;
        bool fresh = false;
        if (const auto& last = lastWeather();
            last && last->name == m_name && last->fahrenheit == m_fahrenheit)
        {
            m_now = last->now;
            m_at = last->at;
            fresh = std::chrono::steady_clock::now() - m_at < 10min;
        }
        show();
        if (!fresh)
        {
            look();
        }
    }

    void look()
    {
        const auto& place = Personal::instance().data().place;
        if (!place)
        {
            return;
        }
        askWeather(*place, m_fahrenheit,
                   [alive = std::weak_ptr<int>(m_alive), this, name = place->name,
                    fahrenheit = m_fahrenheit](WeatherNow now) {
                       const auto at = std::chrono::steady_clock::now();
                       if (now.known)
                       {
                           lastWeather() = LastWeather{name, fahrenheit, now, at};
                       }
                       if (alive.expired() || name != m_name)
                       {
                           return;
                       }
                       if (now.known)
                       {
                           m_now = std::move(now);
                           m_at = at;
                           m_failed = 0;
                       }
                       else
                       {
                           // One lost answer is common (a network waking up); a dead line is not worth a
                           // hammer.
                           constexpr std::array kAgain = {5s, 20s, 60s, 300s};
                           m_retry.start(slint::TimerMode::SingleShot,
                                         kAgain[std::min(m_failed, kAgain.size() - 1)], [this] { look(); });
                           ++m_failed;
                       }
                       show();
                   });
    }

    [[nodiscard]] std::string whileEmpty(bool pt) const
    {
        if (m_name.empty())
        {
            return {}; // its button says it
        }
        if (m_failed == 0)
        {
            return pt ? "Vendo como est\u00E1 o tempo..." : "Looking at the weather...";
        }
        return pt ? "Sem not\u00EDcias do tempo" : "No word of the weather";
    }

    void show()
    {
        const bool pt = portuguese();
        if (m_now.known && std::chrono::steady_clock::now() - m_at > 3h)
        {
            m_now = {}; // the PC slept, or there is no internet: that is not the weather of now
        }
        const auto degrees = [](double value) { return std::format("{}\u00B0", std::lround(value)); };
        std::vector<Value> hours;
        for (const WeatherHour& hour : m_now.hours)
        {
            hours.emplace_back(Struct{{"time", text(std::format("{}h", hour.hour))},
                                      {"icon", text(weatherIcon(hour.code, hour.day))},
                                      {"degrees", text(degrees(hour.degrees))}});
        }
        setStart(m_name.empty() ? (pt ? "Escolher a cidade" : "Choose the city")
                                : (pt ? "Trocar a cidade" : "Another city"),
                 pt ? "Cidade" : "City");
        const std::string city = m_name.substr(0, m_name.find(','));
        set("weather",
            Value(Struct{{"city", text(city)},
                         {"degrees", text(m_now.known ? degrees(m_now.degrees) : std::string())},
                         {"words", text(weatherWords(m_now.code, m_now.day, pt))},
                         {"icon", text(weatherIcon(m_now.code, m_now.day))},
                         {"range", text(m_now.known ? degrees(m_now.highest) + " / " + degrees(m_now.lowest)
                                                    : std::string())},
                         {"hours", modelOf(std::move(hours))},
                         {"empty", text(whileEmpty(pt))}}));
    }

    std::shared_ptr<int> m_alive;
    bool m_fahrenheit = false;
    std::string m_name;
    WeatherNow m_now;
    std::chrono::steady_clock::time_point m_at; // when that came
    std::size_t m_failed = 0;                   // answers that did not come, one after the other
    std::vector<WeatherPlace> m_found;
    std::size_t m_subscription = 0;
    slint::Timer m_retry;
    slint::Timer m_timer;
};

// ---- the person's own
// ----------------------------------------------------------------------------------------

// "3", of a row; none: farther than any.
std::size_t numberIn(std::string_view words) noexcept
{
    std::size_t number = 0;
    const auto read = std::from_chars(words.data(), words.data() + words.size(), number);
    return read.ec == std::errc{} ? number : static_cast<std::size_t>(-1);
}

// Rows that stay when what is in them changes: a list made anew would forget how far it is scrolled, and what
// the mouse is on.
template <class Row>
class SteadyRows
{
public:
    // `make`: a Row as the card has it. Says which row is new, when one came after the others.
    template <class Make>
    std::optional<std::size_t> follow(std::vector<Row> now, Make make)
    {
        const std::size_t before = m_rows.size();
        // One taken off: the ones after it move up, they do not become each other.
        if (now.size() < before)
        {
            std::size_t at = 0;
            while (at < now.size() && now[at] == m_rows[at])
            {
                ++at;
            }
            for (std::size_t gone = before - now.size(); gone > 0; --gone)
            {
                m_model->erase(static_cast<std::ptrdiff_t>(at));
                m_rows.erase(m_rows.begin() + static_cast<std::ptrdiff_t>(at));
            }
        }
        for (std::size_t i = 0; i < m_rows.size(); ++i)
        {
            if (!(now[i] == m_rows[i]))
            {
                m_model->set_row_data(i, make(now[i]));
            }
        }
        for (std::size_t i = m_rows.size(); i < now.size(); ++i)
        {
            m_model->push_back(make(now[i]));
        }
        const bool grew = m_known && now.size() > before;
        m_rows = std::move(now);
        m_known = true;
        return grew ? std::optional(m_rows.size() - 1) : std::nullopt;
    }
    [[nodiscard]] const std::shared_ptr<slint::VectorModel<Value>>& model() const noexcept { return m_model; }

private:
    std::vector<Row> m_rows;
    std::shared_ptr<slint::VectorModel<Value>> m_model = std::make_shared<slint::VectorModel<Value>>();
    bool m_known = false; // the first ones are not news
};

class HabitsFeed final : public DeskFeed
{
public:
    explicit HabitsFeed(Context context)
        : DeskFeed(std::move(context))
    {
        const bool pt = portuguese();
        setText("heading", pt ? "H\u00E1bitos" : "Habits");
        setText("empty", pt ? "O que voc\u00EA quer fazer todo dia?" : "What do you want to do every day?");
        setStart(pt ? "Criar um h\u00E1bito" : "Create a habit", pt ? "Criar" : "New");
        m_context.instance->set_rows("habits", m_rows.model());
        show();
        m_subscription = Personal::instance().subscribe([this] { show(); });
        m_timer.start(slint::TimerMode::Repeated, 30s, [this] {
            if (todayText() != m_today)
            {
                show();
            }
        });
    }
    ~HabitsFeed() override { Personal::instance().unsubscribe(m_subscription); }
    HabitsFeed(const HabitsFeed&) = delete;
    HabitsFeed& operator=(const HabitsFeed&) = delete;
    HabitsFeed(HabitsFeed&&) = delete;
    HabitsFeed& operator=(HabitsFeed&&) = delete;

    void act(std::string_view what) override { chosen(what); }
    void toggle(int index) override
    {
        Personal::instance().change([&](PersonalData& data) {
            // Ten times the habit, and the day of this week.
            const auto habit = static_cast<std::size_t>(std::max(index, 0) / 10);
            const int day = std::max(index, 0) % 10;
            if (habit < data.habits.size() && day <= m_now)
            {
                auto& days = data.habits[habit].days;
                const auto today = parseDay(m_today).value_or(localTime().day); // as the card has it
                const std::string which = dayText(std::chrono::year_month_day{
                    std::chrono::sys_days(today) - std::chrono::days(m_now - day)});
                if (std::erase(days, which) == 0)
                {
                    days.push_back(which);
                }
            }
        });
    }

    [[nodiscard]] std::vector<PopupRow> rows() const override
    {
        const bool pt = portuguese();
        std::vector<PopupRow> rows = {
            {.id = "add", .label = pt ? "Novo h\u00E1bito" : "New habit", .icon = "plus"}};
        const auto& habits = Personal::instance().data().habits;
        for (std::size_t i = 0; i < std::min<std::size_t>(habits.size(), 6); ++i)
        {
            rows.push_back({.id = std::format("drop:{}", i),
                            .label = (pt ? "Tirar " : "Remove ") + habits[i].name,
                            .icon = "trash"});
        }
        return rows;
    }
    void chosen(std::string_view id) override
    {
        if (id == "add")
        {
            m_context.ask(0);
        }
        else if (id.starts_with("drop:"))
        {
            const std::size_t which = numberIn(id.substr(5));
            Personal::instance().change([&](PersonalData& data) {
                if (which < data.habits.size())
                {
                    data.habits.erase(data.habits.begin() + static_cast<std::ptrdiff_t>(which));
                }
            });
        }
    }

    [[nodiscard]] DeskForm form(int /*what*/) override
    {
        const bool pt = portuguese();
        DeskForm form;
        form.heading = pt ? "Novo h\u00E1bito" : "New habit";
        form.icon = "heart";
        form.label1 = pt ? "Todo dia eu quero" : "Every day I want to";
        form.placeholder1 = pt ? "Ler 10 p\u00E1ginas" : "Read 10 pages";
        form.accept = [pt](const std::string& name, const std::string&) -> std::string {
            if (name.empty())
            {
                return pt ? "Escreva o h\u00E1bito." : "Write the habit.";
            }
            Personal::instance().change([&](PersonalData& data) { data.habits.push_back({name, {}}); });
            return {};
        };
        return form;
    }

private:
    void show()
    {
        m_today = todayText();
        const auto today = parseDay(m_today).value_or(localTime().day);
        const unsigned first = mondayFirst() ? 1 : 0;
        m_now = static_cast<int>((weekdayOf(today) + 7 - first) % 7);
        std::vector<Value> names;
        for (unsigned i = 0; i < 7; ++i)
        {
            names.push_back(text(weekdayLetter(first + i, portuguese())));
        }
        set("names", modelOf(std::move(names)));
        set("now", Value(static_cast<double>(m_now)));
        std::vector<Row> rows;
        for (const Habit& habit : Personal::instance().data().habits)
        {
            Row row{habit.name, std::ranges::find(habit.days, m_today) != habit.days.end(), {}};
            for (int at = 0; at < 7; ++at)
            {
                const std::chrono::year_month_day day{std::chrono::sys_days(today) +
                                                      std::chrono::days(at - m_now)};
                row.week[static_cast<std::size_t>(at)] =
                    std::ranges::find(habit.days, dayText(day)) != habit.days.end();
            }
            rows.push_back(std::move(row));
        }
        const auto fresh = m_rows.follow(std::move(rows), [](const Row& row) {
            std::vector<Value> week;
            for (const bool day : row.week)
            {
                week.emplace_back(day);
            }
            return Value(Struct{
                {"name", text(row.name)}, {"done", Value(row.done)}, {"week", modelOf(std::move(week))}});
        });
        if (fresh)
        {
            set("newest", Value(static_cast<double>(*fresh)));
            set("newest-turn", Value(static_cast<double>(++m_turn)));
        }
    }

    struct Row
    {
        std::string name;
        bool done = false;
        std::array<bool, 7> week{};

        friend bool operator==(const Row&, const Row&) = default;
    };
    SteadyRows<Row> m_rows;
    int m_turn = 0;
    std::string m_today;
    int m_now = 0; // which day of the week it is
    std::size_t m_subscription = 0;
    slint::Timer m_timer;
};

class TasksFeed final : public DeskFeed
{
public:
    explicit TasksFeed(Context context)
        : DeskFeed(std::move(context))
    {
        const bool pt = portuguese();
        setText("heading", pt ? "Tarefas" : "Tasks");
        setText("empty", pt ? "Nada por fazer." : "Nothing to do.");
        setStart(pt ? "Anotar uma tarefa" : "Write one down", pt ? "Anotar" : "Write");
        m_context.instance->set_rows("tasks", m_rows.model());
        show();
        m_subscription = Personal::instance().subscribe([this] { show(); });
    }
    ~TasksFeed() override { Personal::instance().unsubscribe(m_subscription); }
    TasksFeed(const TasksFeed&) = delete;
    TasksFeed& operator=(const TasksFeed&) = delete;
    TasksFeed(TasksFeed&&) = delete;
    TasksFeed& operator=(TasksFeed&&) = delete;

    void act(std::string_view what) override { chosen(what); }
    void toggle(int index) override
    {
        Personal::instance().change([&](PersonalData& data) {
            if (index >= 0 && static_cast<std::size_t>(index) < data.tasks.size())
            {
                auto& task = data.tasks[static_cast<std::size_t>(index)];
                task.done = !task.done;
            }
        });
    }
    [[nodiscard]] std::vector<PopupRow> rows() const override
    {
        const bool pt = portuguese();
        return {{.id = "add", .label = pt ? "Nova tarefa" : "New task", .icon = "plus"},
                {.id = "clear", .label = pt ? "Tirar as feitas" : "Remove the done ones", .icon = "check"}};
    }
    void chosen(std::string_view id) override
    {
        if (id == "add")
        {
            m_context.ask(0);
        }
        else if (id.starts_with("drop:"))
        {
            const std::size_t which = numberIn(id.substr(5));
            Personal::instance().change([&](PersonalData& data) {
                if (which < data.tasks.size())
                {
                    data.tasks.erase(data.tasks.begin() + static_cast<std::ptrdiff_t>(which));
                }
            });
        }
        else if (id == "clear")
        {
            Personal::instance().change([](PersonalData& data) {
                std::erase_if(data.tasks, [](const TaskItem& task) { return task.done; });
            });
        }
    }
    [[nodiscard]] DeskForm form(int /*what*/) override
    {
        const bool pt = portuguese();
        DeskForm form;
        form.heading = pt ? "Nova tarefa" : "New task";
        form.icon = "tasks";
        form.label1 = pt ? "O que falta fazer" : "What is left to do";
        form.placeholder1 = pt ? "Comprar caf\u00E9" : "Buy coffee";
        form.accept = [pt](const std::string& words, const std::string&) -> std::string {
            if (words.empty())
            {
                return pt ? "Escreva a tarefa." : "Write the task.";
            }
            Personal::instance().change([&](PersonalData& data) { data.tasks.push_back({words, false}); });
            return {};
        };
        return form;
    }

private:
    void show()
    {
        std::vector<Row> rows;
        std::size_t left = 0;
        for (const TaskItem& task : Personal::instance().data().tasks)
        {
            left += task.done ? 0 : 1;
            rows.push_back({task.text, task.done});
        }
        const auto fresh = m_rows.follow(std::move(rows), [](const Row& row) {
            return Value(Struct{{"text", text(row.text)}, {"done", Value(row.done)}});
        });
        setText("left", left > 0 ? std::to_string(left) : std::string());
        if (fresh)
        {
            set("newest", Value(static_cast<double>(*fresh)));
            set("newest-turn", Value(static_cast<double>(++m_turn)));
        }
    }

    struct Row
    {
        std::string text;
        bool done = false;

        friend bool operator==(const Row&, const Row&) = default;
    };
    SteadyRows<Row> m_rows;
    int m_turn = 0;
    std::size_t m_subscription = 0;
};

// The study timer on the desktop: what is left, of what, and how much was studied.
class StudyFeed final : public DeskFeed
{
public:
    explicit StudyFeed(Context context)
        : DeskFeed(std::move(context))
    {
        m_subscription = StudyLink::instance().subscribe([this] { show(); });
        show();
    }
    ~StudyFeed() override { StudyLink::instance().unsubscribe(m_subscription); }
    StudyFeed(const StudyFeed&) = delete;
    StudyFeed& operator=(const StudyFeed&) = delete;
    StudyFeed(StudyFeed&&) = delete;
    StudyFeed& operator=(StudyFeed&&) = delete;

    void act(std::string_view what) override { chosen(what); }
    [[nodiscard]] std::vector<PopupRow> rows() const override
    {
        const auto& study = StudyLink::instance();
        const bool pt = portuguese();
        std::vector<PopupRow> rows = study.rows();
        if (!study.idle())
        {
            rows.push_back({.id = "skip", .label = pt ? "Pular" : "Skip", .icon = "next"});
            rows.push_back({.id = "stop", .label = pt ? "Encerrar" : "End it", .icon = "close"});
        }
        return rows;
    }
    void chosen(std::string_view id) override
    {
        auto& study = StudyLink::instance();
        if (id == "toggle")
        {
            study.toggle();
        }
        else if (id == "skip")
        {
            study.skip();
        }
        else if (id == "stop")
        {
            study.stop();
        }
        else if (id == "subject")
        {
            // The next one, each click; with none yet, the first is written.
            const auto& subjects = study.now().subjects;
            if (subjects.empty())
            {
                m_context.ask(0);
                return;
            }
            const auto at = std::ranges::find(subjects, study.now().subject, &bar::StudySubject::id);
            const auto next = at == subjects.end() || std::next(at) == subjects.end() ? subjects.begin() : std::next(at);
            study.choose(next->id);
        }
        else
        {
            study.chosen(id, [this] { m_context.ask(0); });
        }
    }
    [[nodiscard]] DeskForm form(int /*what*/) override
    {
        const bool pt = portuguese();
        DeskForm form;
        form.heading = pt ? "Nova mat\u00E9ria" : "New subject";
        form.icon = "text";
        form.label1 = pt ? "O que voc\u00EA vai estudar" : "What you will study";
        form.placeholder1 = pt ? "Matem\u00E1tica" : "Mathematics";
        form.accept = [pt](const std::string& words, const std::string&) -> std::string {
            if (words.empty())
            {
                return pt ? "Escreva o nome da mat\u00E9ria." : "Write the subject's name.";
            }
            StudyLink::instance().add(words);
            return {};
        };
        return form;
    }

private:
    void show()
    {
        const auto& study = StudyLink::instance();
        // While it runs, each second; else nothing wakes up for it.
        if (study.runs() && !m_timer.running())
        {
            m_timer.start(slint::TimerMode::Repeated, 1s, [this] { show(); });
        }
        else if (!study.runs())
        {
            m_timer.stop();
        }
        const bool pt = portuguese();
        const std::int64_t left = study.left();
        const auto* const subject = study.subject();
        const domain::Color color = subject != nullptr ? subject->color : domain::Color{};
        std::vector<Value> week;
        const auto& days = study.now().week;
        constexpr std::int64_t kOneFocus = 25LL * 60; // a minute is not a full day's bar
        const std::int64_t most =
            std::max<std::int64_t>({*std::ranges::max_element(days), study.today(), study.now().goal, kOneFocus});
        SYSTEMTIME local{};
        GetLocalTime(&local);
        constexpr std::array<std::string_view, 7> kPt = {"D", "S", "T", "Q", "Q", "S", "S"};
        constexpr std::array<std::string_view, 7> kEn = {"S", "M", "T", "W", "T", "F", "S"};
        std::vector<Value> names;
        for (std::size_t i = 0; i < days.size(); ++i)
        {
            const std::int64_t day = i + 1 == days.size() ? study.today() : days[i];
            week.emplace_back(Value(static_cast<double>(day) / static_cast<double>(most)));
            names.emplace_back(text((pt ? kPt : kEn)[(local.wDayOfWeek + 1U + i) % 7U]));
        }
        set("study",
            Value(Struct{
                {"left", text(std::format("{}:{:02}", left / 60, left % 60))},
                {"part", Value(study.part())},
                {"phase", text(study.phaseText())},
                {"subject", text(subject == nullptr && study.now().subjects.empty()
                                     ? (pt ? "Escolher mat\u00E9ria" : "Choose a subject")
                                     : study.subjectText())},
                {"has-color", Value(subject != nullptr)},
                {"color", Value(slint::Brush(slint::Color::from_rgb_uint8(color.r, color.g, color.b)))},
                {"runs", Value(study.runs())},
                {"idle", Value(study.idle())},
                {"today", text((pt ? "Hoje " : "Today ") + study.todayText())},
                {"goal", Value(study.now().goal > 0 ? std::min(1.0, static_cast<double>(study.today()) /
                                                                        static_cast<double>(study.now().goal))
                                                    : 0.0)},
                {"week", modelOf(std::move(week))},
                {"days", modelOf(std::move(names))},
                {"rests", Value(study.rests())},
            }));
    }

    std::size_t m_subscription = 0;
    slint::Timer m_timer;
};

class WaterFeed final : public DeskFeed
{
public:
    explicit WaterFeed(Context context)
        : DeskFeed(std::move(context))
    {
        setText("heading", portuguese() ? "copos" : "glasses");
        vessel();
        show();
        m_subscription = Personal::instance().subscribe([this] { show(); });
        m_timer.start(slint::TimerMode::Repeated, 30s, [this] { show(); });
    }
    ~WaterFeed() override { Personal::instance().unsubscribe(m_subscription); }
    WaterFeed(const WaterFeed&) = delete;
    WaterFeed& operator=(const WaterFeed&) = delete;
    WaterFeed(WaterFeed&&) = delete;
    WaterFeed& operator=(WaterFeed&&) = delete;

    void act(std::string_view what) override { drink(what == "less" ? -1 : 1); }
    void dressed(const domain::Color& ink, const domain::Color& accent) override
    {
        m_ink = ink;
        m_water = accent;
        paint();
    }
    [[nodiscard]] std::vector<PopupRow> rows() const override
    {
        const bool pt = portuguese();
        const bool drop = setting("face", "heart") == "drop";
        return {{.id = "less", .label = pt ? "Tirar um copo" : "One glass less", .icon = "minus"},
                {.id = "goal+", .label = pt ? "Aumentar a meta" : "A higher goal", .icon = "up"},
                {.id = "goal-", .label = pt ? "Diminuir a meta" : "A lower goal", .icon = "down"},
                {.id = "face:heart",
                 .label = pt ? "Cora\u00E7\u00E3o" : "Heart",
                 .icon = "heart",
                 .checked = !drop},
                {.id = "face:drop", .label = pt ? "Gota" : "Drop", .icon = "drop", .checked = drop}};
    }
    void chosen(std::string_view id) override
    {
        if (id == "less")
        {
            drink(-1);
        }
        else if (id.starts_with("face:"))
        {
            changeSetting("face", domain::Value{std::string(id.substr(5))});
            vessel();
            paint();
        }
        else
        {
            Personal::instance().change([&](PersonalData& data) {
                data.waterGoal = std::clamp(data.waterGoal + (id == "goal+" ? 1 : -1), 1, 30);
            });
        }
    }

protected:
    void resized() override
    {
        vessel();
        paint();
    }

private:
    static void drink(int glasses)
    {
        Personal::instance().change([&](PersonalData& data) {
            const std::string today = todayText();
            data.water = std::clamp((data.waterDay == today ? data.water : 0) + glasses, 0, 99);
            data.waterDay = today;
        });
    }

    void vessel()
    {
        const double side = m_context.widget.size == domain::DeskSize::Small    ? 130.0
                            : m_context.widget.size == domain::DeskSize::Medium ? 156.0
                                                                                : 296.0;
        m_vessel = WaterVessel(setting("face", "heart") == "drop" ? WaterVessel::Kind::Drop
                                                                  : WaterVessel::Kind::Heart,
                               static_cast<int>(std::lround(side * m_context.scale)));
    }

    void show()
    {
        const PersonalData& data = Personal::instance().data();
        const int glasses = data.waterDay == todayText() ? data.water : 0;
        const double part = std::clamp(static_cast<double>(glasses) / std::max(1, data.waterGoal), 0.0, 1.0);
        if (glasses != m_glasses || data.waterGoal != m_goal)
        {
            setText("words", std::format("{} {} {}", glasses, portuguese() ? "de" : "of", data.waterGoal));
        }
        m_goal = data.waterGoal;
        const bool first = m_glasses < 0;
        if (glasses == m_glasses && part == m_part)
        {
            return;
        }
        m_glasses = glasses;
        m_part = part;
        if (first)
        {
            m_level = part;
            paint();
            return;
        }
        // It is poured: the water rises, swings and comes to rest.
        m_from = m_level;
        m_poured = std::chrono::steady_clock::now();
        m_pour.start(slint::TimerMode::Repeated, 33ms, [this] { pour(); });
    }

    void pour()
    {
        constexpr double kRise = 0.75; // seconds
        constexpr double kRest = 2.4;
        const double at = std::chrono::duration<double>(std::chrono::steady_clock::now() - m_poured).count();
        const double rise = std::clamp(at / kRise, 0.0, 1.0);
        m_level = m_from + ((m_part - m_from) * (1.0 - std::pow(1.0 - rise, 3.0)));
        const double calm = std::clamp(1.0 - (at / kRest), 0.0, 1.0);
        m_swing = kStill + (1.1 * calm * calm);
        m_phase = kPhase + (at * 6.5 * calm);
        if (at >= kRest)
        {
            m_level = m_part;
            m_swing = kStill;
            m_pour.stop();
        }
        paint();
    }

    void paint()
    {
        set("water", Value(imageFromPixels(m_vessel.with(m_level, m_phase, m_swing, m_water, m_ink))));
    }

    static constexpr double kStill = 0.7; // how much of a swell there is at rest
    static constexpr double kPhase = 0.6;

    WaterVessel m_vessel;
    domain::Color m_ink{255, 255, 255, 255};
    domain::Color m_water{0x60, 0xCD, 0xFF, 255};
    int m_glasses = -1;
    int m_goal = 0;
    double m_part = 0.0;
    double m_level = 0.0;
    double m_from = 0.0;
    double m_phase = kPhase;
    double m_swing = kStill;
    std::chrono::steady_clock::time_point m_poured;
    std::size_t m_subscription = 0;
    slint::Timer m_timer;
    slint::Timer m_pour;
};

class NoteFeed final : public DeskFeed
{
public:
    explicit NoteFeed(Context context)
        : DeskFeed(std::move(context))
    {
        setStart(portuguese() ? "Escrever um recado" : "Write a note", portuguese() ? "Escrever" : "Write");
        show();
        m_subscription = Personal::instance().subscribe([this] { show(); });
    }
    ~NoteFeed() override { Personal::instance().unsubscribe(m_subscription); }
    NoteFeed(const NoteFeed&) = delete;
    NoteFeed& operator=(const NoteFeed&) = delete;
    NoteFeed(NoteFeed&&) = delete;
    NoteFeed& operator=(NoteFeed&&) = delete;

    void act(std::string_view /*what*/) override { m_context.ask(0); }
    [[nodiscard]] std::vector<PopupRow> rows() const override
    {
        return {{.id = "write", .label = portuguese() ? "Escrever" : "Write", .icon = "edit"}};
    }
    void chosen(std::string_view /*id*/) override { m_context.ask(0); }
    [[nodiscard]] DeskForm form(int /*what*/) override
    {
        const bool pt = portuguese();
        DeskForm form;
        form.heading = pt ? "Recado" : "Note";
        form.icon = "note";
        form.label1 = pt ? "O que escrever" : "What to write";
        form.value1 = current();
        form.accept = [number = m_context.number](const std::string& words,
                                                  const std::string&) -> std::string {
            Personal::instance().change([&](PersonalData& data) { data.notes[number] = words; });
            return {};
        };
        return form;
    }

private:
    [[nodiscard]] std::string current() const
    {
        const auto& notes = Personal::instance().data().notes;
        const auto known = notes.find(m_context.number);
        return known != notes.end() ? known->second : setting("text", "");
    }
    void show() { setText("text", current()); }

    std::size_t m_subscription = 0;
};

// ---- the PC, and our face
// ---------------------------------------------------------------------------------------

class SystemFeed final : public DeskFeed
{
public:
    explicit SystemFeed(Context context)
        : DeskFeed(std::move(context))
    {
        show();
        m_timer.start(slint::TimerMode::Repeated, 2s, [this] { show(); });
    }

private:
    void show()
    {
        const bool pt = portuguese();
        std::vector<Value> rows;
        const auto meter = [&](std::string_view icon, std::string_view name, double percent) {
            rows.emplace_back(Struct{{"icon", text(icon)},
                                     {"name", text(name)},
                                     {"value", text(std::format("{:.0f}%", percent))},
                                     {"part", Value(std::clamp(percent / 100.0, 0.0, 1.0))}});
        };
        if (const auto load = m_cpu.sample())
        {
            m_load = *load;
        }
        meter("cpu", pt ? "Processador" : "Processor", m_load);
        if (const auto memory = providers::sampleMemory())
        {
            meter("memory", pt ? "Mem\u00F3ria" : "Memory", memory->load);
        }
        ULARGE_INTEGER whole{};
        ULARGE_INTEGER free{};
        std::array<wchar_t, MAX_PATH> windows{};
        GetWindowsDirectoryW(windows.data(), static_cast<UINT>(windows.size()));
        windows[3] = L'\0'; // "C:\"
        if (GetDiskFreeSpaceExW(windows.data(), nullptr, &whole, &free) != FALSE && whole.QuadPart > 0)
        {
            meter("shelf", pt ? "Disco" : "Disk",
                  100.0 * (1.0 - (static_cast<double>(free.QuadPart) / static_cast<double>(whole.QuadPart))));
        }
        if (const auto battery = providers::sampleBattery(); battery.present)
        {
            meter("battery", pt ? "Bateria" : "Battery", battery.percent);
        }
        if (rows.size() == m_model->row_count())
        {
            for (std::size_t i = 0; i < rows.size(); ++i)
            {
                m_model->set_row_data(i, rows[i]); // in place: the rings turn, they do not start again
            }
            return;
        }
        m_model = std::make_shared<slint::VectorModel<Value>>(std::move(rows));
        m_context.instance->set_rows("meters", m_model);
    }

    providers::CpuSampler m_cpu;
    double m_load = 0.0;
    std::shared_ptr<slint::VectorModel<Value>> m_model = std::make_shared<slint::VectorModel<Value>>();
    slint::Timer m_timer;
};

class EyesFeed final : public DeskFeed
{
public:
    explicit EyesFeed(Context context)
        : DeskFeed(std::move(context))
        , m_random(std::random_device{}())
    {
        m_timer.start(slint::TimerMode::Repeated, 90ms, [this] { look(); });
    }

private:
    void look()
    {
        POINT cursor{};
        GetCursorPos(&cursor);
        if (cursor.x != m_x || cursor.y != m_y)
        {
            m_x = cursor.x;
            m_y = cursor.y;
            const auto left = m_context.instance->get_property("card-x");
            const auto top = m_context.instance->get_property("card-y");
            const double dx = cursor.x - (left ? left->to_number().value_or(0.0) : 0.0);
            const double dy = cursor.y - (top ? top->to_number().value_or(0.0) : 0.0);
            const double away = std::hypot(dx, dy);
            const double reach = away > 0.0 ? std::min(1.0, away / 260.0) / away : 0.0;
            set("look-x", Value(dx * reach));
            set("look-y", Value(dy * reach));
        }
        // It blinks now and then, for a moment.
        if (--m_wait <= 0)
        {
            const bool shut = m_wait == 0;
            set("blink", Value(shut));
            m_wait = shut ? 0 : std::uniform_int_distribution<int>(28, 80)(m_random);
        }
    }

    std::mt19937 m_random;
    long m_x = -1;
    long m_y = -1;
    int m_wait = 30;
    slint::Timer m_timer;
};

} // namespace

void DeskFeed::resize(const bar::DeskExtent& extent, domain::DeskSize layout, double scale, bool rests)
{
    m_waits = m_waits || extent != m_context.extent || scale != m_context.scale;
    m_context.extent = extent;
    m_context.scale = scale;
    if (std::exchange(m_context.widget.size, layout) != layout && !m_start.first.empty())
    {
        setStart(std::string(m_start.first), std::string(m_start.second));
    }
    if (rests && std::exchange(m_waits, false))
    {
        resized();
    }
}

DeskForm DeskFeed::form(int /*what*/)
{
    return {};
}

std::string DeskFeed::setting(std::string_view key, std::string_view otherwise) const
{
    const domain::Value* value = m_context.widget.settings.find(key);
    const auto* words = value != nullptr ? std::get_if<std::string>(&value->data) : nullptr;
    return words != nullptr ? *words : std::string(otherwise);
}

void DeskFeed::changeSetting(std::string_view key, domain::Value value)
{
    const auto how = [&](domain::DeskWidget& widget) {
        domain::BarItem item{widget.kind, widget.settings};
        setSetting(item, key, value);
        widget.settings = std::move(item.config);
    };
    how(m_context.widget);
    m_context.edit([key = std::string(key), value](domain::DeskWidget& widget) {
        domain::BarItem item{widget.kind, widget.settings};
        setSetting(item, key, value);
        widget.settings = std::move(item.config);
    });
}

std::unique_ptr<DeskFeed> makeDeskFeed(DeskFeed::Context context)
{
    const std::string kind = context.widget.kind;
    if (kind == "clock")
    {
        return std::make_unique<ClockFeed>(std::move(context));
    }
    if (kind == "calendar")
    {
        return std::make_unique<CalendarFeed>(std::move(context));
    }
    if (kind == "music")
    {
        return std::make_unique<MusicFeed>(std::move(context));
    }
    if (kind == "photos")
    {
        return std::make_unique<PhotosFeed>(std::move(context));
    }
    if (kind == "weather")
    {
        return std::make_unique<WeatherFeed>(std::move(context));
    }
    if (kind == "countdown")
    {
        return std::make_unique<CountdownFeed>(std::move(context));
    }
    if (kind == "habits")
    {
        return std::make_unique<HabitsFeed>(std::move(context));
    }
    if (kind == "tasks")
    {
        return std::make_unique<TasksFeed>(std::move(context));
    }
    if (kind == "water")
    {
        return std::make_unique<WaterFeed>(std::move(context));
    }
    if (kind == "moon")
    {
        return std::make_unique<MoonFeed>(std::move(context));
    }
    if (kind == "system")
    {
        return std::make_unique<SystemFeed>(std::move(context));
    }
    if (kind == "note")
    {
        return std::make_unique<NoteFeed>(std::move(context));
    }
    if (kind == "eyes")
    {
        return std::make_unique<EyesFeed>(std::move(context));
    }
    if (kind == "study")
    {
        return std::make_unique<StudyFeed>(std::move(context));
    }
    return nullptr;
}

std::string_view deskName(std::string_view kind, bool pt) noexcept
{
    struct Name
    {
        std::string_view kind, pt, en;
    };
    constexpr std::array<Name, 14> kNames = {{{"clock", "Rel\u00F3gio", "Clock"},
                                              {"calendar", "Calend\u00E1rio", "Calendar"},
                                              {"music", "M\u00FAsica", "Music"},
                                              {"photos", "Fotos", "Photos"},
                                              {"weather", "Clima", "Weather"},
                                              {"countdown", "Contagem", "Countdown"},
                                              {"habits", "H\u00E1bitos", "Habits"},
                                              {"tasks", "Tarefas", "Tasks"},
                                              {"water", "\u00C1gua", "Water"},
                                              {"moon", "Lua", "Moon"},
                                              {"system", "Computador", "Computer"},
                                              {"note", "Recado", "Note"},
                                              {"eyes", "Olhinhos", "Eyes"},
                                              {"study", "Estudo", "Study"}}};
    const auto known = std::ranges::find(kNames, kind, &Name::kind);
    return known == kNames.end() ? kind : pt ? known->pt : known->en;
}

std::string_view deskIcon(std::string_view kind) noexcept
{
    constexpr auto kIcons =
        std::to_array<std::pair<std::string_view, std::string_view>>({{"clock", "clock"},
                                                                      {"calendar", "calendar"},
                                                                      {"music", "music"},
                                                                      {"photos", "photo"},
                                                                      {"weather", "partly"},
                                                                      {"countdown", "countdown"},
                                                                      {"habits", "heart"},
                                                                      {"tasks", "tasks"},
                                                                      {"water", "drop"},
                                                                      {"moon", "moon"},
                                                                      {"system", "cpu"},
                                                                      {"note", "note"},
                                                                      {"eyes", "eye"},
                                                                      {"study", "timer"}});
    const auto known = std::ranges::find(kIcons, kind, &std::pair<std::string_view, std::string_view>::first);
    return known == kIcons.end() ? std::string_view("window") : known->second;
}

std::string todayText()
{
    return dayText(localTime().day);
}

} // namespace rmw::barapp

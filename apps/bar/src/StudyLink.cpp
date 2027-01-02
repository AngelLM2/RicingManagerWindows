#include "StudyLink.hpp"

#include "AskCore.hpp"
#include "Widgets.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/platform/Process.hpp"

#include <algorithm>
#include <chrono>
#include <format>
#include <utility>

namespace rmw::barapp
{
namespace
{

constexpr std::int64_t kUsual = 25 * 60;

std::int64_t clockNow() noexcept
{
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
}

} // namespace

StudyLink& StudyLink::instance()
{
    static StudyLink one;
    return one;
}

void StudyLink::open(std::filesystem::path dataDirectory)
{
    m_data = std::move(dataDirectory);
}

void StudyLink::tell(const std::optional<bar::StudyNow>& now)
{
    bar::StudyNow next = now.value_or(bar::StudyNow{});
    if (next.whole <= 0)
    {
        next.whole = next.left = kUsual;
    }
    if (next != m_now)
    {
        m_now = std::move(next);
        changed();
    }
}

std::size_t StudyLink::subscribe(std::function<void()> changed)
{
    m_subscribers.emplace(m_next, std::move(changed));
    return m_next++;
}

void StudyLink::unsubscribe(std::size_t id)
{
    m_subscribers.erase(id);
}

void StudyLink::changed()
{
    const auto all = m_subscribers; // one of them may go as it is told
    for (const auto& [id, tell] : all)
    {
        if (m_subscribers.contains(id))
        {
            tell();
        }
    }
}

std::int64_t StudyLink::left() const noexcept
{
    return runs() ? std::clamp<std::int64_t>(m_now.ends - clockNow(), 0, std::max<std::int64_t>(m_now.whole, 0))
                  : m_now.left;
}

std::int64_t StudyLink::all() const noexcept
{
    return m_now.all + (today() - m_now.today);
}

std::int64_t StudyLink::today() const noexcept
{
    const std::int64_t more =
        m_now.since > 0 ? std::clamp<std::int64_t>(clockNow() - m_now.since, 0, std::max<std::int64_t>(m_now.whole, 0)) : 0;
    return m_now.today + more;
}

double StudyLink::part() const noexcept
{
    return idle() || m_now.whole <= 0 ? 1.0 : static_cast<double>(left()) / static_cast<double>(m_now.whole);
}

const bar::StudySubject* StudyLink::subject() const noexcept
{
    const auto found = std::ranges::find(m_now.subjects, m_now.subject, &bar::StudySubject::id);
    return found == m_now.subjects.end() ? nullptr : &*found;
}

std::string StudyLink::phaseText() const
{
    const bool pt = portuguese();
    if (rests())
    {
        return m_now.waits ? (pt ? "Hora da pausa" : "Time for a break") : (pt ? "Pausa" : "Break");
    }
    if (idle() || m_now.waits)
    {
        return pt ? "Vamos estudar?" : "Shall we study?";
    }
    return m_now.held ? (pt ? "Parado" : "On hold") : (pt ? "Foco" : "Focus");
}

std::string StudyLink::subjectText() const
{
    const auto* const now = subject();
    return now != nullptr ? now->name : portuguese() ? "Sem mat\u00E9ria" : "No subject";
}

std::string StudyLink::todayText() const
{
    const std::int64_t minutes = today() / 60;
    return minutes >= 60 ? std::format("{}h{:02}", minutes / 60, minutes % 60) : std::format("{} min", minutes);
}

void StudyLink::ask(std::wstring_view words) const
{
    if (m_data.empty() || !askCore(m_data, L"study " + std::wstring(words)))
    {
        log::warn("bar: the study timer cannot be asked");
    }
}

void StudyLink::toggle()
{
    // (Shown at once: the core says it again in a moment, with its own clock.)
    const std::int64_t now = clockNow();
    if (runs())
    {
        m_now.today = today();
        m_now.left = left();
        m_now.ends = m_now.since = 0;
        m_now.held = true;
    }
    else
    {
        m_now.left = idle() ? m_now.whole : m_now.left;
        m_now.phase = idle() ? "focus" : m_now.phase;
        m_now.held = m_now.waits = false;
        m_now.ends = now + m_now.left;
        m_now.since = rests() ? 0 : now;
    }
    changed();
    ask(L"toggle");
}

void StudyLink::skip()
{
    ask(L"skip");
}

void StudyLink::stop()
{
    m_now.today = today();
    m_now.phase = "idle";
    m_now.held = m_now.waits = false;
    m_now.ends = m_now.since = 0;
    m_now.round = 0;
    changed();
    ask(L"stop");
}

void StudyLink::choose(const std::string& subject)
{
    m_now.subject = subject;
    changed();
    ask(subject.empty() ? std::wstring(L"choose") : L"choose " + utf8To16Lossy(subject));
}

void StudyLink::add(const std::string& name)
{
    ask(L"add " + platform::quoteArgument(utf8To16Lossy(name)));
}

void StudyLink::minutes(int focus)
{
    if (idle())
    {
        m_now.whole = m_now.left = std::int64_t{focus} * 60;
        changed();
    }
    ask(std::format(L"minutes {}", focus));
}

std::vector<PopupRow> StudyLink::rows() const
{
    const bool pt = portuguese();
    std::vector<PopupRow> rows;
    for (const bar::StudySubject& one : m_now.subjects)
    {
        rows.push_back({.id = "subject:" + one.id, .label = one.name, .icon = "text", .checked = one.id == m_now.subject});
    }
    if (!m_now.subjects.empty())
    {
        rows.push_back({.id = "subject:",
                        .label = pt ? "Sem mat\u00E9ria" : "No subject",
                        .icon = "minus",
                        .checked = subject() == nullptr});
    }
    rows.push_back({.id = "subject-new", .label = pt ? "Nova mat\u00E9ria" : "New subject", .icon = "plus"});
    return rows;
}

bool StudyLink::chosen(std::string_view id, const std::function<void()>& fresh)
{
    constexpr std::string_view kSubject = "subject:";
    if (id == "subject-new")
    {
        fresh();
        return true;
    }
    if (!id.starts_with(kSubject))
    {
        return false;
    }
    choose(std::string(id.substr(kSubject.size())));
    return true;
}

} // namespace rmw::barapp

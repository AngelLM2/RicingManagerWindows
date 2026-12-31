#include "rmw/bar/Echo.hpp"

#include <algorithm>
#include <cstdint>
#include <format>

namespace rmw::bar
{

std::string stampOf(std::string_view riceText)
{
    // FNV-1a, 64 bits: tells one text from the next, and guards nothing.
    std::uint64_t hash = 0xcbf29ce484222325ULL;
    for (const char c : riceText)
    {
        hash ^= static_cast<std::uint8_t>(c);
        hash *= 0x100000001b3ULL;
    }
    return std::format("{:016x}-{}", hash, riceText.size());
}

void Echoes::asked(TimePoint now)
{
    ++m_onTheWay;
    m_when = now;
}

void Echoes::written(const std::string& before, const std::string& with, TimePoint now)
{
    m_onTheWay = std::max(m_onTheWay - 1, 0);
    m_when = now;
    if (with.empty() || with == before)
    {
        return;
    }
    if (!m_last.empty())
    {
        m_before.insert(m_last);
    }
    if (!before.empty())
    {
        m_before.insert(before);
    }
    m_before.erase(with); // back to what it was: a plan of then says the same
    m_last = with;
}

bool Echoes::isOld(std::string_view stamp, TimePoint now)
{
    if (stamp.empty() || !until())
    {
        return false;
    }
    if (now - m_when <= kPatience && (m_onTheWay > 0 || m_before.contains(stamp)))
    {
        return true;
    }
    forget();
    return false;
}

std::optional<Echoes::TimePoint> Echoes::until() const
{
    return m_onTheWay > 0 || !m_last.empty() ? std::optional(m_when + kPatience) : std::nullopt;
}

void Echoes::forget()
{
    m_before.clear();
    m_last.clear();
    m_onTheWay = 0;
}

} // namespace rmw::bar

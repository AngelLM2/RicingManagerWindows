#include "rmw/bar/Shelf.hpp"

#include <algorithm>
#include <iterator>
#include <utility>

namespace rmw::bar
{
namespace
{

using Key = Shelf::Key;

bool has(const std::vector<Key>& keys, const Key& key)
{
    return std::ranges::find(keys, key) != keys.end();
}

std::ptrdiff_t steps(std::size_t count)
{
    return static_cast<std::ptrdiff_t>(count);
}

} // namespace

bool Shelf::isPin(const Key& key) const
{
    return has(m_pins, key);
}

void Shelf::setPins(std::vector<Key> pins, std::size_t before)
{
    before = std::min(before, pins.size());
    if (pins == m_pins && before == m_before)
    {
        return;
    }
    std::vector<Key> open;
    std::ranges::copy_if(m_seen, std::back_inserter(open),
                         [&](const Key& key) { return !has(pins, key) && !isPin(key); });
    m_pins = std::move(pins);
    m_before = before;
    m_seen = m_pins;
    m_seen.insert(m_seen.begin() + steps(m_before), open.begin(), open.end());
}

std::vector<Key> Shelf::arrange(const std::vector<Key>& open)
{
    std::vector<Key> out = m_pins;
    // Each one that was there, after the one it stood after.
    const Key* last = nullptr;
    for (const Key& key : m_seen)
    {
        if (isPin(key))
        {
            last = &key;
            continue;
        }
        if (!has(open, key) || has(out, key))
        {
            continue;
        }
        const auto after = last != nullptr ? std::ranges::find(out, *last) : out.end();
        out.insert(last != nullptr && after != out.end() ? after + 1 : out.begin(), key);
        last = &key;
    }
    for (const Key& key : open)
    {
        if (!has(out, key))
        {
            out.insert(m_before < m_pins.size() ? std::ranges::find(out, m_pins[m_before]) : out.end(), key);
        }
    }
    m_seen = out;
    return out;
}

std::vector<Key> Shelf::together(const std::vector<Key>& open) const
{
    std::vector<Key> ordered;
    std::ranges::copy_if(m_seen, std::back_inserter(ordered),
                         [&](const Key& key) { return !isPin(key) && has(open, key); });
    std::ranges::copy_if(open, std::back_inserter(ordered),
                         [&](const Key& key) { return !isPin(key) && !has(ordered, key); });
    std::vector<Key> out = m_pins;
    out.insert(out.begin() + steps(m_before), ordered.begin(), ordered.end());
    return out;
}

void Shelf::follow()
{
    std::ranges::stable_sort(m_pins, {}, [this](const Key& key) {
        return std::ranges::distance(m_seen.begin(), std::ranges::find(m_seen, key));
    });
}

std::size_t Shelf::beforeTheLast(std::size_t otherwise) const
{
    std::size_t pins = 0;
    std::size_t found = otherwise;
    for (const Key& key : m_seen)
    {
        if (isPin(key))
        {
            ++pins;
        }
        else
        {
            found = pins;
        }
    }
    return std::min(found, m_pins.size());
}

bool Shelf::carry(const Key& key, const Key& onto)
{
    const auto from = std::ranges::find(m_seen, key);
    const auto to = std::ranges::find(m_seen, onto);
    if (from == m_seen.end() || to == m_seen.end() || from == to)
    {
        return false;
    }
    if (from < to)
    {
        std::rotate(from, from + 1, to + 1);
    }
    else
    {
        std::rotate(to, from, from + 1);
    }
    const std::vector<Key> pins = m_pins;
    const std::size_t before = m_before;
    follow();
    // A pinned one says between which of them the open ones stand. An open one that goes among the pinned
    // ones goes alone: the next app still opens after the others.
    m_before = isPin(key) ? beforeTheLast(m_before) : std::max(m_before, beforeTheLast(m_before));
    return m_pins != pins || m_before != before;
}

void Shelf::pin(const Key& key)
{
    if (isPin(key))
    {
        return;
    }
    if (!has(m_seen, key))
    {
        m_seen.push_back(key);
    }
    const bool all = m_before == m_pins.size();
    m_pins.push_back(key);
    follow();
    const auto place = static_cast<std::size_t>(std::ranges::find(m_pins, key) - m_pins.begin());
    m_before = all ? m_pins.size() : beforeTheLast(place < m_before ? m_before + 1 : m_before);
}

void Shelf::unpin(const Key& key)
{
    const auto at = std::ranges::find(m_pins, key);
    if (at == m_pins.end())
    {
        return;
    }
    if (static_cast<std::size_t>(at - m_pins.begin()) < m_before)
    {
        --m_before;
    }
    m_pins.erase(at);
}

} // namespace rmw::bar

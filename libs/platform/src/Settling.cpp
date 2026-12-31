#include "rmw/platform/Settling.hpp"

#include "rmw/base/Log.hpp"

#include <algorithm>
#include <exception>
#include <thread>
#include <utility>

namespace rmw::platform
{

Settling& Settling::instance()
{
    static Settling settling;
    return settling;
}

Settling::Settling(std::array<std::chrono::milliseconds, 2> looks)
    : m_looks(looks)
{
}

void Settling::add(Care care)
{
    std::erase_if(m_cares, [&](const Care& other) { return other.name == care.name; });
    m_cares.push_back(std::move(care));
    m_since = std::chrono::steady_clock::now();
    if (!m_deferred)
    {
        finish();
    }
}

void Settling::before()
{
    look();
}

void Settling::changed(std::string_view module, Fields fields)
{
    for (const Care& care : m_cares)
    {
        if (care.changed)
        {
            care.changed(module, fields);
        }
    }
}

void Settling::look() const
{
    for (const Care& care : m_cares)
    {
        try
        {
            care.look();
        }
        catch (const std::exception& e)
        {
            log::warn("settling: {}: {}", care.name, e.what());
        }
    }
}

void Settling::finish()
{
    m_deferred = false;
    if (m_cares.empty())
    {
        return;
    }
    for (const auto after : m_looks)
    {
        std::this_thread::sleep_until(m_since + after);
        look();
    }
    for (const Care& care : std::exchange(m_cares, {}))
    {
        if (care.done)
        {
            care.done();
        }
    }
}

} // namespace rmw::platform

#include "rmw/providers/Brightness.hpp"

#include <algorithm>
#include <utility>

namespace rmw::providers
{

using namespace std::chrono_literals;

BrightnessBrain::BrightnessBrain(std::unique_ptr<BrightnessPort> port,
                                 std::function<void(std::optional<int>)> tell)
    : m_port(std::move(port))
    , m_tell(std::move(tell))
{
}

std::chrono::milliseconds BrightnessBrain::turn()
{
    if (std::exchange(m_justSet, false))
    {
        return 1500ms;
    }
    const std::optional<int> now = m_port ? m_port->read() : std::nullopt;
    if (!m_told || *m_told != now)
    {
        m_told = now;
        m_tell(now);
    }
    // A PC without one gets none while the panel is open.
    return now ? 2500ms : 60000ms;
}

void BrightnessBrain::set(int percent)
{
    const int wanted = std::clamp(percent, 0, 100);
    if (m_port && m_port->set(wanted))
    {
        m_told = wanted;
        m_justSet = true;
    }
}

} // namespace rmw::providers

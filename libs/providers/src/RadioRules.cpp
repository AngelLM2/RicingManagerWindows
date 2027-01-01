#include "rmw/providers/Radios.hpp"

#include <algorithm>
#include <utility>

namespace rmw::providers
{

using namespace std::chrono_literals;

namespace
{

// The kinds that were on when airplane mode came, for the whole life of the process: the panel that turned
// them off is closed long before they are wanted again.
std::vector<RadioKind>& beforeTheFlight()
{
    static std::vector<RadioKind> kinds; // the radios' thread alone; one panel at a time has one
    return kinds;
}

} // namespace

RadioBrain::RadioBrain(std::unique_ptr<RadioPort> port, std::function<void(const RadioState&)> tell)
    : m_port(std::move(port))
    , m_tell(std::move(tell))
{
}

std::chrono::milliseconds RadioBrain::turn()
{
    if (m_port)
    {
        if (auto now = m_port->read())
        {
            m_radios = std::move(*now);
        }
    }
    RadioState state;
    state.refused = m_refused;
    for (const Radio& radio : m_radios)
    {
        if (radio.kind == RadioKind::Bluetooth)
        {
            state.bluetooth = true;
            state.bluetoothOn = state.bluetoothOn || radio.on;
        }
    }
    state.airplane = m_radios.size() > 1;
    state.airplaneOn = state.airplane && std::ranges::none_of(m_radios, &Radio::on);
    if (!m_told || *m_told != state)
    {
        m_told = state;
        m_tell(state);
    }
    return 3000ms;
}

void RadioBrain::bluetooth(bool on)
{
    m_refused = m_port && !m_port->turn(RadioKind::Bluetooth, on);
}

void RadioBrain::airplane(bool on)
{
    if (!m_port)
    {
        return;
    }
    auto& before = beforeTheFlight();
    std::vector<RadioKind> kinds;
    for (const Radio& radio : m_radios)
    {
        if (radio.on == on && std::ranges::find(kinds, radio.kind) == kinds.end())
        {
            kinds.push_back(radio.kind);
        }
    }
    if (on)
    {
        before = kinds;
    }
    else if (!before.empty())
    {
        // Back as it was: a Bluetooth that was off before the flight stays off.
        std::erase_if(kinds, [&](RadioKind kind) { return std::ranges::find(before, kind) == before.end(); });
        before.clear();
    }
    m_refused = false;
    for (const RadioKind kind : kinds)
    {
        m_refused = !m_port->turn(kind, !on) || m_refused;
    }
}

} // namespace rmw::providers

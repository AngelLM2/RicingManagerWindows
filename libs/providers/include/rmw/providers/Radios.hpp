#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace rmw::providers
{

enum class RadioKind : std::uint8_t
{
    Wifi,
    Mobile,
    Bluetooth,
    Other,
};

struct Radio
{
    RadioKind kind = RadioKind::Other;
    bool on = false;

    friend bool operator==(const Radio&, const Radio&) = default;
};

class RadioPort
{
public:
    virtual ~RadioPort() = default;
    RadioPort() = default;
    RadioPort(const RadioPort&) = delete;
    RadioPort& operator=(const RadioPort&) = delete;
    RadioPort(RadioPort&&) = delete;
    RadioPort& operator=(RadioPort&&) = delete;

    // Nothing when Windows did not answer in time; none when the PC has none.
    [[nodiscard]] virtual std::optional<std::vector<Radio>> read() = 0;
    // Every radio of that kind. False: Windows did not do it.
    virtual bool turn(RadioKind kind, bool on) = 0;
};
// Windows.Devices.Radios. For a thread in the multithreaded apartment: every call waits, a few seconds at
// most.
[[nodiscard]] std::unique_ptr<RadioPort> makeRadioPort();

struct RadioState
{
    bool bluetooth = false; // there is one
    bool bluetoothOn = false;
    // Airplane mode: every radio off. Windows' own has no API; this one does what it does, and is "on"
    // whenever nothing of the PC is on the air.
    bool airplane = false; // there is something to turn off: two radios or more
    bool airplaneOn = false;
    bool refused = false; // the last thing asked was not done

    friend bool operator==(const RadioState&, const RadioState&) = default;
};

// For a Workbench.
class RadioBrain
{
public:
    RadioBrain(std::unique_ptr<RadioPort> port, std::function<void(const RadioState&)> tell);

    [[nodiscard]] std::chrono::milliseconds turn();
    [[nodiscard]] bool busy() const noexcept { return false; }
    void bluetooth(bool on);
    void airplane(bool on);

private:
    std::unique_ptr<RadioPort> m_port;
    std::function<void(const RadioState&)> m_tell;
    std::vector<Radio> m_radios;
    bool m_refused = false;
    std::optional<RadioState> m_told;
};

} // namespace rmw::providers

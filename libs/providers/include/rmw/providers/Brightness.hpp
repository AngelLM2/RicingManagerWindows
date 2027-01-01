#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <optional>

namespace rmw::providers
{

// How bright the PC's own screen is. A monitor on a cable has none to tell.
class BrightnessPort
{
public:
    virtual ~BrightnessPort() = default;
    BrightnessPort() = default;
    BrightnessPort(const BrightnessPort&) = delete;
    BrightnessPort& operator=(const BrightnessPort&) = delete;
    BrightnessPort(BrightnessPort&&) = delete;
    BrightnessPort& operator=(BrightnessPort&&) = delete;

    [[nodiscard]] virtual std::optional<int> read() = 0; // 0..100
    virtual bool set(int percent) = 0;
};
// WMI's WmiMonitorBrightness and its methods. For a thread in the multithreaded apartment.
[[nodiscard]] std::unique_ptr<BrightnessPort> makeBrightnessPort();

// For a Workbench.
class BrightnessBrain
{
public:
    BrightnessBrain(std::unique_ptr<BrightnessPort> port, std::function<void(std::optional<int>)> tell);

    [[nodiscard]] std::chrono::milliseconds turn();
    [[nodiscard]] bool busy() const noexcept { return false; }
    void set(int percent);

private:
    std::unique_ptr<BrightnessPort> m_port;
    std::function<void(std::optional<int>)> m_tell;
    std::optional<std::optional<int>> m_told;
    bool m_justSet = false; // the screen gets there in steps: what it says now is on the way
};

// How the PC is powered.
struct PowerLook
{
    bool battery = false; // a desktop has none
    int percent = 0;
    bool pluggedIn = false;
    bool charging = false;
    bool saver = false; // Windows saves energy
    std::optional<std::chrono::minutes> left;

    friend bool operator==(const PowerLook&, const PowerLook&) = default;
};
[[nodiscard]] PowerLook samplePower(); // cheap, any thread

} // namespace rmw::providers

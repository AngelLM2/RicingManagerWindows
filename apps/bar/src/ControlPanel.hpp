#pragma once

#include "BarPanel.hpp"

#include "rmw/providers/Brightness.hpp"
#include "rmw/providers/Mixer.hpp"
#include "rmw/providers/Outputs.hpp"
#include "rmw/providers/Radios.hpp"
#include "rmw/providers/Secret.hpp"
#include "rmw/providers/Wifi.hpp"
#include "rmw/providers/Workbench.hpp"

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace rmw::barapp
{

// The internet, Bluetooth, the sound, the screen's light and the battery in one panel
// (apps/bar/ui/control.slint). Everything it asks of Windows is asked on threads that are there only while it
// is open.
class ControlPanel final : public BarPanel
{
public:
    static ControlPanel& instance();

    // Who is asked: Windows (makeWifiPort()...), or made-up ones for the pictures (PanelSamples.hpp).
    struct Ports
    {
        std::function<std::unique_ptr<providers::WifiPort>(std::function<void()> nudge)> wifi;
        std::function<std::unique_ptr<providers::RadioPort>()> radios;
        std::function<std::unique_ptr<providers::BrightnessPort>()> light;
        std::function<std::unique_ptr<providers::OutputPort>()> outputs;
        std::function<providers::PowerLook()> power;
    };

private:
    ControlPanel();

    void made() override;
    void opening() override;
    [[nodiscard]] bool ready() const override;
    void turned(std::string_view page) override;
    void closed() override;
    void forgotten() override;

    void tellWords();
    void openPage(std::string_view name);

    void tellInternet();
    void tellNetworks();
    void pick(std::size_t row);
    void join(std::size_t row);
    void choose(const std::string& ssid);
    void dropSecret();
    [[nodiscard]] bool asks(const providers::WifiNetwork& network) const;

    void tellRadios();
    void mixed(const providers::MixerState& state);
    void tellSound();
    void tellOutputs();
    void tellLight();
    void tellPower();

    Ports m_ports;
    // What was answered since it opened; before that, what was known the last time.
    struct Heard
    {
        bool wifi = false;
        bool radios = false;
        bool light = false;
        bool outputs = false;
        bool mixer = false;
    };
    Heard m_heard;
    providers::WifiState m_wifi;
    providers::RadioState m_radios;
    std::optional<int> m_light;
    providers::OutputState m_outputs;
    providers::MixerState m_mix;
    std::vector<providers::MixerApp> m_apps; // in the order they are shown
    std::vector<std::string> m_rows;         // the networks' names, as shown
    std::string m_chosen;                    // ssid
    std::string m_trouble;                   // about it, found out before Windows was asked
    bool m_entering = false;                 // it was asked to join, and did not answer yet
    bool m_retyping = false;                 // the trouble was read: another password is being written
    unsigned m_triesBefore = 0;              // ... WifiState::tries when it was

    std::shared_ptr<slint::VectorModel<Value>> m_networkRows;
    std::shared_ptr<slint::VectorModel<Value>> m_appRows;
    std::shared_ptr<slint::VectorModel<Value>> m_outputRows;

    std::shared_ptr<int> m_open; // while it is open: what comes after is of nobody
    std::unique_ptr<providers::Workbench<providers::WifiBrain>> m_wifiBench;
    std::unique_ptr<providers::Workbench<providers::RadioBrain>> m_radioBench;
    std::unique_ptr<providers::Workbench<providers::BrightnessBrain>> m_lightBench;
    std::unique_ptr<providers::Workbench<providers::OutputBrain>> m_outputBench;
    std::unique_ptr<providers::Mixer> m_mixer;
    slint::Timer m_tick;
};

} // namespace rmw::barapp

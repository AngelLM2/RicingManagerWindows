#include "ControlPanel.hpp"

#include "AppFaces.hpp"
#include "PanelSamples.hpp"
#include "PanelWords.hpp"
#include "Widgets.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/platform/Apps.hpp"
#include "rmw/providers/System.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Struct;
using slint::interpreter::Value;
using namespace providers;
using namespace std::chrono_literals;

constexpr std::size_t kMostApps = 5;
constexpr double kAppSide = 22.0; // logical px
constexpr auto kTick = 2s;        // the battery, the cable, an icon that was late
constexpr double kDarkest = 2.0;  // percent: never a black screen

Value text(std::string_view words)
{
    return Value(slint::SharedString(words));
}

std::optional<std::size_t> rowOf(std::span<const Value> arguments)
{
    const auto row = arguments.empty() ? std::nullopt : arguments[0].to_number();
    return row && *row >= 0 ? std::optional(static_cast<std::size_t>(*row)) : std::nullopt;
}

// Puts `rows` where they go: in the rows that are there when they are as many, which then keep what is going
// on in them (a slider in the hand). True when they are not.
bool place(std::shared_ptr<slint::VectorModel<Value>>& model, const std::vector<Value>& rows)
{
    if (model && model->row_count() == rows.size())
    {
        for (std::size_t i = 0; i < rows.size(); ++i)
        {
            model->set_row_data(i, rows[i]);
        }
        return false;
    }
    model = std::make_shared<slint::VectorModel<Value>>(rows);
    return true;
}

// A password in Slint's hands is a buffer that the field, its property and what we are handed share: wiped
// there, it is gone from all of them. (Not from what the field keeps to undo what was typed: that goes with
// the field.)
void wipeShared(const slint::SharedString& secret) noexcept
{
    const std::size_t length = secret.size();
    if (length > 0)
    {
        wipe(const_cast<char*>(secret.data()), length); // NOLINT(cppcoreguidelines-pro-type-const-cast)
    }
}

} // namespace

ControlPanel& ControlPanel::instance()
{
    static ControlPanel panel;
    return panel;
}

ControlPanel::ControlPanel()
    : BarPanel("control")
{
    if (auto samples = samplePorts())
    {
        m_ports = std::move(*samples);
        return;
    }
    m_ports.wifi = &makeWifiPort;
    m_ports.radios = &makeRadioPort;
    m_ports.light = &makeBrightnessPort;
    m_ports.outputs = &makeOutputPort;
    m_ports.power = &samplePower;
}

// ---- opening and closing ------------------------------------------------------------------------------

void ControlPanel::made()
{
    answers("wifi-toggled", [this](auto) {
        const bool on = !m_wifi.on;
        set("wifi-on", Value(on)); // at once: the radio takes a second or two
        choose({});
        if (m_wifiBench)
        {
            m_wifiBench->ask("power", [on](WifiBrain& brain) { brain.power(on); });
        }
    });
    answers("net-acted", [this](auto) { openPage("location"); });
    answers("pick", [this](auto arguments) {
        if (const auto row = rowOf(arguments))
        {
            pick(*row);
        }
    });
    answers("join", [this](auto arguments) {
        if (const auto row = rowOf(arguments))
        {
            join(*row);
        }
    });
    answers("leave", [this](auto) {
        choose({});
        if (m_wifiBench)
        {
            m_wifiBench->ask("leave", [](WifiBrain& brain) { brain.leave(); });
        }
    });
    answers("forget-network", [this](auto arguments) {
        const auto row = rowOf(arguments);
        if (row && *row < m_wifi.networks.size() && m_wifiBench)
        {
            m_wifiBench->ask("forget",
                             [ssid = m_wifi.networks[*row].ssid](WifiBrain& brain) { brain.forget(ssid); });
            choose({});
        }
    });
    answers("put-away", [this](auto) { choose({}); });
    answers("typed", [this](auto) {
        m_trouble.clear();
        m_retyping = true;
        say("trouble", "");
    });
    answers("bluetooth-toggled", [this](auto) {
        const bool on = !m_radios.bluetoothOn;
        set("bluetooth-on", Value(on));
        if (m_radioBench)
        {
            m_radioBench->ask("bluetooth", [on](RadioBrain& brain) { brain.bluetooth(on); });
        }
    });
    answers("airplane-toggled", [this](auto) {
        const bool on = !m_radios.airplaneOn;
        set("airplane-on", Value(on));
        if (m_radioBench)
        {
            m_radioBench->ask("airplane", [on](RadioBrain& brain) { brain.airplane(on); });
        }
    });
    answers("level-moved", [this](auto arguments) {
        const auto level = arguments.empty() ? std::nullopt : arguments[0].to_number();
        if (level && m_mixer)
        {
            m_mix.level = static_cast<float>(*level);
            m_mix.muted = false;
            set("level", Value(*level));
            set("muted", Value(false));
            m_mixer->setLevel(m_mix.level);
        }
    });
    answers("mute-toggled", [this](auto) {
        if (m_mixer)
        {
            m_mix.muted = !m_mix.muted;
            set("muted", Value(m_mix.muted));
            m_mixer->toggleMute();
        }
    });
    answers("output-picked", [this](auto arguments) {
        const auto row = rowOf(arguments);
        if (row && *row < m_outputs.outputs.size() && m_outputBench)
        {
            m_outputBench->ask("choose",
                               [id = m_outputs.outputs[*row].id](OutputBrain& brain) { brain.choose(id); });
        }
    });
    answers("app-moved", [this](auto arguments) {
        const auto row = rowOf(arguments);
        const auto level = arguments.size() == 2 ? arguments[1].to_number() : std::nullopt;
        if (row && level && *row < m_apps.size() && m_mixer)
        {
            m_apps[*row].level = static_cast<float>(*level);
            m_apps[*row].muted = false;
            m_mixer->setLevel(m_apps[*row].identity, m_apps[*row].level);
            tellSound();
        }
    });
    answers("app-muted", [this](auto arguments) {
        if (const auto row = rowOf(arguments); row && *row < m_apps.size() && m_mixer)
        {
            m_apps[*row].muted = !m_apps[*row].muted;
            m_mixer->toggleMute(m_apps[*row].identity);
            tellSound();
        }
    });
    answers("light-moved", [this](auto arguments) {
        const auto level = arguments.empty() ? std::nullopt : arguments[0].to_number();
        if (level && m_lightBench)
        {
            const int percent = static_cast<int>(std::lround(std::clamp(*level * 100.0, kDarkest, 100.0)));
            m_light = percent;
            set("brightness", Value(percent / 100.0));
            m_lightBench->ask("light", [percent](BrightnessBrain& brain) { brain.set(percent); });
        }
    });
    answers("open-page", [this](auto arguments) {
        if (const auto name = arguments.empty() ? std::nullopt : arguments[0].to_string())
        {
            openPage(std::string_view(*name));
        }
    });
}

void ControlPanel::turned(std::string_view page)
{
    tellWords();
    say("section", page);
}

void ControlPanel::opening()
{
    m_heard = {};
    m_entering = false;
    choose({});
    m_open = std::make_shared<int>(0);
    // What a thread says is heard by the panel that asked, if it is still open.
    const auto hears = [this](auto how) {
        return [this, how, open = std::weak_ptr<int>(m_open)](const auto& said) {
            slint::invoke_from_event_loop([this, how, open, said] {
                if (!open.expired())
                {
                    how(said);
                }
            });
        };
    };
    m_wifiBench = std::make_unique<Workbench<WifiBrain>>(
        "wi-fi", [make = m_ports.wifi,
                  tell = std::function<void(const WifiState&)>(hears([this](const WifiState& state) {
                      m_heard.wifi = true;
                      m_wifi = state;
                      tellInternet();
                  }))](std::function<void()> nudge) {
            return std::make_unique<WifiBrain>(make(std::move(nudge)), tell);
        });
    m_radioBench = std::make_unique<Workbench<RadioBrain>>(
        "radios", [make = m_ports.radios,
                   tell = std::function<void(const RadioState&)>(hears([this](const RadioState& state) {
                       m_heard.radios = true;
                       m_radios = state;
                       tellRadios();
                   }))](const std::function<void()>&) { return std::make_unique<RadioBrain>(make(), tell); });
    m_lightBench = std::make_unique<Workbench<BrightnessBrain>>(
        "brightness",
        [make = m_ports.light,
         tell = std::function<void(std::optional<int>)>(hears([this](const std::optional<int>& now) {
             m_heard.light = true;
             m_light = now;
             tellLight();
         }))](const std::function<void()>&) { return std::make_unique<BrightnessBrain>(make(), tell); });
    m_outputBench = std::make_unique<Workbench<OutputBrain>>(
        "sound outputs",
        [make = m_ports.outputs,
         tell = std::function<void(const OutputState&)>(hears([this](const OutputState& state) {
             m_heard.outputs = true;
             const bool refused = state.refused && !m_outputs.refused;
             m_outputs = state;
             tellOutputs();
             if (refused)
             {
                 openPage("sound"); // it is chosen there
             }
         }))](const std::function<void()>&) { return std::make_unique<OutputBrain>(make(), tell); });
    m_outputs.refused = false;
    m_mixer =
        std::make_unique<Mixer>(std::function<void(const MixerState&)>(hears([this](const MixerState& state) {
            m_heard.mixer = true;
            mixed(state);
        })));
    m_mixer->watch(true);
    tellInternet();
    tellRadios();
    tellSound();
    tellOutputs();
    tellLight();
    tellPower();
    m_tick.start(slint::TimerMode::Repeated, kTick, [this] {
        tellPower();
        tellInternet(); // a cable came or went
        tellSound();    // an app's icon came late
    });
}

bool ControlPanel::ready() const
{
    return m_heard.wifi && m_heard.radios && m_heard.light && m_heard.outputs && m_heard.mixer;
}

void ControlPanel::closed()
{
    m_open.reset();
    m_tick.stop();
    m_wifiBench.reset();
    m_radioBench.reset();
    m_lightBench.reset();
    m_outputBench.reset();
    m_mixer.reset();
    if (there())
    {
        choose({});
    }
}

void ControlPanel::forgotten()
{
    m_wifi = {};
    m_mix = {};
    m_apps = {};
    m_outputs = {};
    m_rows = {};
    m_networkRows.reset();
    m_appRows.reset();
    m_outputRows.reset();
}

void ControlPanel::tellWords()
{
    const bool pt = portuguese();
    const auto both = [pt](std::string_view portugueseWords, std::string_view english) {
        return text(pt ? portugueseWords : english);
    };
    set("words", Value(Struct{{"connect", both("Conectar", "Connect")},
                              {"disconnect", both("Desconectar", "Disconnect")},
                              {"forget", both("Esquecer", "Forget")},
                              {"cancel", both("Cancelar", "Cancel")},
                              {"password", both("Senha da rede", "Network password")},
                              {"show", both("Mostrar a senha", "Show the password")},
                              {"hide", both("Esconder a senha", "Hide the password")},
                              {"bluetooth", text("Bluetooth")},
                              {"devices", both("Aparelhos Bluetooth", "Bluetooth devices")},
                              {"airplane", both("Modo avi\u00E3o", "Airplane mode")},
                              {"sound", both("Som", "Sound")},
                              {"light", both("Brilho da tela", "Brightness")},
                              {"battery", both("Bateria", "Battery")},
                              {"outputs", both("Onde o som sai", "Where the sound plays")},
                              {"apps", both("Cada app", "Each app")},
                              {"mute", both("Calar", "Mute")},
                              {"network-page", both("Mais op\u00E7\u00F5es de rede", "More network options")},
                              {"sound-page", both("Mais op\u00E7\u00F5es de som", "More sound options")},
                              {"power-page", both("Energia e modos do Windows", "Windows' power and modes")},
                              {"notifications",
                               both("Notifica\u00E7\u00F5es do Windows", "Windows' notifications")}}));
}

// One of Windows' own pages, by our name for it.
void ControlPanel::openPage(std::string_view name)
{
    const wchar_t* const uri = name == "network"
                                   ? m_wifi.card ? L"ms-settings:network-wifi" : L"ms-settings:network-status"
                               : name == "networks"      ? L"ms-availablenetworks:"
                               : name == "location"      ? L"ms-settings:privacy-location"
                               : name == "bluetooth"     ? L"ms-settings:bluetooth"
                               : name == "sound"         ? L"ms-settings:sound"
                               : name == "power"         ? L"ms-settings:powersleep"
                               : name == "notifications" ? L"ms-actioncenter:"
                                                         : nullptr;
    if (uri != nullptr)
    {
        hide();
        platform::openInBackground(uri, "bar: control panel");
    }
}

// ---- the internet -------------------------------------------------------------------------------------

bool ControlPanel::asks(const WifiNetwork& network) const
{
    const bool wrong = m_wifi.step == WifiStep::WrongKey && m_wifi.stepOf == network.ssid;
    return asksPassword(network.kind) && (network.profile.empty() || wrong) && !network.joined;
}

void ControlPanel::tellInternet()
{
    const bool pt = portuguese();
    const auto both = [pt](const char* portugueseWords, const char* english) {
        return std::string(pt ? portugueseWords : english);
    };
    const auto link = networkLink();
    const bool wired = link == NetworkLink::Wired;
    const auto joined = std::ranges::find(m_wifi.networks, true, &WifiNetwork::joined);
    std::string note;
    if (m_wifi.card && m_wifi.on && joined != m_wifi.networks.end())
    {
        note = joined->name;
    }
    else if (wired)
    {
        note = both("Conectado pelo cabo", "Connected by cable");
    }
    else if (m_wifi.card && !m_wifi.on)
    {
        note = both("Desligado", "Off");
    }
    else if (m_wifi.linked || link == NetworkLink::Wireless)
    {
        note = both("Conectado", "Connected");
    }
    else
    {
        note = m_wifi.card ? both("Sem rede", "Not connected") : both("Sem internet", "No internet");
    }
    std::string words;
    std::string button;
    if (m_wifi.card)
    {
        if (m_wifi.step == WifiStep::Refused && m_wifi.stepOf.empty())
        {
            words = both("O Windows n\u00E3o deixou mudar o Wi-Fi nesta conta.",
                         "Windows did not let this account change the Wi-Fi.");
        }
        else if (m_wifi.blocked)
        {
            words = both("Um bot\u00E3o ou uma tecla do PC desligou o Wi-Fi.",
                         "A switch or a key of the PC turned the Wi-Fi off.");
        }
        else if (!m_wifi.on)
        {
            words = both("Com o Wi-Fi ligado, as redes em volta aparecem aqui.",
                         "With the Wi-Fi on, the networks around show here.");
        }
        else if (m_wifi.denied)
        {
            words = both(
                "O Windows s\u00F3 mostra as redes em volta com a Localiza\u00E7\u00E3o ligada, para o PC e "
                "para os apps da \u00E1rea de trabalho.",
                "Windows shows the networks around only with Location on, for the PC and for desktop "
                "apps.");
            button = both("Abrir Localiza\u00E7\u00E3o", "Open Location");
        }
        else if (m_wifi.networks.empty())
        {
            words = both("Procurando redes em volta...", "Looking for networks...");
        }
    }
    const bool lit = m_wifi.card && m_wifi.on ? true : link != NetworkLink::Offline;
    say("net-title", m_wifi.card ? "Wi-Fi" : "Internet");
    say("net-note", note);
    say("net-sign", m_wifi.card ? m_wifi.on ? "wifi"
                                  : wired   ? "wired"
                                            : "offline"
                    : lit       ? "wired"
                                : "offline");
    set("net-lit", Value(lit));
    set("has-wifi", Value(m_wifi.card));
    set("wifi-on", Value(m_wifi.on));
    say("net-words", words);
    say("net-button", button);
    // The answer to what was asked, and not one from before.
    if (m_entering && m_wifi.tries != m_triesBefore && m_wifi.step != WifiStep::Joining)
    {
        m_entering = false;
        if (m_wifi.step == WifiStep::None)
        {
            choose({}); // in: its buttons go away
            return;     // told from there
        }
    }
    tellNetworks();
}

void ControlPanel::tellNetworks()
{
    const bool pt = portuguese();
    std::vector<Value> rows;
    for (const WifiNetwork& network : m_wifi.networks)
    {
        const bool about = m_wifi.stepOf == network.ssid;
        const bool busy =
            (about && m_wifi.step == WifiStep::Joining) || (m_entering && network.ssid == m_chosen);
        const bool open = network.kind == WifiKind::Open || network.kind == WifiKind::OpenSecret;
        const std::string_view note = busy                       ? pt ? "Conectando" : "Connecting"
                                      : network.joined           ? pt ? "Conectada" : "Connected"
                                      : !network.profile.empty() ? pt ? "Salva" : "Saved"
                                      : open                     ? pt ? "Aberta a todos" : "Open to anyone"
                                                                 : "";
        rows.emplace_back(Struct{{"name", text(network.name)},
                                 {"note", text(note)},
                                 {"bars", Value(static_cast<double>(network.bars))},
                                 {"locked", Value(!open)},
                                 {"saved", Value(!network.profile.empty())},
                                 {"joined", Value(network.joined)},
                                 {"busy", Value(busy)},
                                 {"asks", Value(!busy && asks(network))}});
    }
    const auto chosen = std::ranges::find(m_wifi.networks, m_chosen, &WifiNetwork::ssid);
    std::string trouble = m_trouble;
    if (trouble.empty() && !m_entering && !m_retyping && !m_chosen.empty() && m_wifi.stepOf == m_chosen)
    {
        switch (m_wifi.step)
        {
        case WifiStep::WrongKey:
            trouble = pt ? "A senha n\u00E3o est\u00E1 certa. Confira e tente de novo."
                         : "That is not the password. Check it and try again.";
            break;
        case WifiStep::NoAnswer:
            trouble = pt ? "N\u00E3o deu para entrar nesta rede. Ela pode estar longe demais."
                         : "Could not join this network. It may be too far away.";
            break;
        case WifiStep::Refused:
            trouble = pt ? "O Windows n\u00E3o deixou fazer isso nesta conta."
                         : "Windows did not let this account do that.";
            break;
        case WifiStep::None:
        case WifiStep::Joining:
            break;
        }
    }
    if (place(m_networkRows, rows))
    {
        setRows("networks", m_networkRows);
        rowsChanged();
    }
    say("trouble", trouble);
    say("chosen", chosen == m_wifi.networks.end() ? std::string_view() : std::string_view(chosen->name));
}

void ControlPanel::choose(const std::string& ssid)
{
    dropSecret();
    m_chosen = ssid;
    m_trouble.clear();
    m_retyping = false;
    m_entering = false;
    tellNetworks();
}

void ControlPanel::dropSecret()
{
    if (const auto secret = ui().get_property("secret"))
    {
        if (const auto words = secret->to_string())
        {
            wipeShared(*words);
        }
    }
    say("secret", "");
}

void ControlPanel::pick(std::size_t row)
{
    if (row >= m_wifi.networks.size())
    {
        return;
    }
    const WifiNetwork network = m_wifi.networks[row];
    if (network.ssid == m_chosen)
    {
        choose({});
        return;
    }
    const bool strange = network.kind == WifiKind::Company || network.kind == WifiKind::Other;
    if (strange && network.profile.empty())
    {
        openPage("networks"); // a name, a certificate: Windows asks for those
        return;
    }
    choose(network.ssid);
    if (!network.joined && !asks(network))
    {
        join(row); // nothing to ask: a click is enough
    }
}

void ControlPanel::join(std::size_t row)
{
    if (row >= m_wifi.networks.size() || !m_wifiBench)
    {
        return;
    }
    const WifiNetwork& network = m_wifi.networks[row];
    auto password = std::make_shared<Secret>();
    if (asks(network))
    {
        const auto typed = ui().get_property("secret");
        if (const auto words = typed ? typed->to_string() : std::nullopt)
        {
            *password = Secret(std::string_view(*words));
        }
        if (!goodPassword(password->view()))
        {
            m_trouble = portuguese() ? "A senha de uma rede tem pelo menos oito letras ou n\u00FAmeros."
                                     : "A network's password has at least eight letters or numbers.";
            tellNetworks();
            return;
        }
    }
    dropSecret();
    m_trouble.clear();
    m_retyping = false;
    m_entering = true;
    m_triesBefore = m_wifi.tries;
    m_wifiBench->ask("join",
                     [ssid = network.ssid, password](WifiBrain& brain) { brain.join(ssid, *password); });
    tellNetworks();
}

// ---- the radios ---------------------------------------------------------------------------------------

void ControlPanel::tellRadios()
{
    const bool pt = portuguese();
    const auto state = [&](bool on) {
        return m_radios.refused ? pt ? "O Windows n\u00E3o deixou" : "Windows said no"
               : on             ? pt ? "Ligado" : "On"
               : pt             ? "Desligado"
                                : "Off";
    };
    set("has-bluetooth", Value(m_radios.bluetooth));
    set("bluetooth-on", Value(m_radios.bluetoothOn));
    say("bluetooth-note", state(m_radios.bluetoothOn));
    set("has-airplane", Value(m_radios.airplane));
    set("airplane-on", Value(m_radios.airplaneOn));
    say("airplane-note", state(m_radios.airplaneOn));
}

// ---- the sound ----------------------------------------------------------------------------------------

void ControlPanel::mixed(const MixerState& state)
{
    m_mix = state;
    // The ones that were there keep their places: nothing moves under the mouse.
    std::vector<MixerApp> next;
    for (const MixerApp& app : m_apps)
    {
        const auto now = std::ranges::find(state.apps, app.identity, &MixerApp::identity);
        if (now != state.apps.end())
        {
            next.push_back(*now);
        }
    }
    for (const bool playing : {true, false})
    {
        for (const MixerApp& app : state.apps)
        {
            if (app.playing == playing && next.size() < kMostApps &&
                std::ranges::find(next, app.identity, &MixerApp::identity) == next.end())
            {
                next.push_back(app);
            }
        }
    }
    m_apps = std::move(next);
    tellSound();
}

void ControlPanel::tellSound()
{
    const bool pt = portuguese();
    set("has-sound", Value(m_mix.device || !m_heard.mixer));
    say("sound-note", pt ? "Nenhuma sa\u00EDda de som" : "No sound output");
    set("level", Value(static_cast<double>(m_mix.level)));
    set("muted", Value(m_mix.muted));
    constexpr double kLarge = 1.75; // from there on MenuWindow draws at the panel's own size
    const int side = static_cast<int>(std::lround(kAppSide * scale() * (scale() < kLarge ? 2.0 : 1.0)));
    std::vector<Value> rows;
    for (const MixerApp& app : m_apps)
    {
        std::string name = "Windows"; // its own sounds
        slint::Image picture;
        if (!app.identity.empty())
        {
            const auto face = AppFaces::instance().of(app.identity, nullptr);
            // (Ours is called like all of ours: what it plays is the video of the wallpaper.)
            name = app.identity.ends_with(L"\\rmw-wallpaper.exe") ? "Wallpaper" : face->name;
            picture = face->picture ? face->picture->at(side, false) : slint::Image();
        }
        rows.emplace_back(Struct{{"name", text(name)},
                                 {"picture", Value(picture)},
                                 {"has-picture", Value(picture.size().width > 0)},
                                 {"level", Value(static_cast<double>(app.level))},
                                 {"muted", Value(app.muted)}});
    }
    if (place(m_appRows, rows))
    {
        setRows("apps", m_appRows);
        rowsChanged();
    }
}

void ControlPanel::tellOutputs()
{
    std::vector<Value> rows;
    for (const SoundOutput& output : m_outputs.outputs)
    {
        rows.emplace_back(Struct{{"name", text(output.name)},
                                 {"sign", text(output.kind == OutputKind::Headphones ? "headphones"
                                               : output.kind == OutputKind::Screen   ? "monitor"
                                                                                     : "volume")},
                                 {"current", Value(output.current)}});
    }
    if (place(m_outputRows, rows))
    {
        setRows("outputs", m_outputRows);
        rowsChanged();
    }
}

// ---- the light and the battery ------------------------------------------------------------------------

void ControlPanel::tellLight()
{
    set("has-light", Value(m_light.has_value()));
    set("brightness", Value(m_light.value_or(0) / 100.0));
}

void ControlPanel::tellPower()
{
    const bool pt = portuguese();
    const PowerLook power = m_ports.power();
    set("has-battery", Value(power.battery));
    set("charge", Value(power.percent / 100.0));
    set("charging", Value(power.charging));
    say("battery-note", batteryWords(power, pt));
    say("battery-words",
        power.saver
            ? pt ? "O Windows est\u00E1 economizando energia: a tela e os apps em segundo plano gastam menos."
                 : "Windows is saving energy: the screen and the apps in the background use less."
        : pt ? "A economia de energia est\u00E1 desligada."
             : "Energy saver is off.");
}

} // namespace rmw::barapp

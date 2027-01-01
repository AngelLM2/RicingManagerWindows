#include "SystemWidgets.hpp"

#include "Panels.hpp"
#include "SlintPlatform.hpp"
#include "Tooltip.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/platform/Apps.hpp"
#include "rmw/platform/WindowsVersion.hpp"
#include "rmw/providers/System.hpp"
#include "rmw/providers/Volume.hpp"

#include <windows.h>

#include <wil/resource.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Value;
using namespace std::chrono_literals;

// "{}" in a rice-given format is the value; nothing else is interpreted (a rice is untrusted).
std::string fill(std::string_view format, std::string_view value)
{
    constexpr std::size_t kMax = 128;
    format = utf8Prefix(format, kMax);
    std::string text;
    for (std::size_t i = 0; i < format.size() && text.size() < kMax; ++i)
    {
        if (format.substr(i, 2) == "{}")
        {
            text += value;
            ++i;
            continue;
        }
        text += format[i];
    }
    // Cut between two characters: half of one is invalid UTF-8, and Slint aborts on it.
    return std::string(utf8Prefix(text, kMax));
}

std::string rate(double bytesPerSecond)
{
    if (bytesPerSecond >= 1024.0 * 1024.0)
    {
        return std::format("{:.1f} MB/s", bytesPerSecond / (1024.0 * 1024.0));
    }
    return std::format("{:.0f} KB/s", bytesPerSecond / 1024.0);
}

// A status that refreshes itself: CPU, memory, network, battery. An icon, and its text when the
// rice's `label` says so.
class LabelProvider : public Provider
{
public:
    LabelProvider(const bar::Slot& slot, const Instance& instance, std::chrono::milliseconds period,
                  bool textByDefault)
        : m_prefix(slot.prefix)
        , m_instance(instance)
    {
        instance->set_property(m_prefix + "-show-text",
                               Value(settingBool(*slot.item, "label", textByDefault)));
        instance->set_property(m_prefix + "-shown", Value(true));
        instance->set_property(m_prefix + "-level", Value(-1.0)); // only a battery has one
        m_timer.start(slint::TimerMode::Repeated, period, [this] { refresh(); });
    }

protected:
    void show(const std::string& text, bool shown = true)
    {
        if (text == m_text && shown == m_shown)
        {
            return;
        }
        m_text = text;
        m_shown = shown;
        if (auto instance = m_instance.lock())
        {
            (*instance)->set_property(m_prefix + "-text", Value(slint::SharedString(text)));
            (*instance)->set_property(m_prefix + "-shown", Value(shown));
        }
    }

    // One of the bar's line icons (apps/bar/ui/icons).
    void showLine(std::string_view icon)
    {
        if (icon == m_line)
        {
            return;
        }
        m_line = icon;
        if (auto instance = m_instance.lock())
        {
            (*instance)->set_property(m_prefix + "-line", Value(slint::SharedString(icon)));
        }
    }

    // A click opens a panel of ours, or a page of Windows' (one of ours, never the rice's).
    void opensOnClick(const wchar_t* uri, std::optional<PanelPage> page = std::nullopt)
    {
        if (auto instance = m_instance.lock())
        {
            (*instance)->set_callback(m_prefix + "-clicked",
                                      [uri, page, bar = m_instance](std::span<const Value>) {
                                          Tooltip::instance().hide();
                                          const auto there = bar.lock();
                                          if (page && there && openPanel(*page, *there))
                                          {
                                              return Value();
                                          }
                                          platform::openInBackground(uri, "bar: a widget's page");
                                          return Value();
                                      });
        }
    }

    // What the mouse reads when it rests on it.
    void tells(std::function<std::string()> tip)
    {
        if (auto instance = m_instance.lock())
        {
            (*instance)->set_callback(m_prefix + "-hover",
                                      [tip = std::move(tip)](std::span<const Value> arguments) {
                                          if (!arguments.empty() && arguments[0].to_bool().value_or(false))
                                          {
                                              Tooltip::instance().rest(tip);
                                          }
                                          else
                                          {
                                              Tooltip::instance().hide();
                                          }
                                          return Value();
                                      });
        }
    }

    // Called by the derived constructor once, then on the timer.
    virtual void refresh() = 0;

    [[nodiscard]] const std::string& prefix() const noexcept { return m_prefix; }
    [[nodiscard]] const slint::ComponentWeakHandle<slint::interpreter::ComponentInstance>& instance()
        const noexcept
    {
        return m_instance;
    }

private:
    std::string m_prefix;
    slint::ComponentWeakHandle<slint::interpreter::ComponentInstance> m_instance;
    std::string m_text;
    std::string_view m_line; // a literal
    bool m_shown = true;
    slint::Timer m_timer; // last: stops before the rest goes away
};

class CpuProvider final : public LabelProvider
{
public:
    CpuProvider(const bar::Slot& slot, const Instance& instance)
        : LabelProvider(slot, instance, 2s, true)
        , m_format(settingString(*slot.item, "format", "{}%"))
    {
        showLine("cpu");
        opensOnClick(L"taskmgr.exe");
        tells([] { return std::string(portuguese() ? "Processador" : "Processor"); });
        refresh();
    }

private:
    void refresh() override
    {
        if (const auto load = m_sampler.sample())
        {
            show(fill(m_format, std::format("{:.0f}", *load)));
        }
    }

    std::string m_format;
    providers::CpuSampler m_sampler;
};

class MemoryProvider final : public LabelProvider
{
public:
    MemoryProvider(const bar::Slot& slot, const Instance& instance)
        : LabelProvider(slot, instance, 5s, true)
        , m_format(settingString(*slot.item, "format", "{}%"))
    {
        showLine("memory");
        opensOnClick(L"taskmgr.exe");
        tells([] {
            const auto memory = providers::sampleMemory();
            constexpr double kGiB = 1024.0 * 1024.0 * 1024.0;
            return memory
                       ? std::format("{} {:.1f} / {:.0f} GB", portuguese() ? "Mem\u00F3ria:" : "Memory:",
                                     static_cast<double>(memory->totalBytes - memory->availableBytes) / kGiB,
                                     static_cast<double>(memory->totalBytes) / kGiB)
                       : std::string();
        });
        refresh();
    }

private:
    void refresh() override
    {
        if (const auto memory = providers::sampleMemory())
        {
            show(fill(m_format, std::to_string(memory->load)));
        }
    }

    std::string m_format;
};

// Wi-Fi, a cable, or nothing: the icon says it. How much goes by shows only when the rice asks for it
// (label = true, or a format of its own).
class NetworkProvider final : public LabelProvider
{
public:
    NetworkProvider(const bar::Slot& slot, const Instance& instance)
        : LabelProvider(slot, instance, 3s, slot.item->config.find("format") != nullptr)
        , m_format(settingString(*slot.item, "format", "↓ {} ↑ {}"))
        , m_rates(settingBool(*slot.item, "label", slot.item->config.find("format") != nullptr))
    {
        opensOnClick(L"ms-availablenetworks:", PanelPage::Internet);
        tells([] {
            const auto link = providers::networkLink();
            const bool pt = portuguese();
            return std::string(link == providers::NetworkLink::Wireless ? "Wi-Fi"
                               : link == providers::NetworkLink::Wired
                                   ? pt ? "Rede por cabo" : "Wired network"
                               : pt ? "Sem internet"
                                    : "No network");
        });
        refresh();
    }

private:
    void refresh() override
    {
        const auto link = providers::networkLink();
        showLine(link == providers::NetworkLink::Wireless ? "wifi"
                 : link == providers::NetworkLink::Wired  ? "wired"
                                                          : "offline");
        const auto rates = m_rates ? m_sampler.sample() : std::nullopt;
        if (!rates)
        {
            return;
        }
        const std::string down = rate(rates->downBytesPerSecond);
        const std::string up = rate(rates->upBytesPerSecond);
        // Two placeholders: down, then up.
        const auto first = m_format.find("{}");
        show(first == std::string::npos
                 ? m_format
                 : fill(m_format.substr(0, first + 2), down) + fill(m_format.substr(first + 2), up));
    }

    std::string m_format;
    bool m_rates = false;
    providers::NetworkSampler m_sampler;
};

class BatteryProvider final : public LabelProvider
{
public:
    BatteryProvider(const bar::Slot& slot, const Instance& instance)
        : LabelProvider(slot, instance, 5s, false) // cheap to ask, and the cable shows as soon as it is in
        , m_format(settingString(*slot.item, "format", "{}"))
        , m_always(settingBool(*slot.item, "label", slot.item->config.find("format") != nullptr))
    {
        showLine("battery");
        opensOnClick(L"ms-settings:powersleep", PanelPage::Battery);
        tells([] {
            const auto battery = providers::sampleBattery();
            const bool pt = portuguese();
            return std::format("{}: {}%{}", pt ? "Bateria" : "Battery", battery.percent,
                               !battery.pluggedIn ? ""
                               : pt               ? ", na tomada"
                                                  : ", plugged in");
        });
        refresh();
    }

private:
    void refresh() override
    {
        const auto battery = providers::sampleBattery();
        if (!battery.present)
        {
            show({}, false); // a desktop: nothing to show
            return;
        }
        if (auto shown = instance().lock())
        {
            (*shown)->set_property(prefix() + "-level", Value(std::min(battery.percent, 100U) / 100.0));
            (*shown)->set_property(prefix() + "-charging", Value(battery.pluggedIn));
            // Its drawing says how full it is; the number comes when it starts to matter.
            constexpr unsigned kLow = 20;
            (*shown)->set_property(prefix() + "-show-text",
                                   Value(m_always || (battery.percent <= kLow && !battery.pluggedIn)));
        }
        show(fill(m_format, std::to_string(battery.percent)));
    }

    std::string m_format;
    bool m_always = false;
};

// The default output device's volume (providers::VolumeWatcher talks to Core Audio on a thread of
// its own). Only text crosses back to the UI thread.
class VolumeProvider final : public Provider
{
public:
    VolumeProvider(const bar::Slot& slot, const Instance& instance)
        : m_prefix(slot.prefix)
        , m_instance(instance)
        , m_owner(std::make_shared<Owner>())
        , m_watcher([owner = m_owner](const providers::VolumeState& state) { publish(owner, state); })
    {
        m_owner->provider = this;
        // The speaker says enough; the number is in its tip.
        instance->set_property(m_prefix + "-show-text", Value(settingBool(*slot.item, "label", false)));
        instance->set_property(m_prefix + "-level", Value(-1.0));
        instance->set_callback(m_prefix + "-clicked", [this](std::span<const Value>) {
            Tooltip::instance().hide();
            if (const auto there = m_instance.lock(); there && openPanel(PanelPage::Sound, *there))
            {
                return Value();
            }
            m_watcher.toggleMute();
            return Value();
        });
        instance->set_callback(m_prefix + "-hover", [this](std::span<const Value> arguments) {
            if (!arguments.empty() && arguments[0].to_bool().value_or(false))
            {
                Tooltip::instance().rest([this] { return tip(); });
            }
            else
            {
                Tooltip::instance().hide();
            }
            return Value();
        });
        instance->set_callback(m_prefix + "-scrolled", [this](std::span<const Value> arguments) {
            if (const auto notches = arguments.empty() ? std::nullopt : arguments[0].to_number())
            {
                m_turned = std::chrono::steady_clock::now();
                m_watcher.step(static_cast<float>(*notches) * 0.02F);
            }
            return Value();
        });
        show({});
    }

    ~VolumeProvider() override
    {
        Tooltip::instance().hide();
        const std::scoped_lock lock(m_owner->mutex);
        m_owner->provider = nullptr;
    }
    VolumeProvider(const VolumeProvider&) = delete;
    VolumeProvider& operator=(const VolumeProvider&) = delete;
    VolumeProvider(VolumeProvider&&) = delete;
    VolumeProvider& operator=(VolumeProvider&&) = delete;

private:
    struct Owner
    {
        std::mutex mutex;
        VolumeProvider* provider = nullptr; // UI thread only, and only while it lives
    };

    // Hands the state to the UI thread; Slint objects are touched only there.
    static void publish(const std::shared_ptr<Owner>& owner, providers::VolumeState state)
    {
        slint::invoke_from_event_loop([owner, state] {
            VolumeProvider* provider = nullptr;
            {
                const std::scoped_lock lock(owner->mutex);
                provider = owner->provider;
            }
            if (provider != nullptr)
            {
                provider->show(state);
            }
        });
    }

    [[nodiscard]] std::string tip() const
    {
        const bool pt = portuguese();
        if (!m_state || !m_state->device)
        {
            return pt ? "Nenhuma sa\u00EDda de som" : "No sound output";
        }
        return m_state->muted ? std::string(pt ? "Som desligado" : "Muted")
                              : std::format("Volume: {}%", std::lround(m_state->level * 100.0F));
    }

    void show(const std::optional<providers::VolumeState>& state)
    {
        m_state = state;
        // No device yet: the speaker alone.
        std::string_view line = "volume";
        std::string text;
        if (state && state->device)
        {
            const int percent = static_cast<int>(std::lround(state->level * 100.0F));
            line = state->muted || percent == 0 ? "volume-off" : percent < 50 ? "volume-low" : "volume";
            text = state->muted ? std::string() : std::to_string(percent);
        }
        if (auto instance = m_instance.lock())
        {
            (*instance)->set_property(m_prefix + "-line", Value(slint::SharedString(line)));
            (*instance)->set_property(m_prefix + "-text", Value(slint::SharedString(text)));
            (*instance)->set_property(m_prefix + "-shown", Value(true));
        }
        if (m_state && std::chrono::steady_clock::now() - m_turned < kJustTurned)
        {
            Tooltip::instance().tell(tip()); // how loud it is now, while the wheel turns
        }
    }

    static constexpr std::chrono::milliseconds kJustTurned{400};
    std::chrono::steady_clock::time_point m_turned;
    std::string m_prefix;
    slint::ComponentWeakHandle<slint::interpreter::ComponentInstance> m_instance;
    std::shared_ptr<Owner> m_owner;
    std::optional<providers::VolumeState> m_state;
    providers::VolumeWatcher m_watcher; // last: stops before the rest goes away
};

class NotificationsProvider final : public Provider
{
public:
    NotificationsProvider(const bar::Slot& slot, const Instance& instance)
    {
        const std::string target = settingString(*slot.item, "opens", "notifications");
        // Windows 10 has them in one place.
        const wchar_t* uri = target == "quick-settings" && platform::isWindows11()
                                 ? L"ms-actioncenter:controlcenter/&showFooter=true"
                                 : L"ms-actioncenter:";
        instance->set_callback(slot.prefix + "-clicked", [uri](std::span<const Value>) {
            platform::openInBackground(uri, "bar: notifications");
            return Value();
        });
    }
};

// Virtual desktops: Explorer keeps their list and the current one in the registry, which tells
// us when it changes. Switching is the keyboard shortcut (there is no public API for it).
class DesktopsProvider final : public Provider
{
public:
    DesktopsProvider(const bar::Slot& slot, const Instance& instance)
        : m_property(slot.prefix + "-desktops")
    {
        // The component's callback is `select` (RmwDesktops): under another name a click did nothing.
        if (!instance->set_callback(slot.prefix + "-select", [this](std::span<const Value> arguments) {
                const auto index = arguments.empty() ? std::nullopt : arguments[0].to_number();
                if (index)
                {
                    go(static_cast<int>(*index));
                }
                return Value();
            }))
        {
            log::warn("bar: desktops: no select callback");
        }
        const auto keys = providers::virtualDesktopKeys();
        std::vector<std::wstring> paths = {keys.list};
        if (!platform::isWindows11())
        {
            paths.push_back(keys.session); // the current one; Windows 11 says it with the list
        }
        for (const std::wstring& path : paths)
        {
            wil::unique_hkey key;
            if (RegOpenKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, KEY_READ | KEY_NOTIFY, key.put()) ==
                ERROR_SUCCESS)
            {
                m_keys.push_back(std::move(key));
            }
        }
        if (!m_keys.empty())
        {
            m_changed.reset(CreateEventW(nullptr, FALSE, FALSE, nullptr));
            arm();
            if (auto* loop = Win32Platform::current(); loop != nullptr && m_changed)
            {
                loop->watch(m_changed.get(), [this] {
                    arm();
                    refresh();
                });
            }
        }
        instance->set_property(m_property, Value(std::shared_ptr<slint::Model<Value>>(m_model)));
        refresh();
    }

    ~DesktopsProvider() override
    {
        if (auto* loop = Win32Platform::current(); loop != nullptr && m_changed)
        {
            loop->unwatch(m_changed.get());
        }
    }
    DesktopsProvider(const DesktopsProvider&) = delete;
    DesktopsProvider& operator=(const DesktopsProvider&) = delete;
    DesktopsProvider(DesktopsProvider&&) = delete;
    DesktopsProvider& operator=(DesktopsProvider&&) = delete;

private:
    void arm()
    {
        for (const auto& key : m_keys)
        {
            RegNotifyChangeKeyValue(key.get(), TRUE, REG_NOTIFY_CHANGE_LAST_SET | REG_NOTIFY_CHANGE_NAME,
                                    m_changed.get(), TRUE);
        }
    }

    void refresh()
    {
        const auto desktops = providers::readVirtualDesktops();
        m_current = desktops.current;
        m_count = desktops.count;
        std::vector<int> next;
        std::vector<Value> rows;
        for (int i = 0; i < m_count; ++i)
        {
            next.push_back(i);
            rows.emplace_back(slint::interpreter::Struct{{"index", Value(static_cast<double>(i))},
                                                         {"active", Value(i == m_current)}});
        }
        // In place: with a new model each dot was made again, and the current one jumped instead of growing.
        syncRows(*m_model, m_shown, std::move(next), rows);
    }

    void go(int index) const
    {
        const int steps = index - m_current;
        if (steps == 0 || index < 0 || index >= m_count)
        {
            return;
        }
        const WORD arrow = steps > 0 ? VK_RIGHT : VK_LEFT;
        std::vector<INPUT> keys;
        const auto key = [&](WORD vk, bool up) {
            INPUT input{};
            input.type = INPUT_KEYBOARD;
            input.ki.wVk = vk;
            input.ki.dwFlags =
                (up ? KEYEVENTF_KEYUP : 0U) | (vk == VK_LEFT || vk == VK_RIGHT ? KEYEVENTF_EXTENDEDKEY : 0U);
            keys.push_back(input);
        };
        key(VK_CONTROL, false);
        key(VK_LWIN, false);
        for (int i = 0; i < std::abs(steps); ++i)
        {
            key(arrow, false);
            key(arrow, true);
        }
        key(VK_LWIN, true);
        key(VK_CONTROL, true);
        SendInput(static_cast<UINT>(keys.size()), keys.data(), sizeof(INPUT));
    }

    std::string m_property;
    std::shared_ptr<slint::VectorModel<Value>> m_model = std::make_shared<slint::VectorModel<Value>>();
    std::vector<int> m_shown;
    std::vector<wil::unique_hkey> m_keys;
    wil::unique_event_nothrow m_changed;
    int m_current = 0;
    int m_count = 1;
};

} // namespace

std::unique_ptr<Provider> makeSystemProvider(const bar::Slot& slot, const Instance& instance)
{
    const std::string_view id = slot.kind->id;
    if (id == "cpu")
    {
        return std::make_unique<CpuProvider>(slot, instance);
    }
    if (id == "memory")
    {
        return std::make_unique<MemoryProvider>(slot, instance);
    }
    if (id == "network")
    {
        return std::make_unique<NetworkProvider>(slot, instance);
    }
    if (id == "battery")
    {
        return std::make_unique<BatteryProvider>(slot, instance);
    }
    if (id == "volume")
    {
        return std::make_unique<VolumeProvider>(slot, instance);
    }
    if (id == "notifications")
    {
        return std::make_unique<NotificationsProvider>(slot, instance);
    }
    if (id == "desktops")
    {
        return std::make_unique<DesktopsProvider>(slot, instance);
    }
    return nullptr;
}

} // namespace rmw::barapp

#pragma once

#include "PanelLook.hpp"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmw::barapp
{

// A small form over a widget or the bar (apps/bar/ui/prompt.slint): one or two fields and a button. One at a
// time.
class Prompt
{
public:
    struct Ask
    {
        std::string heading;
        std::string_view icon; // a line icon's name; a literal
        std::string label1;
        std::string placeholder1;
        std::string value1;
        std::string label2; // "": one field
        std::string placeholder2;
        std::string value2;
        std::string save;
        // Called with the two values: "" when they are good (the form closes), else what is wrong with them,
        // which it shows. kWait: still looking; finish() says how it went.
        std::function<std::string(const std::string& value1, const std::string& value2)> accept;
        std::function<void(int which)> choose; // of the choices offer() gave
    };
    static constexpr std::string_view kWait = "\x01";

    static Prompt& instance();
    Prompt(const Prompt&) = delete;
    Prompt& operator=(const Prompt&) = delete;
    Prompt(Prompt&&) = delete;
    Prompt& operator=(Prompt&&) = delete;

    // `look`: whose colors; `near`: the part of the screen it is about (physical pixels). `owner`: for
    // forget().
    void open(const PanelLook& look, const PanelAnchor& anchor, Ask ask, const void* owner);
    void offer(const std::vector<std::string>& choices);
    void finish(const std::string& problem); // "": done, it closes
    void forget(const void* owner);
    [[nodiscard]] bool openFor(const void* owner) const noexcept
    {
        return m_window != nullptr && m_window->shown() && m_owner == owner;
    }
    void shutdown();

private:
    Prompt() = default;
    ~Prompt() = default;
    bool ensure();
    void accepted();
    void refit();

    std::optional<slint::ComponentHandle<slint::interpreter::ComponentInstance>> m_instance;
    MenuWindow* m_window = nullptr; // Slint owns it
    PanelLook m_look;
    PanelAnchor m_near;
    Ask m_ask;
    const void* m_owner = nullptr;
};

} // namespace rmw::barapp

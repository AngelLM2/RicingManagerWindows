#pragma once

#include "BuiltUi.hpp"
#include "PopupMenu.hpp"
#include "Widgets.hpp"

#include "rmw/bar/Desk.hpp"
#include "rmw/domain/Rice.hpp"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmw::barapp
{

// A form a widget asks for (Prompt::Ask, without the looks).
struct DeskForm
{
    std::string heading;
    std::string_view icon;
    std::string label1, placeholder1, value1;
    std::string label2, placeholder2, value2;
    std::function<std::string(const std::string&, const std::string&)> accept;
    std::function<void(int)> choose;
};

// What a widget of the desktop shows, kept current: the time, the music, the person's tasks. One for each
// card (Desk.cpp), of the card's kind.
class DeskFeed
{
public:
    struct Context
    {
        domain::DeskWidget widget; // its size is the one it is laid out as
        bar::DeskExtent extent{};  // its room, logical pixels; none: that size's
        int number = 0;     // among the widgets of its kind: whose note it is
        Ui instance;        // "desk"
        double scale = 1.0; // pixels Slint draws for a logical one
        // Changes the widget's own settings, here and in the rice.
        std::function<void(const std::function<void(domain::DeskWidget&)>&)> edit;
        // Opens the form next to the card.
        std::function<void(int what)> ask;
    };

    virtual ~DeskFeed() = default;
    DeskFeed(const DeskFeed&) = delete;
    DeskFeed& operator=(const DeskFeed&) = delete;
    DeskFeed(DeskFeed&&) = delete;
    DeskFeed& operator=(DeskFeed&&) = delete;

    virtual void act(std::string_view /*what*/) {} // RmwDesk's act()
    virtual void toggle(int /*index*/) {}
    // Its card has another size. `rests`: no; it is still in the hand, and what is drawn by hand for its size
    // is shown larger or smaller meanwhile (RmwDeskPicture).
    void resize(const bar::DeskExtent& extent, domain::DeskSize layout, double scale, bool rests);
    // The colors it is written in, for what is drawn by hand.
    virtual void dressed(const domain::Color& /*ink*/, const domain::Color& /*accent*/) {}
    // Its own rows in the card's menu, and one of them chosen.
    [[nodiscard]] virtual std::vector<PopupRow> rows() const { return {}; }
    virtual void chosen(std::string_view /*id*/) {}
    // For a picture of it that stays as it is (LockWidgets.hpp): whether what it shows has come, and what of
    // it is worth another picture when it changes.
    enum class Still
    {
        Waiting, // a photo being read, the weather asked for
        Ready,
        Nothing, // there is none to show
    };
    [[nodiscard]] virtual Still still() const { return Still::Ready; }
    [[nodiscard]] virtual std::string gist() const { return {}; }
    // Its form (Context::ask).
    [[nodiscard]] virtual DeskForm form(int what);

protected:
    explicit DeskFeed(Context context)
        : m_context(std::move(context))
    {
        if (m_context.extent == bar::DeskExtent{})
        {
            m_context.extent = bar::deskExtent(m_context.widget.size);
        }
    }
    virtual void resized() {} // it rests, as large as m_context says
    void set(const char* property, const slint::interpreter::Value& value) const
    {
        m_context.instance->set_property(property, value);
    }
    void setText(const char* property, std::string_view words) const
    {
        set(property, slint::interpreter::Value(slint::SharedString(words)));
    }
    // What its first button says: in a small card, a word.
    void setStart(std::string_view whole, std::string_view word)
    {
        m_start = {std::string(whole), std::string(word)};
        setText("start", m_context.widget.size == domain::DeskSize::Small ? word : whole);
    }
    [[nodiscard]] std::string setting(std::string_view key, std::string_view otherwise) const;
    void changeSetting(std::string_view key, domain::Value value);

    Context m_context;

private:
    std::pair<std::string, std::string> m_start;
    bool m_waits = false; // another size than what is drawn
};

[[nodiscard]] std::unique_ptr<DeskFeed> makeDeskFeed(DeskFeed::Context context);

// What a kind is called, and the icon it goes by.
[[nodiscard]] std::string_view deskName(std::string_view kind, bool portuguese) noexcept;
[[nodiscard]] std::string_view deskIcon(std::string_view kind) noexcept;

// Today, in the person's time zone.
[[nodiscard]] std::string todayText();

} // namespace rmw::barapp

#pragma once

#include "BarWindow.hpp"
#include "GhostWindow.hpp"
#include "PanelLook.hpp"
#include "Widgets.hpp"

#include "rmw/bar/Edit.hpp"
#include "rmw/bar/Plan.hpp"
#include "rmw/bar/Strip.hpp"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmw::barapp
{

// "Personalizar": changing the bar on the bar itself, and what else is on the screen from one panel
// (apps/bar/ui/customize.slint). The bar's widgets become pictures one drags to another place, out of the bar
// to take them off it, or from the panel into it; its inner edge is pulled to make it thicker, and the bar
// itself is carried to another edge of the screen. Everything shows at once and is written into the rice;
// "undo" goes back one step at a time.
class Customizer
{
public:
    // The bar on the screen it works on, again after every change (it may be another one by then).
    struct Target
    {
        Instance instance;
        BarWindow* window = nullptr;
        domain::BarConfig config; // with its style and skin applied
        std::array<std::vector<std::string>, 3>
            slots; // each item's prefix in the bar's source; "": it has none
    };
    struct Host
    {
        std::function<std::optional<Target>()> target; // nothing: there is no bar
        std::function<const bar::Plan&()> plan;
        std::function<PanelLook()> look; // for when there is no bar
        // Shows the bar so at once...
        std::function<void(const domain::BarConfig& config)> show;
        // ... and writes it into the rice: what it names of `keys` ("left", "radius"...).
        std::function<void(const domain::BarConfig& config, std::vector<std::string> keys)> keep;
        std::function<void(domain::BarStyle style)> wearStyle; // one of the ready bars, in the rice's colors
        std::function<void(std::string_view kind)> addToDesk;
        std::function<void(std::optional<domain::PetConfig>)> pet;
        std::function<void(bool on)> island;
        std::function<void()> closed;
    };
    enum class Tab : std::uint8_t
    {
        Pieces,
        Style,
        Colors,
        Place,
        Desk,
        Friends,
    };

    explicit Customizer(Host host);
    ~Customizer();
    Customizer(const Customizer&) = delete;
    Customizer& operator=(const Customizer&) = delete;
    Customizer(Customizer&&) = delete;
    Customizer& operator=(Customizer&&) = delete;

    void open(Tab tab);
    void close();
    [[nodiscard]] bool isOpen() const noexcept { return m_open; }
    // The bars were made again, by us or not: the one it works on is taken up anew.
    void barChanged();

private:
    // A widget of the bar while it is edited, or one app of its dock.
    struct Piece : bar::Tile
    {
        std::string prefix;  // the widget's, in the bar's source; "": it has none
        double length = 0.0; // along the bar, logical pixels
        slint::Image picture;
        providers::IconPixels pixels; // the same, for the ghost
        std::string_view icon;
    };
    enum class Hold : std::uint8_t
    {
        Nothing,
        Piece, // of the bar, or from the panel
        Edge,  // the bar's inner one
        Start, // its two ends
        End,
        Bar,
    };
    using Zones = std::array<std::vector<Piece>, 3>;

    bool ensure();
    void takeUp();  // the bar, with the mouse on it
    void picture(); // its widgets, as they look now
    void placePanel(bool opening);
    void letGo();
    void tell(); // the panel: how the bar is now
    void tellSliders();
    void lay(bool withGap); // the pictures on the strip
    void onBar(const BarWindow::Pointer& pointer);
    void press(std::int32_t x, std::int32_t y);
    void drag(std::int32_t x, std::int32_t y);
    void drop(std::int32_t x, std::int32_t y);
    // The bar longer or shorter, elsewhere along its edge, or farther from it, while it is in the hand.
    void stretch(std::int32_t x, std::int32_t y);
    // What a press at that place would take hold of, but for the widgets.
    [[nodiscard]] Hold handleAt(std::int32_t x, std::int32_t y) const;
    void lightHandle(Hold hold);
    // Its pieces, as the bar's widgets.
    [[nodiscard]] domain::BarConfig gathered() const;
    static bool samePiece(const Piece& one, const Piece& other);
    void lift(Piece piece, std::int32_t x, std::int32_t y);
    void pieceMenu(std::size_t zone, std::size_t index);
    void commit(const domain::BarConfig& config, std::vector<std::string> keys);
    void commitZones();
    void undo();
    void slide(std::string_view what, double value);
    void paint(std::string_view what, std::string_view id);
    void flip(std::string_view what);
    void moveTo(domain::BarPosition edge);
    void add(std::string_view id);
    [[nodiscard]] double along(std::int32_t x, std::int32_t y) const; // the bar, logical pixels
    [[nodiscard]] bool overBar(std::int32_t x, std::int32_t y, double around) const;
    [[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>> pieceAt(double at) const;
    [[nodiscard]] bar::ZoneLengths lengths() const;
    [[nodiscard]] double inset() const;     // from its ends to its first and last pieces, now
    [[nodiscard]] double ownInset() const;  // and when nobody edits it
    [[nodiscard]] double lengthNow() const; // of the bar, logical pixels
    [[nodiscard]] double stripLong()
        const; // of the pieces on it: the bar gets there a moment later, if it can
    [[nodiscard]] domain::BarPosition nearestEdge(std::int32_t x, std::int32_t y) const;
    [[nodiscard]] bar::Rect stripAt(domain::BarPosition edge) const;

    Host m_host;
    Ui m_instance;
    MenuWindow* m_window = nullptr; // Slint owns it
    bool m_open = false;
    int m_petGroup = 0; // the pets that are offered: 0 detailed cats, 1 simple ones, 2 the animals of the mouse
    std::string m_petSeen; // the one there was when that was last chosen from it
    std::optional<Target> m_target;
    PanelLook m_look;
    std::vector<domain::BarConfig> m_undo;

    Zones m_zones;
    std::shared_ptr<slint::VectorModel<slint::interpreter::Value>> m_strip;
    double m_long = 0.0; // the pieces', all together, on a bar that is as long as what it shows
    int m_hot = -1;
    int m_grip = -1;      // the handle that is lit
    bar::Rect m_pressBar; // the bar as it was when the button went down

    Hold m_hold = Hold::Nothing;
    bool m_moved = false;  // since the button went down
    bool m_lifted = false; // the strip still shows the one in the hand
    std::int32_t m_pressX = 0;
    std::int32_t m_pressY = 0;
    std::optional<std::pair<std::size_t, std::size_t>> m_pressed; // the piece under it then
    std::optional<Piece> m_held;
    std::optional<bar::StripPlace> m_gap;      // where it would go
    domain::BarConfig m_before;                // the bar when the edge was taken
    std::optional<domain::BarPosition> m_edge; // where the bar would go
    bool m_sliding = false;

    std::unique_ptr<GhostWindow> m_ghost;
    std::unique_ptr<GhostWindow> m_hint;
    std::size_t m_colors = 0; // Backdrop's subscription
    slint::Timer m_retake;    // what a bar just made shows comes a moment later (icons, names)
    std::shared_ptr<int> m_alive = std::make_shared<int>(0);
};

} // namespace rmw::barapp

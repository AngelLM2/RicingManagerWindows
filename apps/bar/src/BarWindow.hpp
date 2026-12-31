#pragma once

#include "AppBarSpace.hpp"
#include "Surface.hpp"

#include "rmw/bar/Geometry.hpp"
#include "rmw/bar/Space.hpp"
#include "rmw/domain/Rice.hpp"
#include "rmw/providers/Windows.hpp"

#include <slint-platform.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace rmw::barapp
{

// The pixels of a bar (premultiplied BGRA, as Surface's), to cut its widgets out of.
struct BarPicture
{
    int width = 0;
    int height = 0;
    std::vector<std::uint32_t> pixels;

    [[nodiscard]] providers::IconPixels cut(int left, int top, int cutWidth, int cutHeight) const;
};

// One bar on one monitor: our window — app bar, position, DPI, input, presentation — with Slint
// laying out and drawing into it through its software renderer.
//
// Whether Windows blurs what is behind the bar (acrylic, mica). It blurs a rectangle, and rounds a window by
// 8 px at most (a window region does not cut the blur): behind a rounder bar, a dock or an island, the blur
// stood square, or black where Windows draws none. That bar goes without: its tint alone, smooth to the edge.
// Windows 10 rounds no window (`roundsWindows` false).
[[nodiscard]] constexpr bool blursBehind(const domain::BarConfig& bar, bool roundsWindows) noexcept
{
    const unsigned kWindowsRadius = roundsWindows ? 8 : 0;
    return (bar.background.kind == domain::BarBackground::Kind::Acrylic ||
            bar.background.kind == domain::BarBackground::Kind::Mica) &&
           bar.radius <= kWindowsRadius;
}

// Presentation: a layered window with per-pixel alpha (solid, transparent, rounded corners); or,
// for acrylic and mica, a normal window over DWM's acrylic, painted with premultiplied alpha.
class BarWindow final : public slint::platform::WindowAdapter
{
public:
    // `space`: the place on the screen of the bar this one replaces; null: one of its own.
    BarWindow(domain::BarConfig config, void* monitor, std::unique_ptr<AppBarSpace> space = nullptr);
    ~BarWindow() override;
    BarWindow(const BarWindow&) = delete;
    BarWindow& operator=(const BarWindow&) = delete;
    BarWindow(BarWindow&&) = delete;
    BarWindow& operator=(BarWindow&&) = delete;

    // WindowAdapter
    slint::platform::AbstractRenderer& renderer() override { return m_renderer; }
    slint::PhysicalSize size() override;
    void set_visible(bool visible) override;
    void request_redraw() override;

    // Where the rice wants it — again after DPI, display or app-bar changes.
    void place();
    [[nodiscard]] void* monitor() const noexcept { return m_monitor; }
    [[nodiscard]] void* hwnd() const noexcept { return m_window; }
    // Where it can be: the strip the system gave it, or the monitor's work area.
    [[nodiscard]] const bar::Rect& area() const noexcept { return m_area; }
    [[nodiscard]] const domain::BarConfig& config() const noexcept { return m_config; }
    // How to switch the window's background between black and white (Surface::Matte).
    // The monitor's scale, before the bar is placed: its widgets draw their icons for it.
    void learnScale();
    void setMatte(Surface::Matte matte) { m_matte = std::move(matte); }
    // Frosted glass for a bar Windows does not blur behind (blursBehind): the pixels for that part of the
    // screen, row by row, 0xFFRRGGBB; empty while nobody knows them.
    using Glass =
        std::function<std::vector<std::uint32_t>(const bar::Rect& part, const domain::BarConfig& bar)>;
    void setGlass(Glass glass);
    // It has just come to the front: what lies on it goes over it again.
    void setRaised(std::function<void()> then) { m_raised = std::move(then); }
    void glassChanged(); // the wallpaper did
    // How long the bar wants to be, in logical pixels (length = "auto", M10).
    void setContentLength(std::function<double()> length) { m_contentLength = std::move(length); }
    // As long as that is now, without growing on the way (a bar made again in the place of one that was).
    void settleLength();
    // What it holds of the screen (an app bar, a strip): `window` 0 when nothing. Whoever is told of
    // changes keeps it where the core finds it if this process ends badly.
    [[nodiscard]] bar::SpaceEntry space() const noexcept;
    // Where the bar is when it shows, physical pixels.
    [[nodiscard]] const bar::Rect& rect() const noexcept { return m_rect; }
    [[nodiscard]] double scale() const noexcept { return m_scale; }
    // ... and where it is now, on its way in or out; empty when it does not show.
    [[nodiscard]] bar::Rect rectNow() const noexcept { return m_visible ? currentRect() : bar::Rect{}; }
    void setSpaceChanged(std::function<void()> changed) { m_spaceChanged = std::move(changed); }
    // To the bar that takes its place. This one shows where it is until it goes, and moves no more.
    [[nodiscard]] std::unique_ptr<AppBarSpace> handOverSpace();

    // Out of Windows' way for a moment (its window switcher, a window dragged to the top of the screen): the
    // bar slides off its edge and comes back. The space it reserves stays.
    void stepAside(bool aside);
    // It shows where it is, without sliding in: it takes the place of one that was there.
    void skipIntroduction() noexcept { m_introduced = true; }
    // A frame now, not at the next one: what is under it is about to go.
    void drawNow();
    // The window in front changed: a bar made beside a fullscreen app comes forward once it is gone.
    void lookAgain();
    // A right click no widget took (contextTaken()), at that point of the screen.
    void setOnContext(std::function<void(std::int32_t x, std::int32_t y)> context)
    {
        m_onContext = std::move(context);
    }
    static void contextTaken() noexcept;

    // The mouse on the bar while it is being edited (BarEditor): it goes there and to no widget.
    struct Pointer
    {
        enum class Kind : std::uint8_t
        {
            Move,
            Leave,
            Down,
            Up,
        };
        Kind kind = Kind::Move;
        bool right = false;
        std::int32_t x = 0; // of the screen, physical pixels
        std::int32_t y = 0;
    };
    void setPointerTaker(std::function<void(const Pointer&)> taker) { m_taker = std::move(taker); }
    // What the bar shows, without the bar's own color: `bare` takes that away and gives it back.
    [[nodiscard]] BarPicture pictureOf(const std::function<void(bool bare)>& bare);
    // The same bar with another look: its colors, corners, margins, length and thickness (nothing its Slint
    // source or its window's kind depends on).
    void restyle(const domain::BarConfig& config);

    // For whoever knows a bar by its window: whether it is one of ours; and that a menu of it is open (one
    // that hides by itself stays out until it closes).
    [[nodiscard]] static bool isBar(void* hwnd) noexcept;
    [[nodiscard]] static std::optional<domain::BarPosition> edgeOf(void* hwnd) noexcept;
    // An app asks to be looked at: a hidden bar comes out for a moment.
    static void peek();
    static void hold(void* hwnd, bool on);

private:
    struct Access;

    std::intptr_t handle(unsigned message, std::uintptr_t wParam, std::intptr_t lParam);
    void registerAppBar();
    void notified(unsigned what, std::intptr_t parameter); // by the shell, to its app bars
    void render();
    void present();
    void resizeTarget(std::int32_t width, std::int32_t height);
    void releaseTarget() noexcept;
    void applyBackdrop();
    // Auto-hide: tucked away but for a thin strip at the edge, back when the mouse comes.
    void tuck();
    void untuck();
    // A Reserve bar's strip is out of the work area: logged when Explorer left it in.
    void checkStrip();
    // Windows left our strip in the work area: set it aside ourselves (`work`: the area it has now),
    // and maximized windows under the strip move out of it.
    void claimWorkArea(const bar::Rect& work);
    void refitMaximized(const bar::Rect& before, const bar::Rect& after) const;
    [[nodiscard]] bar::Rect tuckedRect() const noexcept;
    // Where the window is now: between tucked (0) and shown (1), as the slide goes (M10).
    [[nodiscard]] bar::Rect currentRect() const noexcept;
    void slideTo(double reveal);
    // Where the slide should be headed: shown, tucked, or out of the way altogether.
    void settle();
    [[nodiscard]] bool stepSlide();
    void moveThere(); // the window, to where the slide is
    void show();      // the last frame, there, as solid as it is on the way
    // A bar as long as what it shows follows it smoothly (v1.8: it grew in one jump when the tray opened or
    // an app came): from the length it has now to `content`, frame by frame.
    void growTo(double content);
    [[nodiscard]] bool stepGrow();
    // One frame: what moves takes a step, what changed is drawn.
    void frame();
    void wantFrame();
    [[nodiscard]] bool besideFullscreenNow() const;
    void raised() const;
    void tellPointer(Pointer::Kind kind, bool right, std::int32_t clientX, std::int32_t clientY);
    // The window at the length it has now (m_shownContent) in the area place() found: no new request to the
    // shell (the strip a bar reserves does not depend on its length).
    void reshape();
    void noteSpace(); // tells m_spaceChanged when space() is not what it was
    [[nodiscard]] slint::LogicalPosition logical(std::int32_t x, std::int32_t y) const;

    domain::BarConfig m_config;
    void* m_monitor;          // HMONITOR
    void* m_window = nullptr; // HWND
    slint::platform::SoftwareRenderer m_renderer{
        slint::platform::SoftwareRenderer::RepaintBufferType::NewBuffer};
    Surface m_surface;
    Surface::Matte m_matte;
    Glass m_glass;
    std::function<void()> m_raised;
    std::vector<std::uint32_t> m_glassPixels; // behind m_glassRect
    bar::Rect m_glassRect;
    bar::Rect m_rect;                     // where the bar is when shown
    bar::Rect m_screen;                   // the monitor's full rectangle (auto-hide hides past its edge)
    std::unique_ptr<AppBarSpace> m_space; // null once another bar has it
    int m_claims = 0; // how often in the last minute: Explorer and the bar never take turns forever
    std::chrono::steady_clock::time_point m_claimsSince;
    double m_scale = 1.0;
    std::uint32_t m_factor = 1; // supersampling (Surface): 2 below 175%, where it smooths what Slint draws
    bool m_layered = true;
    bool m_translucent = true;
    bool m_visible = false;
    bool m_redrawPending = false;
    bool m_painting = false; // switching the matte asks for a redraw: not while we paint
    bool m_trackingMouse = false;
    bool m_besideFullscreen = false;
    bool m_sawFullscreen = false; // ... and it was us who saw it (when the bar was made)
    bool m_pressed = false;
    bool m_aside = false; // stepAside()
    bool m_fades = false; // on the way out of the way, or back
    int m_holds = 0;      // menus of it that are open
    int m_wheel = 0;      // of a turn of the wheel, what has not made a notch yet
    unsigned m_registerTries = 0;
    std::function<void(std::int32_t, std::int32_t)> m_onContext;
    std::function<void(const Pointer&)> m_taker;
    bool m_autohide = false;
    bool m_tucked = false;
    std::function<double()> m_contentLength;
    std::function<void()> m_spaceChanged;
    bar::SpaceEntry m_toldSpace;  // what m_spaceChanged last heard
    double m_placedContent = 0.0; // the content length the window goes to
    double m_shownContent = 0.0;  // ... and the one it has now, on the way there
    double m_growFrom = 0.0;
    std::chrono::steady_clock::time_point m_growStart;
    bool m_growing = false;
    bar::Rect m_area; // what place() put the bar in (the work area, or the strip the shell granted)
    std::int32_t m_targetWidth = 0; // the DIB's size: a bar that grows and shrinks reuses it
    std::int32_t m_targetHeight = 0;
    double m_reveal = 1.0; // 0 tucked .. 1 shown
    double m_revealTarget = 1.0;
    std::chrono::steady_clock::time_point m_slideLast;
    bool m_introduced = false; // the first show slides in

    // Present target: a 32-bit top-down DIB selected into a memory DC.
    void* m_dc = nullptr;     // HDC
    void* m_bitmap = nullptr; // HBITMAP
    void* m_old = nullptr;    // HGDIOBJ
    void* m_bits = nullptr;
};

} // namespace rmw::barapp

#pragma once

#include <windows.h>

#include <functional>
#include <optional>

// The settings window draws its own title bar (ADR-0027): Windows' caption goes, everything else it gives a
// window stays (its borders, shadow, round corners, snapping, the system menu, the layouts over maximize).
namespace rmw::settingsapp
{

// Where things are in the title bar, in logical pixels from the window's top left corner.
struct Caption
{
    float height = 0;
    float brandEnd = 0; // the logo and the name, then the tabs
    float dragFrom = 0; // after the tabs: free up to
    float dragTo = 0;   // the settings button and what follows it
    float maximizeAt = 0;
    float buttonWidth = 46;
};

class Frame
{
public:
    // `caption`: where things are now. `hot`: the pointer is over maximize (its layouts show), or left it.
    Frame(std::function<Caption()> caption, std::function<void(bool)> hot);

    // Takes the caption off `window`. False when Windows refuses: it keeps its own.
    [[nodiscard]] bool attach(HWND window);
    // A message of the window, before its own procedure (`next`) sees it. Nothing: not ours.
    [[nodiscard]] std::optional<LRESULT> handle(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
                                                const std::function<LRESULT()>& next);

private:
    [[nodiscard]] LRESULT hitTest(HWND window, POINT screen, LRESULT otherwise) const;
    void setHot(bool hot);

    std::function<Caption()> m_caption;
    std::function<void(bool)> m_hot;
    bool m_attached = false;
    bool m_isHot = false;
    bool m_pressed = false; // maximize, until the button comes up
};

// The parts of the frame Windows still draws, in the window's colors.
void colorFrame(HWND window, bool dark, COLORREF caption, COLORREF border);
// Windows' "Animation effects".
[[nodiscard]] bool windowsAnimates();

} // namespace rmw::settingsapp

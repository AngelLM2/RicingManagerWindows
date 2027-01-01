#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

// The windows a taskbar shows: the Alt+Tab rules (visible, unowned or app windows, not tool
// windows, not cloaked — so not those of other virtual desktops). Windows are HWNDs kept as
// void* so callers need not include <windows.h>; across processes they travel as integers.
namespace rmw::providers
{

[[nodiscard]] bool isTaskbarWindow(void* window);
[[nodiscard]] std::string windowTitle(void* window);
// The executable's file name ("firefox.exe"), or "" when the process cannot be asked.
[[nodiscard]] std::string windowApp(void* window);

// Taskbar windows, top of the z-order first.
[[nodiscard]] std::vector<void*> taskbarWindows();

// The window of the taskbar that `window` belongs to: itself, or the one that owns it ("Save as" belongs to
// the app's window).
[[nodiscard]] void* ownerWindow(void* window);
// What a taskbar button does: brings it forward, or minimizes it when it already is in front. A dialog of it
// that is open counts as it, and gets the focus.
void activateWindow(void* window);
// Brings it forward (restoring it when minimized).
void focusWindow(void* window);
void minimizeWindow(void* window);
// Asks it to close (WM_CLOSE: the app may ask to save first).
void closeWindow(void* window);

// An icon's pixels: straight (not premultiplied) RGBA, row by row, top first.
struct IconPixels
{
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;

    [[nodiscard]] bool empty() const noexcept { return rgba.empty(); }
    friend bool operator==(const IconPixels&, const IconPixels&) = default;
};

// The same picture made to fit in `side` x `side` (aspect kept), each pixel the average of the area it
// covers; as it is when it already fits. What the Shell hands out at 256 px is shown at 24.
[[nodiscard]] IconPixels shrinkPixels(const IconPixels& pixels, int side);

// The picture at exactly `side` pixels on its longer side, for a renderer that scales by the nearest pixel:
// shrinkPixels() when it is larger; a smaller one is enlarged, pixel by pixel when `side` is a multiple of it
// (what was drawn for 16 px stays as crisp at 32), smoothly otherwise.
[[nodiscard]] IconPixels fitPixels(const IconPixels& pixels, int side);

// Some icons are a shape in one tone alone: white, for a dark taskbar, or black, for a light one (Windows'
// own volume, network and USB, among others). On a ground of the same tone nobody sees them.
enum class IconTone : std::uint8_t
{
    Colored, // colors, or light and dark together: seen on any ground
    Light,
    Dark,
};
struct IconInk
{
    IconTone tone = IconTone::Colored;
    // That shape alone, to be drawn in any one color: black, and where the icon was fainter in its tone,
    // clearer.
    IconPixels shape;
    // What is in color beside it, as it is: the red mark of a speaker that is off. Empty: nothing.
    IconPixels rest;
};
[[nodiscard]] IconInk inkOf(const IconPixels& pixels);

// Draws an HICON at `size` x `size` pixels; 0 takes the icon's own size (at most 64). Icons without
// an alpha channel take it from their mask. Any thread: an HICON is usable from any process of the
// session, and the copy stays valid after its owner destroys it. Empty when it cannot be drawn.
[[nodiscard]] IconPixels iconPixels(void* icon, int size = 0);

// Who a window belongs to, as Start knows it: its AppUserModelID (packaged and grouped apps, File
// Explorer) or else its executable's path. Windows of one app share it. "" when it cannot be read.
[[nodiscard]] std::wstring appIdentity(void* window);
// What the user calls the app: as Start lists it ("Terminal", "Explorador de Arquivos"), or else what its
// executable says of itself ("Google Chrome"), or the file's name. `window`: one of its windows, or
// nullptr. COM must be initialized on the calling thread. "" when nothing is known.
[[nodiscard]] std::string appName(const std::wstring& identity, void* window);
// The app's icon as the Shell draws it (Start, the taskbar), at most `size` pixels: sharp at any
// scale, where a window's own icon is often 16 px. COM must be initialized on the calling thread.
// Empty when there is none.
[[nodiscard]] IconPixels appIconPixels(const std::wstring& identity, int size);
// The rice's own icons for programs (M14): program file name in lower case ("firefox.exe") -> an
// .ico the caller checked. appIconPixels() then draws that file for any identity that names the
// program (its path, or a Start entry ending in it). Any thread.
void setAppIconFiles(std::map<std::wstring, std::wstring> byProgram);
// Whether the rice has its own icon for the app. Any thread.
[[nodiscard]] bool hasAppIconFile(const std::wstring& identity);

// WinEvent hooks out of context (nothing of ours goes into other processes) for what changes a
// taskbar: foreground, minimize, show/hide/destroy, title, cloak. `changed` runs on the thread that
// created the hooks, from its message loop. One set per process.
class WindowEventHooks
{
public:
    explicit WindowEventHooks(void (*changed)());
    ~WindowEventHooks();
    WindowEventHooks(const WindowEventHooks&) = delete;
    WindowEventHooks& operator=(const WindowEventHooks&) = delete;
    WindowEventHooks(WindowEventHooks&&) = delete;
    WindowEventHooks& operator=(WindowEventHooks&&) = delete;

private:
    std::vector<void*> m_hooks; // HWINEVENTHOOK
};

} // namespace rmw::providers
